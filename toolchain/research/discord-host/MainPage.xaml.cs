using System;
using System.Diagnostics;
using System.IO;
using Microsoft.Web.WebView2.Core;
using Windows.ApplicationModel;
using Windows.Foundation;
using Windows.Gaming.Input;
using Windows.UI.Core;
using Windows.UI.Xaml;
using Windows.UI.Xaml.Controls;
using CoreInitializedArgs = Microsoft.UI.Xaml.Controls.CoreWebView2InitializedEventArgs;
using WebView2 = Microsoft.UI.Xaml.Controls.WebView2;

namespace Nexia.DiscordResearch
{
    public sealed partial class MainPage : Page
    {
        private WebView2 browser;
        private SurfaceKind currentKind;
        private TypedEventHandler<WebView2, CoreInitializedArgs> initialized;
        private StartupAttempt attempt;
        private readonly Stopwatch clock = Stopwatch.StartNew();
        private int displayedSeconds;
        private string pendingFailure;
        private int? pendingHresult;

        partial void ReportBrowserStage(BrowserStage stage, BrowserOutcome outcome, int? hresult);
        private ContentDialog confirm;
        private Button returnFocus;
        private readonly DispatcherTimer backPoll = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(35) };
        private bool backWasDown;
        private long backHandledAt;

        public MainPage()
        {
            InitializeComponent();
            InitializeLabJournal();
            InitializeLabControls();
            Notice.Text = PreviousBrowserAttempt();
            Loaded += (s, e) => Discord.Focus(FocusState.Programmatic);
            SystemNavigationManager.GetForCurrentView().BackRequested += SystemBack;
            backPoll.Tick += PollBack;
        }

