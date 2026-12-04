using System;
using Windows.Storage;

namespace Nexia.DiscordResearch
{
    public sealed partial class MainPage
    {
        private const string LastStartupKey = "BrowserStartup.v1";

        partial void ReportBrowserStage(BrowserStage stage, BrowserOutcome outcome, int? hresult)
        {
            RecordStartupEvent(stage, outcome);
            try
            {
                var settings = ApplicationData.Current.LocalSettings.Values;
                if ((stage == BrowserStage.Ready && outcome == BrowserOutcome.Started) ||
                    outcome == BrowserOutcome.Completed || outcome == BrowserOutcome.Cancelled)
                {
                    settings.Remove(LastStartupKey);
                    return;
                }

                // Commit each transition before starting the next native call.
                // A suspended dispatcher cannot update the on-screen timeout.
                var checkpoint = new ApplicationDataCompositeValue();
                checkpoint["stage"] = stage.ToString();
                checkpoint["outcome"] = outcome.ToString();
                if (hresult.HasValue) checkpoint["code"] = hresult.Value;
                settings[LastStartupKey] = checkpoint;
            }
            catch (Exception)
            {
                // Local diagnostic storage is optional for starting the browser.
            }
        }

        private static string PreviousBrowserAttempt()
        {
            try
            {
                object saved, field;
                if (!ApplicationData.Current.LocalSettings.Values.TryGetValue(LastStartupKey, out saved)) return "";
                var record = saved as ApplicationDataCompositeValue;
                if (record == null || !record.TryGetValue("stage", out field)) return "";
                string step;
                switch (field as string)
                {
                    case "Layout": step = "controller and window layout"; break;
                    case "Runtime": step = "starting WebView2"; break;
                    case "Configure": step = "configuring the browser"; break;
                    case "Navigate": step = "loading the page"; break;
                    case "DiscordControls": step = "waiting for Discord controls"; break;
                    case "DiscordRecovery": step = "recovering the Discord page"; break;
                    case "ClearData": step = "clearing browser data"; break;
                    case "Ready": step = "displaying the page"; break;
                    default: return "";
                }
                if (!record.TryGetValue("outcome", out field)) return "";
                string message;
                switch (field as string)
                {
                    case "Started": message = "Last recorded browser step: " + step; break;
                    case "Failed": message = "Previous browser attempt failed at " + step; break;
                    case "TimedOut": message = "Previous browser attempt timed out at " + step; break;
                    default: return "";
                }
                if (record.TryGetValue("code", out field) && field is int code)
                    message += " (0x" + code.ToString("X8") + ")";
                return message + ".";
            }
            catch (Exception)
            {
                return "";
            }
        }
    }
}
