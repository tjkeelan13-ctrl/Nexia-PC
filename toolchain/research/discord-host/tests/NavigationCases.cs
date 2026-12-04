using System;

namespace Nexia.DiscordResearch
{
    public static class NavigationCases
    {
        private static void Check(bool condition)
        {
            if (!condition) throw new InvalidOperationException("Unexpected browser navigation or permission decision.");
        }

        public static int Main()
        {
            var discord = SurfaceKind.Discord;
            var headset = SurfaceKind.Headset;
            var video = SurfaceKind.Video;
            foreach (var kind in new[] {discord, headset, video}) Check(ResearchPolicy.NavigationAllowed(kind, ResearchPolicy.Start(kind)));
            foreach (var url in new[] {"https://DISCORD.com:443/channels/@me", "https://discord.gg/example", "https://www.discord.com/login"})
                Check(ResearchPolicy.NavigationAllowed(discord, url));
            foreach (var url in new[] {null, "", "http://discord.com/app", "https://discord.com.example/app",
                "https://discord.com@other.example/", "https://someone@discord.com/app", "https://discord.com:8443/app",
                "file:///Assets/DiscordProbe/index.html", "discord://app", "data:text/plain,hi", "//discord.com",
                "https://cdn.discordapp.com/attachments/example", "https://probe.example/index.html"})
                Check(!ResearchPolicy.NavigationAllowed(discord, url));
            foreach (var url in new[] {"https://probe.example/", "https://probe.example/index.html?source=other",
                "https://probe.example/video.html", "https://probe.example/test_probe.py", "https://discord.com/app"})
                Check(!ResearchPolicy.NavigationAllowed(headset, url));
            Check(!ResearchPolicy.NavigationAllowed(video, ResearchPolicy.Start(headset)));
            Check(!ResearchPolicy.NavigationAllowed(SurfaceKind.ClearSignIn, ResearchPolicy.Start(discord)));
            Check(!ResearchPolicy.MediaOriginAllowed(video, ResearchPolicy.Start(video), "https://probe.example/"));
            Check(!ResearchPolicy.MediaOriginAllowed(SurfaceKind.ClearSignIn, ResearchPolicy.Start(headset), "https://probe.example/"));
            Check(ResearchPolicy.MediaOriginAllowed(headset, ResearchPolicy.Start(headset), "https://probe.example/"));
            Check(ResearchPolicy.MediaOriginAllowed(discord, "https://discord.com/channels/@me", "https://discord.com/"));
            foreach (var origin in new[] {"http://discord.com/", "https://cdn.discordapp.com/", "https://discord.gg/",
                "https://probe.example/", "https://other.example", "https://discord.com:444", null})
                Check(!ResearchPolicy.MediaOriginAllowed(discord, ResearchPolicy.Start(discord), origin));
            Check(!ResearchPolicy.MediaOriginAllowed(discord, "https://discord.gg/invite", "https://discord.gg/"));
            Check(!ResearchPolicy.MediaOriginAllowed(headset, ResearchPolicy.Start(discord), "https://discord.com/"));
            Console.WriteLine("Browser navigation and microphone origin cases passed.");
            return 0;
        }
    }
}
