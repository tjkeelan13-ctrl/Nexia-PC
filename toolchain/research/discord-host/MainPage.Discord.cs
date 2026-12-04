using System;
using System.IO;
using System.Threading.Tasks;
using Microsoft.Web.WebView2.Core;
using Windows.ApplicationModel;
using Windows.Gaming.Input;
using Windows.System;
using Windows.UI.Xaml;

namespace Nexia.DiscordResearch
{
    public sealed partial class MainPage
    {
        private const string DiscordLogin = "https://discord.com/login";
        private string discordControlsCheck;
        private int discordRetryNumber;

        private const string DiscordPointerHint = "Left stick to point  ·  A to select  ·  Menu for page options  ·  B to return";
        private bool discordMenuWasDown;
        private bool discordOptionsOpen;
        private bool browserLaunchInProgress;

        private void SetDiscordActions(bool options)
        {
            discordOptionsOpen = options;
            ResetNativeChoice();
            SetPagePointer(false);
            Surface.IsHitTestVisible = !options;
            if (browser != null) browser.IsTabStop = !options;
            DiscordOptions.Visibility = currentKind == SurfaceKind.Discord && !options ? Visibility.Visible : Visibility.Collapsed;
            var visibility = options ? Visibility.Visible : Visibility.Collapsed;
            DiscordResume.Visibility = DiscordRetry.Visibility = SystemBrowser.Visibility = visibility;
        }

        private void PollDiscordMenu()
        {
            if (currentKind != SurfaceKind.Discord || browser == null) return;
            bool down = ButtonDown(GamepadButtons.Menu);
            bool pressed = down && !discordMenuWasDown;
            discordMenuWasDown = down;
            if (!pressed || microphoneRequest != null) return;
            if (discordOptionsOpen) ResumeDiscord(null, null);
            else PageOptions(null, null);
        }

        private void PageOptions(object sender, RoutedEventArgs e)
        {
            if (currentKind != SurfaceKind.Discord || browser == null || microphoneRequest != null) return;
            SetDiscordActions(true);
            if (browser.IsFocusEngaged) browser.RemoveFocusEngagement();
            Notice.Text = "Use the D-pad and A to choose. Resume page continues this browser session.";
            FocusPageOption(0);
            RecordLabEvent("discord", "page_options", "started");
        }

        private void ResumeDiscord(object sender, RoutedEventArgs e)
        {
            if (!discordOptionsOpen || currentKind != SurfaceKind.Discord || browser == null || microphoneRequest != null) return;
            RecordLabEvent("discord", "page_options", "completed");
            SetDiscordActions(false);
            SetPagePointer(true);
            if (attempt.LimitSeconds > 0) { displayedSeconds = -1; ShowProgress(); }
            else Notice.Text = DiscordPointerHint;
            browser.Focus(FocusState.Programmatic);
        }

        private void OfferDiscordRecovery(string reason, BrowserOutcome outcome = BrowserOutcome.Failed)
        {
            if (attempt == null || currentKind != SurfaceKind.Discord) return;
            // Leave the live page in place. A slow site or an unfamiliar layout can
            // still be used, and retrying sign-in must be the player's decision.
            ReportBrowserStage(attempt.Stage, outcome, null);
            attempt.Enter(BrowserStage.DiscordRecovery, clock.ElapsedMilliseconds);
            string version = "";
            try
            {
                string browserVersion = browser.CoreWebView2.Environment.BrowserVersionString;
                if (int.TryParse(browserVersion.Split('.')[0], out int major) && major > 0)
                    version = "  WebView2 " + major + ".";
            }
            catch (Exception) { }
            bool alreadyInOptions = discordOptionsOpen;
            SetDiscordActions(true);
            Notice.Text = reason + version + "  Retry sign-in here or open the system browser.";
            if (!alreadyInOptions && microphoneRequest == null)
            {
                if (browser.IsFocusEngaged) browser.RemoveFocusEngagement();
                FocusPageOption(1);
            }
        }

