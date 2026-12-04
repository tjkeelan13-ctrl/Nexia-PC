using System;
using System.Diagnostics;
using Microsoft.Web.WebView2.Core;
using Windows.Foundation;
using Windows.Gaming.Input;
using Windows.System;
using Windows.UI.Core;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Input;

namespace Nexia.DiscordResearch
{
    public sealed partial class MainPage
    {
        private CoreWebView2PermissionRequestedEventArgs microphoneRequest;
        private Deferral microphoneDeferral;
        private StartupAttempt microphoneOwner;
        private readonly PermissionCursor microphonePointer = new PermissionCursor();
        private bool browserPermissionPrompt;
        private bool movingMicrophoneFocus;
        private long microphonePollAt;
        private long microphoneBackAt;

        private void OnPermission(StartupAttempt owner, CoreWebView2 sender, CoreWebView2PermissionRequestedEventArgs args)
        {
            // Set the default before acquiring a deferral. A failed or interrupted
            // prompt must never grant access. Only newer runtimes support a one-time grant.
            bool canLimitLifetime = false;
            try { args.SavesInProfile = false; canLimitLifetime = true; }
            catch (Exception) { /* The runtime may lack per-request persistence control. */ }
            args.State = CoreWebView2PermissionState.Deny;
            if (owner != attempt || microphoneRequest != null ||
                args.PermissionKind != CoreWebView2PermissionKind.Microphone || !args.IsUserInitiated ||
                !ResearchPolicy.MediaOriginAllowed(currentKind, sender.Source, args.Uri)) return;
            try
            {
                microphoneDeferral = args.GetDeferral();
                microphoneRequest = args;
                microphoneOwner = owner;
                browserPermissionPrompt = !canLimitLifetime;
                SetPagePointer(false);
                ResetNativeChoice();
                microphonePointer.Snap(false);
                microphonePollAt = Stopwatch.GetTimestamp();
                MicrophoneExplanation.Text = currentKind == SurfaceKind.Discord
                    ? "Discord is asking to use the headset microphone for this call."
                    : "The local headset check is asking to read the microphone level on this console.";
                MicrophoneAllow.Content = browserPermissionPrompt ? "Use browser prompt" : "Allow once";
                if (browserPermissionPrompt)
                    MicrophoneExplanation.Text += " The browser will ask you for permission and may remember your choice. Clear sign-in and site data in the hub to reset it.";
                // Keep the page alive under the modal while getUserMedia waits. On
                // Xbox an engaged control holds spatial focus until disengaged.
                if (browser.IsFocusEngaged) browser.RemoveFocusEngagement();
                BrowserPanel.IsHitTestVisible = false;
                MicrophonePrompt.Visibility = Visibility.Visible;
                if (!MicrophoneDeny.Focus(FocusState.Programmatic))
                {
                    // Collapsed controls can require a layout turn before taking focus.
                    var pending = microphoneRequest;
                    _ = Dispatcher.RunAsync(CoreDispatcherPriority.Normal, () =>
                    {
                        if (microphoneRequest == pending && MicrophoneAllow.FocusState == FocusState.Unfocused)
                            MicrophoneDeny.Focus(FocusState.Programmatic);
                    });
                }
                DrawMicrophoneCursor();
            }
            catch (Exception)
            {
                FinishMicrophone(false, false);
                Notice.Text = "Microphone access could not be requested.";
            }
        }

        private void FinishMicrophone(bool allow, bool returnFocus)
        {
            var request = microphoneRequest;
            if (request == null) return;
            var deferral = microphoneDeferral;
            var owner = microphoneOwner;
            bool useBrowser = browserPermissionPrompt;
            microphoneRequest = null;
            microphoneDeferral = null;
            microphoneOwner = null;
            try
            {
                MicrophonePrompt.Visibility = Visibility.Collapsed;
                BrowserPanel.IsHitTestVisible = true;
                if (returnFocus && owner == attempt)
                {
                    SetPagePointer(true);
                    if (discordOptionsOpen) FocusPageOption(pageChoice);
                    else browser?.Focus(FocusState.Programmatic);
                }
                // A top-level navigation tears the prompt down. Check the origin
                // once more here before completing an affirmative user decision.
                if (allow && owner == attempt && ResearchPolicy.MediaOriginAllowed(currentKind,
                    browser?.CoreWebView2?.Source, request.Uri))
                    request.State = useBrowser ? CoreWebView2PermissionState.Default : CoreWebView2PermissionState.Allow;
            }
            catch (Exception) { /* A disconnected browser retains the initial denial. */ }
            finally
            {
                try { deferral.Complete(); } catch (Exception) { /* Browser has closed. */ }
            }
        }

