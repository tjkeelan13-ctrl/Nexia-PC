using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;

namespace Nexia.DiscordResearch
{
    internal sealed class LabJournal
    {
        private const long Lifetime = 72 * 60 * 60;
        private static readonly string[] Surfaces = { "discord", "headset", "video" };
        private static readonly string[] Browser = { "layout", "runtime", "configure", "navigate", "discord_controls", "discord_recovery", "ready" };
        private static readonly string[] Details = { "page_options", "page_pointer", "microphone", "screen_picker", "screen_preview", "native_headset", "capture_support", "page_paint", "page_script", "page_network", "page_document" };
        private static readonly string[] Outcomes = { "started", "completed", "cancelled", "failed", "timed_out", "unsupported", "denied", "unavailable", "empty", "no_frame" };
        private sealed class Entry
        {
            internal long Time;
            internal string Surface, Stage, Outcome;
        }
        private readonly List<Entry> entries = new List<Entry>();
        private readonly string version;

        internal LabJournal(string version)
        {
            Version parsed;
            if (!Version.TryParse(version, out parsed) || parsed.Revision < 0 || parsed.ToString(4) != version) throw new ArgumentException("Invalid package version.");
            this.version = version;
        }

        private void Prune(long now) => entries.RemoveAll(e => e.Time > now || now - e.Time >= Lifetime);

        internal bool Add(string surface, string stage, string outcome, long now)
        {
            if (now < 0 || !Surfaces.Contains(surface) || !(Browser.Contains(stage) || Details.Contains(stage)) || !Outcomes.Contains(outcome)) return false;
            Prune(now);
            var old = entries.Find(e => e.Surface == surface && (e.Stage == stage || (Browser.Contains(stage) && Browser.Contains(e.Stage))));
            if (old != null && old.Stage == stage && old.Outcome == outcome && old.Time == now) return false;
            entries.Remove(old);
            // A different test cannot erase the preceding surface's results before a send.
            if (entries.Count(e => e.Surface == surface) >= 4)
                entries.Remove(entries.First(e => e.Surface == surface));
            entries.Add(new Entry { Time = now, Surface = surface, Stage = stage, Outcome = outcome });
            return true;
        }

        internal string Save(long now)
        {
            Prune(now);
            return version + "\n" + string.Join("\n", entries.Select(e => e.Time.ToString(CultureInfo.InvariantCulture) + "|" + e.Surface + "|" + e.Stage + "|" + e.Outcome));
        }

        internal void Restore(string local, long now)
        {
            entries.Clear();
            if (local == null || local.Length > 1800) return;
            var lines = local.Split('\n');
            if (lines[0] != version || lines.Length > 13) return;
            foreach (var line in lines.Skip(1))
            {
                var parts = line.Split('|');
                long time;
                if (parts.Length == 4 && long.TryParse(parts[0], NumberStyles.None, CultureInfo.InvariantCulture, out time) && time <= now && time > now - Lifetime)
                    Add(parts[1], parts[2], parts[3], time);
            }
        }

        internal string Payload(long now)
        {
            Prune(now);
            if (entries.Count == 0) return null;
            // Only the version and finite, allowlisted codes can reach the wire.
            return "{\"schema\":\"nexia.discord-lab/1\",\"packageVersion\":\"" + version + "\",\"events\":[" +
                string.Join(",", entries.Select(e => "{\"surface\":\"" + e.Surface + "\",\"stage\":\"" + e.Stage +
                    "\",\"outcome\":\"" + e.Outcome + "\"}")) + "]}";
        }

        internal static bool MapMedia(string code, out string stage, out string outcome)
        {
            switch (code)
            {
                case "headset_input": case "headset_opening_meter": case "headset_permission": stage = "microphone"; outcome = "started"; break;
                case "headset_timeout": case "headset_resume_timeout": stage = "microphone"; outcome = "timed_out"; break;
                case "headset_listening": stage = "microphone"; outcome = "completed"; break;
                case "headset_denied": stage = "microphone"; outcome = "denied"; break;
                case "headset_no_device": stage = "microphone"; outcome = "unavailable"; break;
                case "headset_device_error": stage = "microphone"; outcome = "failed"; break;
                case "headset_unsupported": stage = "microphone"; outcome = "unsupported"; break;
                case "screen_input": case "screen_picker": stage = "screen_picker"; outcome = "started"; break;
                case "screen_timeout": stage = "screen_picker"; outcome = "timed_out"; break;
                case "screen_no_source": stage = "screen_picker"; outcome = "empty"; break;
                case "screen_denied_or_cancelled": stage = "screen_picker"; outcome = "unavailable"; break;
                case "screen_no_activation": case "screen_device_error": stage = "screen_picker"; outcome = "failed"; break;
                case "screen_track": stage = "screen_preview"; outcome = "started"; break;
                case "screen_no_frames": stage = "screen_preview"; outcome = "no_frame"; break;
                case "screen_dark": stage = "screen_preview"; outcome = "empty"; break;
                case "screen_visible": stage = "screen_preview"; outcome = "completed"; break;
                case "screen_unsupported": stage = "screen_picker"; outcome = "unsupported"; break;
                default: stage = outcome = null; return false;
            }
            return true;
        }
    }
}
