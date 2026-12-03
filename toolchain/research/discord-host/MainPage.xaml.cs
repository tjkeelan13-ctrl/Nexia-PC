using System;
using System.Diagnostics;
using System.IO;
using System.Threading.Tasks;
using Microsoft.Web.WebView2.Core;
using Windows.ApplicationModel;
using Windows.Gaming.Input;
using Windows.UI.Core;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using WebView2 = Microsoft.UI.Xaml.Controls.WebView2;

namespace Nexia.DiscordResearch
{
    public sealed partial class MainPage : Page
    {
        private WebView2 browser;
        private SurfaceKind currentKind;
        private ContentDialog confirm;
        private Button returnFocus;
        private readonly DispatcherTimer backPoll = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(35) };
        private bool backWasDown;
        private long backHandledAt;

        public MainPage()
        {
            InitializeComponent();
            Loaded += (s, e) => Discord.Focus(FocusState.Programmatic);
            SystemNavigationManager.GetForCurrentView().BackRequested += SystemBack;
            backPoll.Tick += PollBack;
        }

        private async void OpenDiscord(object sender, RoutedEventArgs e) => await OpenAsync(SurfaceKind.Discord, Discord);
        private async void OpenHeadset(object sender, RoutedEventArgs e) => await OpenAsync(SurfaceKind.Headset, Headset);
        private async void OpenVideo(object sender, RoutedEventArgs e) => await OpenAsync(SurfaceKind.Video, Video);
        private void BackToHub(object sender, RoutedEventArgs e) => CloseBrowser();
        private async void ConfirmClear(object sender, RoutedEventArgs e)
        {
            if (confirm != null || browser != null) return;
            var dialog = new ContentDialog
            {
                Title = "Clear Discord sign-in?",
                Content = "Remove this research app’s browser sign-in, site data and saved permissions on this console.",
                PrimaryButtonText = "Clear", CloseButtonText = "Keep sign-in",
                DefaultButton = ContentDialogButton.Close
            };
            confirm = dialog;
            try
            {
                var choice = await dialog.ShowAsync();
                if (confirm != dialog) return;
                confirm = null;
                if (choice == ContentDialogResult.Primary)
                    await OpenAsync(SurfaceKind.ClearSignIn, ClearSignIn);
            }
            finally { if (confirm == dialog) confirm = null; }
        }

        private void ExitLab(object sender, RoutedEventArgs e)
        {
            CloseBrowser();
            Application.Current.Exit();
        }

        private static bool BackDown()
        {
            foreach (var pad in Gamepad.Gamepads)
                if ((pad.GetCurrentReading().Buttons & GamepadButtons.B) != 0) return true;
            return false;
        }

        // Embedded browser focus can consume routed XAML key events. Read only B,
        // only while a browser surface is open, and never synthesize website input.
        private void PollBack(object sender, object args)
        {
            bool down = BackDown();
            bool pressed = down && !backWasDown;
            backWasDown = down;
            if (pressed && browser != null)
            {
                backHandledAt = Stopwatch.GetTimestamp();
                CloseBrowser();
            }
        }

        private void SystemBack(object sender, BackRequestedEventArgs args)
        {
            if (browser == null)
            {
                // A system Back event can follow the same button edge already
                // handled by the WebView-focus fallback.
                if (backHandledAt != 0 && Stopwatch.GetTimestamp() - backHandledAt < Stopwatch.Frequency / 3)
                    args.Handled = true;
                backHandledAt = 0;
                return;
            }
            args.Handled = true;
            CloseBrowser();
        }

