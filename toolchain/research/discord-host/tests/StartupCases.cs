using System;

namespace Nexia.DiscordResearch
{
    public static class StartupCases
    {
        private static void Check(bool condition, string description)
        {
            if (!condition) throw new Exception(description);
        }

        public static void Run()
        {
            var a = new StartupAttempt();
            foreach (var stage in new[] { BrowserStage.Layout, BrowserStage.Runtime, BrowserStage.Configure,
                                          BrowserStage.Navigate, BrowserStage.DiscordControls, BrowserStage.ClearData })
            {
                a.Enter(stage, 2100);
                var deadline = 2100L + a.LimitSeconds * 1000L;
                Check(a.LimitSeconds > 0 && !a.Expired(deadline - 1), "A live operation timed out early");
                Check(a.Expired(deadline), "A stalled operation has no bounded deadline");
            }
            a.Enter(BrowserStage.Navigate, 100);
            Check(!a.HasNavigation, "A new attempt already tracks a first page");
            a.ExpectNavigation(3);
            a.ExpectNavigation(4);
            Check(!a.MatchesNavigation(3) && a.MatchesNavigation(4), "Obsolete event accepted");
            Check(a.Expired(45100), "Redirect restarted the overall navigation deadline");
            var retry = new StartupAttempt();
            retry.Enter(BrowserStage.Runtime, 80000);
            a.RuntimeError = unchecked((int)0x80070002);
            Check(!retry.RuntimeError.HasValue && !retry.MatchesNavigation(4), "Retry inherited errors from a previous attempt");
            retry.Enter(BrowserStage.Ready, 100000);
            Check(!retry.Expired(900000), "Ready page has a running startup deadline");
            Console.WriteLine("Browser startup deadlines, redirects, stale events and independent retries passed.");
        }
    }
}