        private void ChooseMicrophone(object sender, RoutedEventArgs args)
        {
            FinishMicrophone(sender == MicrophoneAllow, true);
        }

        private bool HandleMicrophoneBack()
        {
            long now = Stopwatch.GetTimestamp();
            if (microphoneRequest == null)
                return microphoneBackAt != 0 && now - microphoneBackAt < Stopwatch.Frequency / 3;
            microphoneBackAt = now;
            FinishMicrophone(false, true);
            return true;
        }

        private void MicrophoneChoiceFocused(object sender, RoutedEventArgs args)
        {
            if (movingMicrophoneFocus || microphoneRequest == null) return;
            microphonePointer.Snap(sender == MicrophoneAllow);
            DrawMicrophoneCursor();
        }

        private void MicrophoneKeyDown(object sender, KeyRoutedEventArgs args)
        {
            switch (args.OriginalKey)
            {
                case VirtualKey.Escape:
                case VirtualKey.GamepadB:
                    args.Handled = HandleMicrophoneBack();
                    break;
                // Xbox also translates the stick into spatial-focus key events.
                // Only the cursor should move focus while this modal is open.
                case VirtualKey.GamepadLeftThumbstickLeft:
                case VirtualKey.GamepadLeftThumbstickRight:
                case VirtualKey.GamepadLeftThumbstickUp:
                case VirtualKey.GamepadLeftThumbstickDown:
                case VirtualKey.GamepadDPadUp:
                case VirtualKey.GamepadDPadDown:
                    args.Handled = true;
                    break;
                case VirtualKey.GamepadDPadLeft:
                case VirtualKey.GamepadDPadRight:
                case VirtualKey.Left:
                case VirtualKey.Right:
                    bool allow = args.OriginalKey == VirtualKey.GamepadDPadRight || args.OriginalKey == VirtualKey.Right;
                    var button = allow ? MicrophoneAllow : MicrophoneDeny;
                    button.Focus(FocusState.Keyboard);
                    microphonePointer.Snap(allow);
                    DrawMicrophoneCursor();
                    args.Handled = true;
                    break;
            }
        }

        private void UpdateMicrophoneCursor()
        {
            if (microphoneRequest == null) return;
            long now = Stopwatch.GetTimestamp();
            double elapsed = (double)(now - microphonePollAt) / Stopwatch.Frequency;
            microphonePollAt = now;
            foreach (var pad in Gamepad.Gamepads)
            {
                var position = pad.GetCurrentReading();
                if (!microphonePointer.Move(position.LeftThumbstickX, position.LeftThumbstickY,
                    MicrophoneChoices.ActualWidth, MicrophoneChoices.ActualHeight, elapsed)) continue;
                var target = microphonePointer.PointsAtAllow ? MicrophoneAllow : MicrophoneDeny;
                if (target.FocusState == FocusState.Unfocused)
                {
                    movingMicrophoneFocus = true;
                    try { target.Focus(FocusState.Keyboard); }
                    finally { movingMicrophoneFocus = false; }
                }
                DrawMicrophoneCursor();
                break;
            }
        }

        private void MicrophoneChoicesSizeChanged(object sender, SizeChangedEventArgs args)
        {
            if (microphoneRequest != null) DrawMicrophoneCursor();
        }

        private void DrawMicrophoneCursor()
        {
            Canvas.SetLeft(MicrophoneCursor, microphonePointer.X * MicrophoneChoices.ActualWidth - MicrophoneCursor.Width / 2);
            Canvas.SetTop(MicrophoneCursor, microphonePointer.Y * MicrophoneChoices.ActualHeight - MicrophoneCursor.Height / 2);
        }
    }
}