        private async Task OpenAsync(SurfaceKind kind, Button trigger)
        {
            if (browser != null) return;
            WebView2 view = null;
            try
            {
                view = new WebView2();
                if (kind == SurfaceKind.Discord)
                {
                    // Xbox maps left stick / A / right stick to point, click
                    // and scroll once the user engages this web control.
                    view.IsFocusEngagementEnabled = true;
                    view.RequiresPointer = RequiresPointer.WhenEngaged;
                }
                browser = view;
                currentKind = kind;
                returnFocus = trigger;
                Notice.Text = "Opening the browser…";
                Hub.Visibility = Visibility.Collapsed;
                BrowserPanel.Visibility = Visibility.Visible;
                Surface.Children.Add(view);
                Back.Focus(FocusState.Programmatic);
                backWasDown = BackDown();
                backPoll.Start();
                await view.EnsureCoreWebView2Async();
                if (view != browser) return;
                var core = view.CoreWebView2;
                if (kind == SurfaceKind.ClearSignIn)
                {
                    await core.Profile.ClearBrowsingDataAsync();
                    if (view == browser)
                    {
                        CloseBrowser();
                        Notice.Text = "This console’s research browser sign-in and site data were cleared.";
                    }
                    return;
                }
                var settings = core.Settings;
                settings.AreDevToolsEnabled = false;
                settings.AreDefaultContextMenusEnabled = false;
                settings.IsWebMessageEnabled = false;
                settings.AreHostObjectsAllowed = false;
                settings.IsStatusBarEnabled = false;
                settings.IsPasswordAutosaveEnabled = false;
                settings.IsGeneralAutofillEnabled = false;

                core.NavigationStarting += OnNavigation;
                core.NavigationCompleted += OnNavigated;
                core.NewWindowRequested += OnPopup;
                core.PermissionRequested += OnPermission;
                core.DownloadStarting += OnDownload;
                core.ProcessFailed += OnProcessFailed;
                if (kind != SurfaceKind.Discord)
                {
                    var folder = Path.Combine(Package.Current.InstalledLocation.Path, "Assets", "DiscordProbe");
                    core.SetVirtualHostNameToFolderMapping(ResearchPolicy.LocalHost, folder, CoreWebView2HostResourceAccessKind.Deny);
                }
                core.Navigate(ResearchPolicy.Start(kind));
            }
            catch (Exception)
            {
                if (view == browser)
                {
                    CloseBrowser();
                    Notice.Text = kind == SurfaceKind.ClearSignIn ?
                        "This runtime could not clear site data. Use Discord’s sign-out or reset this research app’s data in Device Portal." :
                        "The browser could not start. Check the Xbox WebView2 runtime and this app’s dependencies.";
                }
            }
        }

        private bool Active(CoreWebView2 sender) => browser != null && sender == browser.CoreWebView2;

        private void OnNavigation(CoreWebView2 sender, CoreWebView2NavigationStartingEventArgs args)
        {
            if (Active(sender) && ResearchPolicy.NavigationAllowed(currentKind, args.Uri)) return;
            args.Cancel = true;
            if (Active(sender)) Notice.Text = "This destination is outside the current test.";
        }

        private void OnNavigated(CoreWebView2 sender, CoreWebView2NavigationCompletedEventArgs args)
        {
            if (!Active(sender)) return;
            if (!args.IsSuccess)
            {
                // Keep the specific reason shown by a cancelled navigation.
                if (args.WebErrorStatus != CoreWebView2WebErrorStatus.OperationCanceled)
                    Notice.Text = "This page could not load in the research host.";
                return;
            }
            Notice.Text = currentKind == SurfaceKind.Discord ?
                "A to engage the page  ·  Left stick to point  ·  A to select  ·  Right stick to scroll  ·  B to return" :
                "Press B to return to tests and close this session.";
            browser.Focus(FocusState.Programmatic);
        }

        private void OnPopup(CoreWebView2 sender, CoreWebView2NewWindowRequestedEventArgs args)
        {
            args.Handled = true;
            if (Active(sender)) Notice.Text = "This page requested another window. This test supports a single window.";
        }

        private void OnDownload(CoreWebView2 sender, CoreWebView2DownloadStartingEventArgs args)
        {
            args.Cancel = true;
            args.Handled = true;
            if (Active(sender)) Notice.Text = "File downloads are disabled in this research host.";
        }

        private void OnPermission(CoreWebView2 sender, CoreWebView2PermissionRequestedEventArgs args)
        {
            // Only the trusted local headset test or the active official client
            // may ask the browser to show its own microphone permission prompt.
            // Camera capture is disabled. Receiving video needs no camera grant.
            bool microphonePrompt = Active(sender) && currentKind != SurfaceKind.Video && args.IsUserInitiated &&
                args.PermissionKind == CoreWebView2PermissionKind.Microphone &&
                ResearchPolicy.MediaOriginAllowed(currentKind, sender.Source, args.Uri);
            if (microphonePrompt)
            {
                // Some older Xbox runtimes expose the standard browser prompt
                // without the newer per-request lifetime setting.
                try { args.SavesInProfile = false; }
                catch (Exception) { Notice.Text = "This browser manages microphone permission. Clear sign-in and site data to reset its saved choices."; }
            }
            args.State = microphonePrompt ? CoreWebView2PermissionState.Default : CoreWebView2PermissionState.Deny;
        }

        private void OnProcessFailed(CoreWebView2 sender, CoreWebView2ProcessFailedEventArgs args)
        {
            if (!Active(sender)) return;
            CloseBrowser();
            Notice.Text = "The browser process stopped. You can start a fresh test.";
        }

        internal void CloseBrowser()
        {
            if (confirm != null)
            {
                var dialog = confirm;
                confirm = null;
                dialog.Hide();
            }
            var view = browser;
            if (view == null) return;
            browser = null;
            backPoll.Stop();
            try { view.Close(); } catch (Exception) { }
            Surface.Children.Remove(view);
            BrowserPanel.Visibility = Visibility.Collapsed;
            Hub.Visibility = Visibility.Visible;
            Notice.Text = "Browser session closed.";
            returnFocus?.Focus(FocusState.Programmatic);
        }
    }
}
