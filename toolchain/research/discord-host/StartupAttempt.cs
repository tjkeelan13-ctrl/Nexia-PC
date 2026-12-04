using System;

namespace Nexia.DiscordResearch
{
    internal enum BrowserStage { Layout, Runtime, Configure, Navigate, DiscordControls, DiscordRecovery, ClearData, Ready }
    internal enum BrowserOutcome { Started, Failed, TimedOut, Cancelled, Completed }

    // One attempt per WebView. Redirects and repeated layout events do not
    // restart the first-page deadline. Unrelated navigation completions are ignored.
    internal sealed class StartupAttempt
    {
        internal BrowserStage Stage { get; private set; }
        internal int LimitSeconds
        {
            get
            {
                switch (Stage)
                {
                    case BrowserStage.Layout: return 10;
                    case BrowserStage.Runtime: return 60;
                    case BrowserStage.Configure: return 15;
                    case BrowserStage.Navigate: return 45;
                    case BrowserStage.DiscordControls: return 30;
                    case BrowserStage.ClearData: return 30;
                    default: return 0;
                }
            }
        }

        private long enteredAt;
        private ulong? navigation;
        internal int? RuntimeError { get; set; }

        internal void Enter(BrowserStage stage, long elapsedMs)
        {
            Stage = stage;
            enteredAt = elapsedMs;
            navigation = null;
        }

        internal int Seconds(long elapsedMs) => (int)Math.Max(0, (elapsedMs - enteredAt) / 1000);
        internal bool Expired(long elapsedMs) => LimitSeconds > 0 && Seconds(elapsedMs) >= LimitSeconds;
        internal bool HasNavigation => navigation.HasValue;
        internal void ExpectNavigation(ulong id) { navigation = id; }
        internal bool MatchesNavigation(ulong id) => navigation == id;
    }
}
