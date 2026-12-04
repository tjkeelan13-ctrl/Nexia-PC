using System;
using Windows.Gaming.Input;
using Windows.System;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using Windows.UI.Xaml.Input;

namespace Nexia.DiscordResearch
{
    public sealed partial class MainPage
    {
        private readonly PageChoiceInput nativeChoice = new PageChoiceInput();
        private bool pagePointerActive;
        private bool reportedPointer;
        private long pageOptionsBackAt = -1000;
        private int pageChoice;
        private readonly Windows.UI.Xaml.Media.SolidColorBrush optionHighlight = new Windows.UI.Xaml.Media.SolidColorBrush(Windows.UI.Colors.DeepSkyBlue);

        private void InitializeLabControls()
        {
            Surface.AddHandler(UIElement.PointerMovedEvent, new PointerEventHandler(PagePointerMoved), true);
            Surface.AddHandler(UIElement.PointerPressedEvent, new PointerEventHandler(PagePointerMoved), true);
            Surface.PointerExited += (s, e) => PageCursor.Visibility = Visibility.Collapsed;
        }

        private void SetPagePointer(bool enabled)
        {
            pagePointerActive = enabled && browser != null && !discordOptionsOpen && microphoneRequest == null;
            // WhenFocused is supported on a Page. Setting it on WebView2 throws.
            // The shell delivers real mouse input, including user activation for
            // web microphone consent and the operating system's screen picker.
            RequiresPointer = pagePointerActive ? RequiresPointer.WhenFocused : RequiresPointer.Never;
            if (!pagePointerActive) PageCursor.Visibility = Visibility.Collapsed;
        }

        private void PagePointerMoved(object sender, PointerRoutedEventArgs args)
        {
            if (!pagePointerActive) return;
            var point = args.GetCurrentPoint(Surface);
            if (point.PointerDevice.PointerDeviceType != Windows.Devices.Input.PointerDeviceType.Mouse) return;
            var p = point.Position;
            if (p.X < 0 || p.Y < 0 || p.X >= Surface.ActualWidth || p.Y >= Surface.ActualHeight)
            {
                PageCursor.Visibility = Visibility.Collapsed;
                return;
            }
            Canvas.SetLeft(PageCursor, p.X - PageCursor.Width / 2);
            Canvas.SetTop(PageCursor, p.Y - PageCursor.Height / 2);
            PageCursor.Visibility = Visibility.Visible;
            if (!reportedPointer && currentKind == SurfaceKind.Discord)
            {
                reportedPointer = true;
                RecordLabEvent("discord", "page_pointer", "completed");
            }
        }

        private Button PageOptionButton(int index)
        {
            return index == 0 ? DiscordResume : index == 1 ? DiscordRetry : SystemBrowser;
        }

        private void FocusPageOption(int index)
        {
            pageChoice = Math.Max(0, Math.Min(2, index));
            var button = PageOptionButton(pageChoice);
            button.Focus(FocusState.Keyboard);
            // An explicit marker stays visible even when WebView2 temporarily
            // takes keyboard focus or the system suppresses its focus border.
            for (int i = 0; i < 3; i++)
            {
                var item = PageOptionButton(i);
                if (i == pageChoice)
                {
                    item.BorderBrush = optionHighlight;
                    item.BorderThickness = new Thickness(4);
                }
                else
                {
                    item.ClearValue(Control.BorderBrushProperty);
                    item.ClearValue(Control.BorderThicknessProperty);
                }
            }
        }

        private void ExecutePageOption()
        {
            if (!discordOptionsOpen || microphoneRequest != null) return;
            if (pageChoice == 0) ResumeDiscord(null, null);
            else if (pageChoice == 1) RetryDiscord(null, null);
            else OpenDiscordInSystemBrowser(null, null);
        }

        private bool HandlePageOptionsBack()
        {
            long now = clock.ElapsedMilliseconds;
            if (!discordOptionsOpen) return now - pageOptionsBackAt < 260;
            pageOptionsBackAt = now;
            ResumeDiscord(null, null);
            return true;
        }

        private void NativeChoiceKeyDown(object sender, KeyRoutedEventArgs e)
        {
            if (!discordOptionsOpen && microphoneRequest == null) return;
            switch (e.OriginalKey)
            {
                // Raw gamepad edges below own these. Swallow translated XAML
                // navigation so the same press cannot move or select twice.
                case VirtualKey.GamepadA:
                case VirtualKey.GamepadDPadLeft:
                case VirtualKey.GamepadDPadRight:
                case VirtualKey.GamepadDPadUp:
                case VirtualKey.GamepadDPadDown:
                case VirtualKey.GamepadLeftThumbstickLeft:
                case VirtualKey.GamepadLeftThumbstickRight:
                case VirtualKey.GamepadLeftThumbstickUp:
                case VirtualKey.GamepadLeftThumbstickDown:
                    e.Handled = true;
                    return;
            }
            if (!discordOptionsOpen || microphoneRequest != null) return;
            switch (e.Key)
            {
                case VirtualKey.Left:
                case VirtualKey.Up:
                    FocusPageOption(pageChoice - 1); e.Handled = true; break;
                case VirtualKey.Right:
                case VirtualKey.Down:
                    FocusPageOption(pageChoice + 1); e.Handled = true; break;
                case VirtualKey.Escape:
                    e.Handled = HandlePageOptionsBack(); break;
            }
        }

        private void ResetNativeChoice()
        {
            nativeChoice.Reset();
        }

        private void PollLabControls()
        {
            PollDiscordMenu();
            if (!discordOptionsOpen && microphoneRequest == null) return;
            var pads = Gamepad.Gamepads;
            if (pads.Count == 0) { ResetNativeChoice(); return; }
            // These modal choices are shared. Sampling all present controllers
            // avoids retaining a stale device when a controller reconnects.
            var buttons = GamepadButtons.None;
            double x = 0, y = 0;
            foreach (var pad in pads)
            {
                var sample = pad.GetCurrentReading();
                buttons |= sample.Buttons;
                if (sample.LeftThumbstickX * sample.LeftThumbstickX + sample.LeftThumbstickY * sample.LeftThumbstickY > x * x + y * y)
                {
                    x = sample.LeftThumbstickX;
                    y = sample.LeftThumbstickY;
                }
            }
            // The free-moving microphone pointer uses the stick itself. Its
            // D-pad steps are discrete choices like the page options.
            bool mic = microphoneRequest != null;
            nativeChoice.Read((buttons & GamepadButtons.A) != 0,
                (buttons & GamepadButtons.DPadLeft) != 0, (buttons & GamepadButtons.DPadRight) != 0,
                (buttons & GamepadButtons.DPadUp) != 0, (buttons & GamepadButtons.DPadDown) != 0,
                mic ? 0 : x, mic ? 0 : y,
                clock.ElapsedMilliseconds, out int move, out bool choose);
            if (mic)
            {
                UpdateMicrophoneCursor();
                if (move != 0)
                {
                    bool nativeMicrophoneAllow = move > 0;
                    (nativeMicrophoneAllow ? MicrophoneAllow : MicrophoneDeny).Focus(FocusState.Keyboard);
                    microphonePointer.Snap(nativeMicrophoneAllow);
                    DrawMicrophoneCursor();
                }
                if (choose) FinishMicrophone(microphonePointer.PointsAtAllow, true);
            }
            else
            {
                if (move != 0) FocusPageOption(pageChoice + move);
                if (choose) ExecutePageOption();
            }
        }
    }
}
