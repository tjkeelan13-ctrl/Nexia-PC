using System;
using System.Diagnostics;
using Windows.Foundation.Metadata;
using Windows.Graphics.Capture;
using Windows.Media;
using Windows.Media.Audio;
using Windows.Media.Capture;
using Windows.Media.Render;
using Windows.Media.MediaProperties;
using Windows.Storage.Streams;
using Windows.UI.Core;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;

namespace Nexia.DiscordResearch
{
    public sealed partial class MainPage
    {
        private ContentDialog nativeHeadsetDialog;
        private NativeMeter nativeMeter;

        // Use the native microphone only after Start in this dialog. The graph
        // has one frame output for metering and no speaker, file or network output.
        private sealed class NativeMeter : IDisposable
        {
            internal AudioGraph Graph;
            internal AudioFrameOutputNode Frames;
            internal readonly DispatcherTimer Poll = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(100) };
            internal readonly Stopwatch Deadline = Stopwatch.StartNew();
            internal bool ReceivedFrame;
            internal bool ReportedSignal;

            public void Dispose()
            {
                Poll.Stop();
                if (Graph != null)
                {
                    Graph.Dispose(); // Also closes its nodes and releases the default input.
                    Graph = null;
                }
            }
        }

        private void ShowScreenCaptureSupport()
        {
            var core = browser?.CoreWebView2;
            if (currentKind != SurfaceKind.Video || core?.Source != ResearchPolicy.Start(SurfaceKind.Video)) return;
            string outcome;
            try
            {
                outcome = ApiInformation.IsTypePresent("Windows.Graphics.Capture.GraphicsCaptureSession") &&
                    GraphicsCaptureSession.IsSupported() ? "completed" : "unsupported";
            }
            catch (Exception) { outcome = "failed"; }
            RecordLabEvent("video", "capture_support", outcome);
            // This read-only capability query cannot enumerate or select a screen.
            // Send only the finite result to the locally packaged page.
            try { core.PostWebMessageAsString("capture_support_" + outcome); }
            catch (Exception) { /* The page may have been closed. */ }
        }

        private void StopNativeMeter()
        {
            var existing = nativeMeter;
            nativeMeter = null;
            existing?.Dispose();
        }

        private void CloseNativeHeadset()
        {
            StopNativeMeter();
            nativeHeadsetDialog?.Hide();
        }

        private async void OpenNativeHeadset(object sender, RoutedEventArgs args)
        {
            if (nativeHeadsetDialog != null || attempt != null || confirm != null) return;
            var detail = new TextBlock { TextWrapping = TextWrapping.Wrap, Text = "Select Start microphone, then speak into the headset. Only the local sound level is displayed." };
            var level = new ProgressBar { Minimum = 0, Maximum = 100, Height = 16 };
            var panel = new StackPanel { Spacing = 12 };
            panel.Children.Add(detail);
            panel.Children.Add(level);
            var dialog = new ContentDialog {
                Title = "Console headset check", Content = panel, PrimaryButtonText = "Start microphone",
                CloseButtonText = "Close", DefaultButton = ContentDialogButton.Close
            };
            nativeHeadsetDialog = dialog;
            dialog.PrimaryButtonClick += (s, e) =>
            {
                e.Cancel = true;
                if (nativeMeter == null) StartNativeMeter(dialog, detail, level);
                else
                {
                    StopNativeMeter();
                    level.Value = 0;
                    detail.Text = "Microphone stopped.";
                    dialog.PrimaryButtonText = "Start microphone";
                    RecordLabEvent("headset", "native_headset", "cancelled");
                }
            };
            void OnVisibility(object s, VisibilityChangedEventArgs e)
            {
                // The platform permission prompt can temporarily cover the app.
                // Never leave an already-open device active when its meter is hidden.
                if (!e.Visible && nativeMeter?.Frames != null) CloseNativeHeadset();
            }
            Window.Current.VisibilityChanged += OnVisibility;
            try { await dialog.ShowAsync(); }
            finally
            {
                Window.Current.VisibilityChanged -= OnVisibility;
                StopNativeMeter();
                nativeHeadsetDialog = null;
                (sender as Button)?.Focus(FocusState.Programmatic);
            }
        }