        private async void DiscordDocumentLoaded(StartupAttempt owner, CoreWebView2NavigationCompletedEventArgs args)
        {
            var core = browser.CoreWebView2;
            // HTTP failures can still count as completed browser navigations.
            int status = 0;
            try { status = args.HttpStatusCode; } catch (Exception) { }
            if (status >= 400 || !args.IsSuccess)
            {
                OfferDiscordRecovery(status >= 400 ? "Discord returned HTTP " + status + "." :
                    "Discord navigation failed (" + args.WebErrorStatus + ").");
                return;
            }
            var id = args.NavigationId;
            Enter(BrowserStage.DiscordControls);
            owner.ExpectNavigation(id);
            try
            {
                if (discordControlsCheck == null)
                    discordControlsCheck = File.ReadAllText(Path.Combine(Package.Current.InstalledLocation.Path,
                        "Assets", "Host", "DiscordControls.js"));
                while (owner == attempt && owner.Stage == BrowserStage.DiscordControls && owner.MatchesNavigation(id))
                {
                    var result = await core.ExecuteScriptAsync(discordControlsCheck);
                    if (owner != attempt || owner.Stage != BrowserStage.DiscordControls || !owner.MatchesNavigation(id)) return;
                    if (result == "true")
                    {
                        Enter(BrowserStage.Ready);
                        if (!discordOptionsOpen)
                        {
                            Notice.Text = DiscordPointerHint;
                            if (microphoneRequest == null) browser.Focus(FocusState.Programmatic);
                        }
                        return;
                    }
                    await Task.Delay(900);
                }
            }
            catch (Exception)
            {
                if (owner == attempt && owner.Stage == BrowserStage.DiscordControls && owner.MatchesNavigation(id))
                    OfferDiscordRecovery("Discord opened, but this browser could not verify its controls.");
            }
        }

        private async void RetryDiscord(object sender, RoutedEventArgs e)
        {
            var owner = attempt;
            if (owner == null || currentKind != SurfaceKind.Discord || browser == null ||
                DiscordRetry.Visibility != Visibility.Visible) return;
            RecordLabEvent("discord", "page_options", "completed");
            if (browser.CoreWebView2 == null)
            {
                // A stalled runtime still leaves the native menu operable.
                CloseBrowser();
                Open(SurfaceKind.Discord, Discord);
                return;
            }
            var retry = ++discordRetryNumber;
            var core = browser.CoreWebView2;
            SetDiscordActions(false);
            Back.Focus(FocusState.Programmatic);
            try
            {
                core.Stop();
                Enter(BrowserStage.Navigate);
                // Request a fresh copy of the sign-in document and scripts. The
                // DiskCache flag leaves cookies, passwords and local storage intact.
                try { await core.Profile.ClearBrowsingDataAsync(CoreWebView2BrowsingDataKinds.DiskCache); }
                catch (Exception) { /* Older runtimes can still open the direct sign-in URL. */ }
                if (owner != attempt || owner.Stage != BrowserStage.Navigate || owner.HasNavigation || retry != discordRetryNumber) return;
                core.Navigate(DiscordLogin);
            }
            catch (Exception)
            {
                if (owner == attempt && retry == discordRetryNumber) OfferDiscordRecovery("Could not reopen Discord sign-in.");
            }
        }

        private async void OpenDiscordInSystemBrowser(object sender, RoutedEventArgs e)
        {
            var owner = attempt;
            if (owner == null || browserLaunchInProgress || currentKind != SurfaceKind.Discord || SystemBrowser.Visibility != Visibility.Visible) return;
            browserLaunchInProgress = true;
            RecordLabEvent("discord", "page_options", "completed");
            try
            {
                if (await Launcher.LaunchUriAsync(new Uri(DiscordLogin), new LauncherOptions { IgnoreAppUriHandlers = true })) return;
            }
            catch (Exception) { }
            finally { browserLaunchInProgress = false; }
            if (owner == attempt) Notice.Text = "The system browser could not open. You can retry Discord sign-in here.";
        }
    }
}
