using System;

namespace Nexia.DiscordResearch
{
    internal enum SurfaceKind { Discord, Headset, Video, ClearSignIn }

    internal static class ResearchPolicy
    {
        internal const string LocalHost = "probe.example";
        internal static string Start(SurfaceKind kind)
        {
            if (kind == SurfaceKind.Discord) return "https://discord.com/app";
            return "https://" + LocalHost + (kind == SurfaceKind.Headset ? "/index.html" : "/video.html");
        }

        private static bool SecureUri(string text, out Uri uri)
        {
            return Uri.TryCreate(text, UriKind.Absolute, out uri) && uri.Scheme == Uri.UriSchemeHttps &&
                uri.IsDefaultPort && uri.UserInfo.Length == 0 && uri.HostNameType == UriHostNameType.Dns;
        }

        internal static bool NavigationAllowed(SurfaceKind kind, string target)
        {
            if (kind == SurfaceKind.ClearSignIn || !SecureUri(target, out var uri)) return false;
            if (kind != SurfaceKind.Discord)
                return uri.Host == LocalHost && uri.Query.Length == 0 && uri.AbsolutePath ==
                    (kind == SurfaceKind.Headset ? "/index.html" : "/video.html");
            return uri.Host == "discord.com" || uri.Host == "www.discord.com" ||
                uri.Host == "discord.gg" || uri.Host == "www.discord.gg";
        }

        internal static bool MediaOriginAllowed(SurfaceKind kind, string topLevel, string origin)
        {
            if (kind != SurfaceKind.Headset && kind != SurfaceKind.Discord) return false;
            if (!NavigationAllowed(kind, topLevel) || !SecureUri(topLevel, out var top) ||
                !SecureUri(origin, out var frame) || frame.Host != top.Host) return false;
            return kind != SurfaceKind.Discord || top.Host == "discord.com";
        }
    }
}
