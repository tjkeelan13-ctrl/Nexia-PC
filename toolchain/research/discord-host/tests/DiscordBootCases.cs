using System;

namespace Nexia.DiscordResearch
{
    public static class DiscordBootCases
    {
        private static void Check(bool condition) { if (!condition) throw new Exception("Discord boot state mismatch."); }

        public static void Run()
        {
            var empty = DiscordBootFlags.Observed | DiscordBootFlags.PaintObservable;
            var state = new DiscordBootState();
            Check(!state.TrySignIn(false, false));
            state.Observe(empty);
            Check(!state.TrySignIn(true, false) && !state.TrySignIn(false, true));
            Check(state.TrySignIn(false, false));
            state.NewDocument();
            state.Observe(empty);
            Check(!state.TrySignIn(false, false));

            foreach (var retained in new[] { DiscordBootFlags.Controls | DiscordBootFlags.ContentfulPaint, DiscordBootFlags.Interacted })
            {
                state = new DiscordBootState();
                state.Observe(empty | retained);
                state.NewDocument();
                state.Observe(empty);
                Check(!state.TrySignIn(false, false));
            }
            state = new DiscordBootState();
            state.Observe(empty | DiscordBootFlags.Controls);
            Check(!state.IsReady);
            state.Observe(empty | DiscordBootFlags.Controls | DiscordBootFlags.ContentfulPaint);
            Check(state.IsReady);
            state = new DiscordBootState();
            state.Observe(DiscordBootFlags.Controls);
            Check(state.IsReady);
            state = new DiscordBootState();
            state.Observe(empty | DiscordBootFlags.ContentfulPaint);
            Check(!state.TrySignIn(false, false));
            state.Observe(DiscordBootFlags.Observed | DiscordBootFlags.Children | DiscordBootFlags.Mount);
            Check(!state.TrySignIn(false, false));
            state.Observe(DiscordBootFlags.Observed | DiscordBootFlags.Mount);
            Check(state.TrySignIn(false, false));
            DiscordBootFlags flags;
            Check(!DiscordBootState.TryRead("null", out flags));
            Check(!DiscordBootState.TryRead("-1", out flags));
            Check(!DiscordBootState.TryRead("512", out flags));
            Check(DiscordBootState.TryRead("511", out flags) && (int)flags == 511);
        }
    }
}
