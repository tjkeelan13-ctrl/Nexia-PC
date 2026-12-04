using System;
using System.IO;
using System.Threading.Tasks;
using Microsoft.Web.WebView2.Core;
using Windows.ApplicationModel;
using Windows.UI.Xaml;

namespace Nexia.DiscordResearch
{
    public sealed partial class MainPage
    {
        private DiscordBootState discordBoot;
        private string discordSampleScript;
        private int discordInitialRetry;
        private bool discordObserverInstalled;

        private async Task InstallDiscordObserver(CoreWebView2 core, StartupAttempt owner)
        {
            discordBoot = new DiscordBootState();
            discordInitialRetry = discordRetryNumber;
            discordObserverInstalled = false;
            var folder = Path.Combine(Package.Current.InstalledLocation.Path, "Assets", "Host");
            string controls = File.ReadAllText(Path.Combine(folder, "DiscordControls.js"));
            // Even a runtime without document-start injection can still tell us
            // whether the public sign-in controls are visible and hit-testable.
            discordSampleScript = "(() => {if (window !== window.top || " +
                "(location.origin !== 'https://discord.com' && location.origin !== 'https://www.discord.com')) return -1; const ready=(" + controls +
                "\n); const read=window.__nexiaDiscordBoot; return (typeof read==='function'?read():0) | (ready?1:0);})()";
            try
            {
                await core.AddScriptToExecuteOnDocumentCreatedAsync(File.ReadAllText(Path.Combine(folder, "DiscordBoot.js")));
                if (owner == attempt) discordObserverInstalled = true;
            }
            catch (Exception)
            {
                if (owner == attempt) RecordLabEvent("discord", "page_document", "unsupported");
            }
        }

        private async void DiscordDocumentLoaded(StartupAttempt owner, CoreWebView2NavigationCompletedEventArgs args)
        {
            var core = browser.CoreWebView2;
            Uri address;
            if (!Uri.TryCreate(core.Source, UriKind.Absolute, out address) ||
                address.Scheme != Uri.UriSchemeHttps || !address.IsDefaultPort ||
                (address.Host != "discord.com" && address.Host != "www.discord.com"))
            {
                OfferDiscordRecovery("This page is outside the Discord client. You can open official sign-in.");
                return;
            }
            int status = 0;
            try { status = args.HttpStatusCode; } catch (Exception) { }
            if (status >= 400 || !args.IsSuccess)
            {
                RecordLabEvent("discord", "page_network", "failed");
                OfferDiscordRecovery(status >= 400 ? "Discord returned HTTP " + status + "." :
                    "Discord navigation failed (" + args.WebErrorStatus + ").");
                return;
            }

            // Give the player a real pointer even if Discord never paints its controls.
            if (!discordOptionsOpen && microphoneRequest == null)
            {
                browser.Focus(FocusState.Programmatic);
                SetPagePointer(true);
            }
            var id = args.NavigationId;
            discordBoot.NewDocument();
            RecordLabEvent("discord", "page_document", "completed");
            Enter(BrowserStage.DiscordControls);
            owner.ExpectNavigation(id);
            DiscordBootFlags reported = 0;
            try
            {
                while (owner == attempt && owner.Stage == BrowserStage.DiscordControls && owner.MatchesNavigation(id))
                {
                    var result = await core.ExecuteScriptAsync(discordSampleScript);
                    if (owner != attempt || owner.Stage != BrowserStage.DiscordControls || !owner.MatchesNavigation(id)) return;
                    DiscordBootFlags flags;
                    if (!DiscordBootState.TryRead(result, out flags))
                    {
                        RecordLabEvent("discord", "page_script", "unavailable");
                        OfferDiscordRecovery("The browser could not check the Discord document.");
                        return;
                    }
                    discordBoot.Observe(flags);
                    var added = flags & ~reported;
                    reported |= flags;
                    if ((added & DiscordBootFlags.ScriptLoadFailed) != 0)
                        RecordLabEvent("discord", "page_network", "failed");
                    if ((added & DiscordBootFlags.ScriptError) != 0)
                        RecordLabEvent("discord", "page_script", "failed");
                    if ((added & DiscordBootFlags.ContentfulPaint) != 0)
                        RecordLabEvent("discord", "page_paint", "completed");
                    if (discordBoot.IsReady)
                    {
                        RecordLabEvent("discord", "discord_controls", "completed");
                        Enter(BrowserStage.Ready);
                        if (!discordOptionsOpen)
                        {
                            Notice.Text = DiscordPointerHint;
                            if (microphoneRequest == null)
                            {
                                browser.Focus(FocusState.Programmatic);
                                SetPagePointer(true);
                            }
                        }
                        return;
                    }
                    await Task.Delay(900);
                }
            }
            catch (Exception)
            {
                if (owner == attempt && owner.Stage == BrowserStage.DiscordControls && owner.MatchesNavigation(id))
                {
                    RecordLabEvent("discord", "page_script", "unavailable");
                    OfferDiscordRecovery("Discord opened, but this browser could not check the document.");
                }
            }
        }

        private void DiscordControlsTimedOut()
        {
            RecordLabEvent("discord", "discord_controls", "timed_out");
            if (discordBoot.Has(DiscordBootFlags.Observed))
            {
                if (!discordBoot.Has(DiscordBootFlags.Children))
                    RecordLabEvent("discord", "page_document", "empty");
                if (discordBoot.Has(DiscordBootFlags.PaintObservable) && !discordBoot.Has(DiscordBootFlags.ContentfulPaint))
                    RecordLabEvent("discord", "page_paint", "no_frame");
            }
            else if (discordObserverInstalled) RecordLabEvent("discord", "page_document", "unavailable");
            if (discordBoot.TrySignIn(discordOptionsOpen || microphoneRequest != null, discordInitialRetry != discordRetryNumber))
            {
                try
                {
                    RecordLabEvent("discord", "discord_recovery", "started");
                    Enter(BrowserStage.Navigate);
                    browser.CoreWebView2.Navigate(DiscordLogin);
                    return;
                }
                catch (Exception) { RecordLabEvent("discord", "discord_recovery", "failed"); }
            }
            OfferDiscordRecovery(discordBoot.Failure(), BrowserOutcome.TimedOut);
        }
    }
}
