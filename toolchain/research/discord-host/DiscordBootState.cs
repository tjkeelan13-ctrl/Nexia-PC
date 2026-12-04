using System;

namespace Nexia.DiscordResearch
{
    [Flags]
    internal enum DiscordBootFlags
    {
        Controls = 1, Observed = 2, Mount = 4, Children = 8, PaintObservable = 16,
        ContentfulPaint = 32, ScriptLoadFailed = 64, ScriptError = 128, Interacted = 256
    }

    internal sealed class DiscordBootState
    {
        internal DiscordBootFlags Flags { get; private set; }
        internal bool TriedSignIn { get; private set; }
        private bool used;

        internal void NewDocument() { Flags = 0; }

        internal static bool TryRead(string value, out DiscordBootFlags sample)
        {
            int number;
            sample = 0;
            if (!int.TryParse(value, out number) || number < 0 || number > 511) return false;
            sample = (DiscordBootFlags)number;
            return true;
        }

        internal void Observe(DiscordBootFlags sample)
        {
            Flags = sample;
            used |= IsReady || Has(DiscordBootFlags.Interacted);
        }

        // Layout and hit-testing can succeed before the browser reports painting
        // any content. Old runtimes might not expose the paint timing API.
        internal bool IsReady => Has(DiscordBootFlags.Controls) &&
            (!Has(DiscordBootFlags.PaintObservable) || Has(DiscordBootFlags.ContentfulPaint));

        internal bool TrySignIn(bool inOptions, bool manuallyRetried)
        {
            // A shell that has visibly painted could be a slow or different
            // signed-in layout. Leave it in place, as for any user interaction.
            if (used || TriedSignIn || inOptions || manuallyRetried || !Has(DiscordBootFlags.Observed) ||
                Has(DiscordBootFlags.ContentfulPaint) ||
                (!Has(DiscordBootFlags.PaintObservable) &&
                    (!Has(DiscordBootFlags.Mount) || Has(DiscordBootFlags.Children)))) return false;
            TriedSignIn = true;
            return true;
        }

        internal bool Has(DiscordBootFlags flag) { return (Flags & flag) != 0; }

        internal string Failure()
        {
            if (!Has(DiscordBootFlags.Observed)) return "Discord's browser did not return startup observations.";
            if (Has(DiscordBootFlags.ScriptLoadFailed)) return "The Discord page reported a script download failure.";
            if (Has(DiscordBootFlags.ScriptError)) return "The Discord page reported a script error before controls appeared.";
            if (!Has(DiscordBootFlags.Mount) || !Has(DiscordBootFlags.Children)) return "Discord returned a document, but its app surface stayed empty.";
            if (Has(DiscordBootFlags.PaintObservable) && !Has(DiscordBootFlags.ContentfulPaint))
                return "Discord built a page, but the browser reported no contentful paint.";
            return "Discord returned a page without usable controls.";
        }
    }
}