        private async void StartNativeMeter(ContentDialog dialog, TextBlock detail, ProgressBar level)
        {
            var meter = nativeMeter = new NativeMeter();
            void End(string message, string result)
            {
                if (nativeMeter != meter) return;
                StopNativeMeter();
                level.Value = 0;
                detail.Text = message;
                dialog.PrimaryButtonText = "Start microphone";
                RecordLabEvent("headset", "native_headset", result);
            }
            RecordLabEvent("headset", "native_headset", "started");
            dialog.PrimaryButtonText = "Stop microphone";
            detail.Text = "Start received. Opening the default microphone…";
            meter.Poll.Tick += (s, e) =>
            {
                if (nativeMeter != meter) return;
                if (meter.Deadline.Elapsed.TotalSeconds >= (meter.Frames == null ? 30 : 8))
                {
                    End(meter.Frames == null ? "The console did not return a microphone within 30 seconds." :
                        "The microphone opened, but audio frames stopped arriving.", "timed_out");
                    return;
                }
                if (meter.Frames == null) return;
                try
                {
                    using (var frame = meter.Frames.GetFrame())
                    using (var buffer = frame.LockBuffer(AudioBufferAccessMode.Read))
                    {
                        if (buffer.Length < 4 || buffer.Capacity > 1024 * 1024) return;
                        var bytes = Windows.Storage.Streams.Buffer.CreateCopyFromMemoryBuffer(buffer);
                        using (var reader = DataReader.FromBuffer(bytes))
                        {
                            uint count = Math.Min(buffer.Length, reader.UnconsumedBufferLength);
                            uint samples = count / 4;
                            if (samples == 0) return;
                            // Release the audio bytes with this frame; never keep a sample history.
                            var values = new byte[count];
                            reader.ReadBytes(values);
                            double value = HeadsetLevel.FromFloatPcm(values);
                            level.Value = value;
                            meter.Deadline.Restart();
                            if (!meter.ReceivedFrame)
                            {
                                meter.ReceivedFrame = true;
                                detail.Text = "Receiving microphone frames. Speak into your headset.";
                            }
                            if (!meter.ReportedSignal && value >= 1)
                            {
                                meter.ReportedSignal = true;
                                detail.Text = "Sound detected from the default microphone.";
                                RecordLabEvent("headset", "native_headset", "completed");
                            }
                        }
                    }
                }
                catch (Exception) { End("The console could not read audio from the headset.", "failed"); }
            };
            meter.Poll.Start();
            try
            {
                var result = await AudioGraph.CreateAsync(new AudioGraphSettings(AudioRenderCategory.Media));
                if (meter != nativeMeter) { result.Graph?.Dispose(); return; }
                meter.Graph = result.Graph;
                if (result.Status != AudioGraphCreationStatus.Success || meter.Graph == null)
                {
                    End("Windows could not initialize an audio graph. Check the console’s audio devices.", "unavailable");
                    return;
                }
                var input = await meter.Graph.CreateDeviceInputNodeAsync(MediaCategory.Communications);
                if (meter != nativeMeter) { input.DeviceInputNode?.Dispose(); return; }
                if (input.Status != AudioDeviceNodeCreationStatus.Success || input.DeviceInputNode == null)
                {
                    bool denied = input.Status == AudioDeviceNodeCreationStatus.AccessDenied;
                    End(denied ? "Microphone permission was denied. Check console microphone privacy." :
                        "Windows could not open a microphone. Check that your headset is connected.", denied ? "denied" : "unavailable");
                    return;
                }
                if (!Window.Current.Visible) { End("Microphone stopped while the app was hidden.", "cancelled"); return; }
                meter.Frames = meter.Graph.CreateFrameOutputNode();
                var format = meter.Frames.EncodingProperties;
                if (format.BitsPerSample != 32 || !string.Equals(format.Subtype, MediaEncodingSubtypes.Float, StringComparison.OrdinalIgnoreCase))
                {
                    End("The console returned an unsupported audio sample format.", "unavailable");
                    return;
                }
                input.DeviceInputNode.AddOutgoingConnection(meter.Frames);
                meter.Graph.Start();
                meter.Deadline.Restart();
                detail.Text = "Microphone open. Waiting for audio frames…";
            }
            catch (UnauthorizedAccessException) { End("Microphone permission was denied. Check console microphone privacy.", "denied"); }
            catch (Exception) { End("The console could not start the microphone.", "failed"); }
        }
    }
}