        private void OpenDiscord(object sender, RoutedEventArgs e) => Open(SurfaceKind.Discord, Discord);
        private void OpenHeadset(object sender, RoutedEventArgs e) => Open(SurfaceKind.Headset, Headset);
        private void OpenVideo(object sender, RoutedEventArgs e) => Open(SurfaceKind.Video, Video);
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
                    Open(SurfaceKind.ClearSignIn, ClearSignIn);
            }
            finally { if (confirm == dialog) confirm = null; }
        }

        private void ExitLab(object sender, RoutedEventArgs e)
        {
            CloseBrowser();
            Application.Current.Exit();
        }

        private static bool ButtonDown(GamepadButtons button)
        {
            foreach (var pad in Gamepad.Gamepads)
                if ((pad.GetCurrentReading().Buttons & button) != 0) return true;
            return false;
        }

        // Embedded browser focus can consume routed XAML key events. Poll native actions
        // only while a browser surface is open, and never synthesize website input.
        private void PollBack(object sender, object args)
        {
            bool down = ButtonDown(GamepadButtons.B);
            bool pressed = down && !backWasDown;
            backWasDown = down;
            if (pressed && browser != null)
            {
                if (HandleMicrophoneBack() || HandlePageOptionsBack()) return;
                backHandledAt = Stopwatch.GetTimestamp();
                CloseBrowser();
                return;
            }
            PollLabControls();
            var active = attempt;
            if (active == null) return;
            if (pendingFailure != null)
            {
                Fail(pendingFailure, pendingHresult);
                return;
            }
            if (active.Expired(clock.ElapsedMilliseconds))
            {
                if (currentKind == SurfaceKind.Discord && active.Stage == BrowserStage.DiscordControls)
                    DiscordControlsTimedOut();
                else if (currentKind == SurfaceKind.Discord && active.Stage == BrowserStage.Navigate)
                    OfferDiscordRecovery("Discord did not finish loading.", BrowserOutcome.TimedOut);
                else Fail("No response within " + active.LimitSeconds + " seconds.", null, BrowserOutcome.TimedOut);
                return;
            }
            if (active.Stage == BrowserStage.Layout && browser != null && browser.IsLoaded && browser.XamlRoot != null &&
                browser.ActualWidth > 0 && browser.ActualHeight > 0)
            {
                Enter(BrowserStage.Runtime);
                InitializeBrowser(browser, active);
            }
            else if (active.LimitSeconds > 0)
            {
                ShowProgress();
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
            if (!HandleMicrophoneBack() && !HandlePageOptionsBack()) CloseBrowser();
        }

        private static string StageName(BrowserStage stage)
        {
            switch (stage)
            {
                case BrowserStage.Layout: return "Preparing the browser surface";
                case BrowserStage.Runtime: return "Starting the Xbox web runtime";
                case BrowserStage.Configure: return "Configuring the browser";
                case BrowserStage.Navigate: return "Loading the first page";
                case BrowserStage.DiscordControls: return "Waiting for Discord controls";
                case BrowserStage.DiscordRecovery: return "Discord page recovery";
                case BrowserStage.ClearData: return "Clearing browser data";
                default: return "Browser session";
            }
        }

        private void ShowProgress()
        {
            var seconds = attempt.Seconds(clock.ElapsedMilliseconds);
            if (discordOptionsOpen || displayedSeconds == seconds) return;
            displayedSeconds = seconds;
            string label = StageName(attempt.Stage);
            if (currentKind == SurfaceKind.Discord && discordBoot != null && discordBoot.TriedSignIn &&
                attempt.Stage == BrowserStage.Navigate) label = "Discord stayed blank · Opening official sign-in";
            Notice.Text = label + "  ·  " + seconds + "/" + attempt.LimitSeconds + " s  ·  B to return";
        }

        private void Enter(BrowserStage stage)
        {
            attempt.Enter(stage, clock.ElapsedMilliseconds);
            ReportBrowserStage(stage, stage == BrowserStage.Ready ? BrowserOutcome.Completed : BrowserOutcome.Started, null);
            displayedSeconds = -1;
            if (attempt.LimitSeconds > 0) ShowProgress();
        }

        private void Open(SurfaceKind kind, Button trigger)
        {
            if (attempt != null) return;
            attempt = new StartupAttempt();
            currentKind = kind;
            discordBoot = null;
            discordOptionsOpen = false;
            reportedPointer = false;
            pageOptionsBackAt = -1000;
            discordMenuWasDown = kind == SurfaceKind.Discord && ButtonDown(GamepadButtons.Menu);
            SetDiscordActions(false);
            returnFocus = trigger;
            Enter(BrowserStage.Layout);
            try
            {
                Hub.Visibility = Visibility.Collapsed;
                BrowserPanel.Visibility = Visibility.Visible;
                Back.Focus(FocusState.Programmatic);
                backWasDown = ButtonDown(GamepadButtons.B);
                backPoll.Start();
                var view = new WebView2();
                browser = view;
                // The Page owns the Xbox mouse mode while web content is active.
                // Keeping engagement off avoids consuming the first real click.
                view.IsFocusEngagementEnabled = false;
                var active = attempt;
                initialized = (sender, args) => OnInitialized(active, args);
                view.CoreWebView2Initialized += initialized;
                AttachBrowserSurface(view);
            }
            catch (Exception ex) { Fail("The browser surface could not open.", ex.HResult); }
        }

        private void OnInitialized(StartupAttempt owner, CoreInitializedArgs args)
        {
            if (owner != attempt || args.Exception == null) return;
            // WinUI can report a creation error through this event even if the
            // async action never throws. Close on the next tick, outside WinUI's callback.
            attempt.RuntimeError = args.Exception.HResult;
            DeferFailure("The browser runtime could not initialize.", attempt.RuntimeError);
        }

        private async void InitializeBrowser(WebView2 view, StartupAttempt active)
        {
            try
            {
                await view.EnsureCoreWebView2Async();
                if (active != attempt)
                {
                    // A controller may have been created after Back or a deadline.
                    // Close it without touching a newer view or starting any URL.
                    TryClose(view);
                    return;
                }
                if (active.RuntimeError.HasValue || view.CoreWebView2 == null)
                {
                    Fail("The browser runtime returned no usable browser.", active.RuntimeError);
                    return;
                }
                var core = view.CoreWebView2;
                if (currentKind == SurfaceKind.ClearSignIn)
                {
                    Enter(BrowserStage.ClearData);
                    await core.Profile.ClearBrowsingDataAsync();
                    if (active == attempt)
                    {
                        ReportBrowserStage(BrowserStage.ClearData, BrowserOutcome.Completed, null);
                        CloseSurface();
                        Notice.Text = "This console’s research browser sign-in and site data were cleared.";
                    }
                    return;
                }
                Enter(BrowserStage.Configure);
                var settings = core.Settings;
                settings.AreDevToolsEnabled = false;
                settings.AreDefaultContextMenusEnabled = false;
                settings.IsWebMessageEnabled = false;
                settings.AreHostObjectsAllowed = false;
                settings.IsStatusBarEnabled = false;
                settings.IsPasswordAutosaveEnabled = false;
                settings.IsGeneralAutofillEnabled = false;

                // Hold a managed session identity. COM may project a different
                // wrapper for the same native browser on the next event.
                core.NavigationStarting += (sender, args) => OnNavigation(active, args);
                core.NavigationCompleted += (sender, args) => OnNavigated(active, args);
                core.NewWindowRequested += (sender, args) => OnPopup(active, args);
                core.PermissionRequested += (sender, args) => OnPermission(active, sender, args);
                core.DownloadStarting += (sender, args) => OnDownload(active, args);
                core.ProcessFailed += (sender, args) => OnProcessFailed(active, args);
                if (currentKind == SurfaceKind.Discord)
                {
                    await InstallDiscordObserver(core, active);
                    if (active != attempt) return;
                }
                else
                {
                    RegisterFixtureReports(core, active);
                    var folder = Path.Combine(Package.Current.InstalledLocation.Path, "Assets", "DiscordProbe");
                    core.SetVirtualHostNameToFolderMapping(ResearchPolicy.LocalHost, folder, CoreWebView2HostResourceAccessKind.Deny);
                }
                Enter(BrowserStage.Navigate);
                core.Navigate(ResearchPolicy.Start(currentKind));
            }
            catch (Exception ex)
            {
                if (active == attempt) Fail("The browser operation failed.", ex.HResult);
            }
        }

        private void OnNavigation(StartupAttempt owner, CoreWebView2NavigationStartingEventArgs args)
        {
            if (owner == attempt && ResearchPolicy.NavigationAllowed(currentKind, args.Uri))
            {
                if (currentKind == SurfaceKind.Discord && attempt.Stage != BrowserStage.Navigate)
                    Enter(BrowserStage.Navigate);
                FinishMicrophone(false, false);
                attempt.ExpectNavigation(args.NavigationId);
                return;
            }
            args.Cancel = true;
            if (owner != attempt) return;
            if (attempt.Stage == BrowserStage.Navigate)
            {
                // A newly created control can emit an initial empty navigation.
                // Only a redirect from the requested page can fail its startup.
                if (attempt.HasNavigation) DeferFailure("The first page redirected outside this test.");
            }
            else Notice.Text = "This destination is outside the current test.";
        }

        private void OnNavigated(StartupAttempt owner, CoreWebView2NavigationCompletedEventArgs args)
        {
            if (owner != attempt || pendingFailure != null || !attempt.MatchesNavigation(args.NavigationId)) return;
            if (currentKind == SurfaceKind.Discord)
            {
                DiscordDocumentLoaded(owner, args);
                return;
            }
            if (!args.IsSuccess)
            {
                string why = "Page load failed (" + args.WebErrorStatus + ").";
                if (attempt.Stage == BrowserStage.Navigate) DeferFailure(why);
                else Notice.Text = why + "  B to return.";
                return;
            }
            if (attempt.Stage == BrowserStage.Navigate) Enter(BrowserStage.Ready);
            SetPagePointer(true);
            Notice.Text = "Left stick to point  ·  A to select  ·  B to return";
            if (currentKind == SurfaceKind.Video) ShowScreenCaptureSupport();
            if (microphoneRequest == null) browser.Focus(FocusState.Programmatic);
        }

        private void OnPopup(StartupAttempt owner, CoreWebView2NewWindowRequestedEventArgs args)
        {
            args.Handled = true;
            if (owner == attempt) Notice.Text = "This page requested another window. This test supports a single window.";
        }

        private void OnDownload(StartupAttempt owner, CoreWebView2DownloadStartingEventArgs args)
        {
            args.Cancel = true;
            args.Handled = true;
            if (owner == attempt) Notice.Text = "File downloads are disabled in this research host.";
        }

        private void OnProcessFailed(StartupAttempt owner, CoreWebView2ProcessFailedEventArgs args)
        {
            if (owner != attempt) return;
            DeferFailure("Browser process failure (" + args.ProcessFailedKind + ").");
        }

        private void DeferFailure(string reason, int? hresult = null)
        {
            if (pendingFailure != null) return;
            pendingFailure = reason;
            pendingHresult = hresult;
        }

        private void Fail(string reason, int? hresult = null, BrowserOutcome outcome = BrowserOutcome.Failed)
        {
            if (attempt == null) return;
            var stage = attempt.Stage;
            ReportBrowserStage(stage, outcome, hresult);
            CloseSurface();
            string code = hresult.HasValue ? " (0x" + hresult.Value.ToString("X8") + ")" : "";
            Notice.Text = StageName(stage) + " · " + reason + code + "  Select a test to retry.";
        }

        internal void CloseBrowser()
        {
            if (attempt != null && attempt.Stage != BrowserStage.Ready)
                ReportBrowserStage(attempt.Stage, BrowserOutcome.Cancelled, null);
            CloseSurface();
        }

        private static void TryClose(WebView2 view)
        {
            try { view.Close(); } catch (Exception) { }
        }

        private void CloseSurface()
        {
            CloseNativeHeadset();
            FinishMicrophone(false, false);
            if (confirm != null)
            {
                var dialog = confirm;
                confirm = null;
                dialog.Hide();
            }
            var view = browser;
            if (attempt == null) return;
            attempt = null;
            browser = null;
            pendingFailure = null;
            pendingHresult = null;
            backPoll.Stop();
            SetPagePointer(false);
            if (view != null)
            {
                if (initialized != null) view.CoreWebView2Initialized -= initialized;
                initialized = null;
                TryClose(view);
                DetachBrowserSurface();
            }
            BrowserPanel.Visibility = Visibility.Collapsed;
            Hub.Visibility = Visibility.Visible;
            Notice.Text = "Browser session closed.";
            returnFocus?.Focus(FocusState.Programmatic);
        }
    }
}
