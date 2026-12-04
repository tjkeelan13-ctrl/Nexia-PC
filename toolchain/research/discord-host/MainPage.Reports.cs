using System;
using System.Collections.Generic;
using System.Linq;
using System.Net.Http;
using System.Text;
using System.Threading;
using Microsoft.Web.WebView2.Core;
using Windows.ApplicationModel;
using Windows.Storage;
using Windows.UI.Xaml;

namespace Nexia.DiscordResearch
{
    public sealed partial class MainPage
    {
        private const string LabJournalKey = "LabResults.v1", LabSendKey = "LabDelivery.v1";
        private const string LabInbox = "https://nexia-pc-crash-intake.yummy-badge-3091.chatgpt.site/v1/discord-lab";
        private LabJournal labJournal;
        private bool sendingReport;
        private static long ReportTime => DateTimeOffset.UtcNow.ToUnixTimeSeconds();
        private static string ReportSurface(SurfaceKind kind) =>
            kind == SurfaceKind.Discord ? "discord" : kind == SurfaceKind.Headset ? "headset" : kind == SurfaceKind.Video ? "video" : null;

        private void InitializeLabJournal()
        {
            var version = Package.Current.Id.Version;
            labJournal = new LabJournal(string.Format(System.Globalization.CultureInfo.InvariantCulture, "{0}.{1}.{2}.{3}",
                version.Major, version.Minor, version.Build, version.Revision));
            try
            {
                var local = ApplicationData.Current.LocalSettings.Values;
                object value;
                if (local.TryGetValue(LabJournalKey, out value))
                {
                    labJournal.Restore(value as string, ReportTime);
                    local[LabJournalKey] = labJournal.Save(ReportTime);
                }
                if (local.TryGetValue(LabSendKey, out value) && !RecentDelivery(value as ApplicationDataCompositeValue)) local.Remove(LabSendKey);
            }
            catch (Exception) { /* The current session can still report without local persistence. */ }
        }

        private static bool RecentDelivery(ApplicationDataCompositeValue record)
        {
            object field;
            return record != null && record.TryGetValue("time", out field) && field is long time &&
                time <= ReportTime && ReportTime - time < 72 * 60 * 60;
        }

        private void RecordLabEvent(string surface, string stage, string outcome)
        {
            if (labJournal == null || !labJournal.Add(surface, stage, outcome, ReportTime)) return;
            try { ApplicationData.Current.LocalSettings.Values[LabJournalKey] = labJournal.Save(ReportTime); }
            catch (Exception) { /* Keep the in-memory journal. */ }
        }

        private void RecordStartupEvent(BrowserStage stage, BrowserOutcome outcome)
        {
            // Back or suspension should preserve the last stage the player actually reached.
            if (outcome == BrowserOutcome.Cancelled || currentKind == SurfaceKind.ClearSignIn) return;
            string step;
            switch (stage)
            {
                case BrowserStage.Layout: step = "layout"; break;
                case BrowserStage.Runtime: step = "runtime"; break;
                case BrowserStage.Configure: step = "configure"; break;
                case BrowserStage.Navigate: step = "navigate"; break;
                case BrowserStage.DiscordControls: step = "discord_controls"; break;
                case BrowserStage.DiscordRecovery: step = "discord_recovery"; break;
                case BrowserStage.Ready: step = "ready"; break;
                default: return;
            }
            string result = outcome == BrowserOutcome.TimedOut ? "timed_out" : outcome == BrowserOutcome.Completed ? "completed" :
                outcome == BrowserOutcome.Failed ? "failed" : "started";
            RecordLabEvent(ReportSurface(currentKind), step, result);
        }

        private void RegisterFixtureReports(CoreWebView2 core, StartupAttempt owner)
        {
            var kind = currentKind;
            if (kind != SurfaceKind.Headset && kind != SurfaceKind.Video) return;
            var origin = ResearchPolicy.Start(kind);
            core.Settings.IsWebMessageEnabled = true;
            core.WebMessageReceived += (sender, args) =>
            {
                if (owner != attempt || kind != currentKind || sender.Source != origin || args.Source != origin) return;
                try
                {
                    string code = args.TryGetWebMessageAsString();
                    string prefix = kind == SurfaceKind.Headset ? "headset_" : "screen_";
                    string stage, outcome;
                    if (code != null && code.Length <= 32 && code.StartsWith(prefix, StringComparison.Ordinal) &&
                        LabJournal.MapMedia(code, out stage, out outcome))
                        RecordLabEvent(ReportSurface(kind), stage, outcome);
                }
                catch (Exception) { /* Only exact string codes from the packaged fixture are eligible. */ }
            };
        }

        private async void SendLabReport(object sender, RoutedEventArgs args)
        {
            if (sendingReport) return;
            var body = labJournal.Payload(ReportTime);
            if (body == null) { Notice.Text = "Run a lab test first, then return here to send its result."; return; }
            sendingReport = true;
            SendReport.IsEnabled = false;
            string id = Guid.NewGuid().ToString("D");
            try
            {
                // Keep the same ID if the inbox stored the report but its response was lost.
                var local = ApplicationData.Current.LocalSettings.Values;
                object saved, oldBody, oldId;
                ApplicationDataCompositeValue previous = null;
                if (local.TryGetValue(LabSendKey, out saved)) previous = saved as ApplicationDataCompositeValue;
                if (RecentDelivery(previous) && previous.TryGetValue("body", out oldBody) && (oldBody as string) == body &&
                    previous.TryGetValue("id", out oldId) && Guid.TryParseExact(oldId as string, "D", out var prior)) id = prior.ToString("D");
                var pending = new ApplicationDataCompositeValue();
                pending["body"] = body;
                pending["id"] = id;
                pending["time"] = ReportTime;
                local[LabSendKey] = pending;
            }
            catch (Exception) { /* Delivery can proceed without a persistent retry ID. */ }
            Notice.Text = "Sending test results to the private Nexia inbox…";
            try
            {
                using (var client = new HttpClient(new HttpClientHandler { AllowAutoRedirect = false, UseCookies = false }))
                using (var request = new HttpRequestMessage(HttpMethod.Post, LabInbox))
                using (var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(12)))
                {
                    request.Headers.Add("X-Nexia-Report-ID", id);
                    request.Content = new StringContent(body, Encoding.UTF8, "application/json");
                    using (var response = await client.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, timeout.Token))
                    {
                        IEnumerable<string> receipts;
                        if (((int)response.StatusCode == 200 || (int)response.StatusCode == 201) &&
                            response.Headers.TryGetValues("X-Nexia-Receipt", out receipts) && receipts.SequenceEqual(new[] { id }))
                            Notice.Text = "Lab report received by the private Nexia inbox. Receipt " + id + ".";
                        else Notice.Text = "The inbox did not confirm this report. Your results are saved. Choose Send lab report to retry.";
                    }
                }
            }
            catch (Exception) { Notice.Text = "No receipt was received. Your results are saved. Choose Send lab report to retry."; }
            finally
            {
                sendingReport = false;
                SendReport.IsEnabled = true;
                if (Hub.Visibility == Visibility.Visible) SendReport.Focus(FocusState.Programmatic);
            }
        }
    }
}
