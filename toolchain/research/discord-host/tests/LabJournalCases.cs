using System;
using System.Linq;

namespace Nexia.DiscordResearch
{
    public static class LabJournalCases
    {
        public static void Run()
        {
            var j = new LabJournal("0.1.8.1");
            long t = 1000000;
            if (j.Payload(t) != null || j.Add("discord", "page_script", "password", t)) throw new Exception("Unexpected free text");
            j.Add("headset", "microphone", "denied", t);
            j.Add("video", "screen_picker", "unavailable", t);
            j.Add("discord", "navigate", "started", t);
            foreach (var stage in new[] { "page_document", "page_options", "page_network", "page_paint", "page_script" })
                j.Add("discord", stage, "failed", t);
            var payload = j.Payload(t);
            if (!payload.Contains("microphone") || !payload.Contains("screen_picker") || payload.Contains("page_document") ||
                payload.Contains(t.ToString()) || payload.Contains("navigate")) throw new Exception("Loss of earlier tests or unexpected fields");
            var other = new LabJournal("0.1.8.1");
            other.Restore(j.Save(t), t);
            if (other.Payload(t) != payload || other.Payload(t + 72 * 3600) != null) throw new Exception("Persist/expiry");
            var updated = new LabJournal("0.1.9.1");
            updated.Restore(j.Save(t), t);
            if (updated.Payload(t) != null) throw new Exception("Package attribution");
            other.Restore("0.1.8.1\n1000000|video|screen_picker|token=private", t);
            if (other.Payload(t) != null) throw new Exception("Untrusted local value");
            string step, result;
            if (LabJournal.MapMedia("https://example.invalid", out step, out result) ||
                !LabJournal.MapMedia("screen_no_frames", out step, out result) || step != "screen_preview" || result != "no_frame") throw new Exception("Media enum");
        }
    }
}
