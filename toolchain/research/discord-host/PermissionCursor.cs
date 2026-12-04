using System;

namespace Nexia.DiscordResearch
{
    // The adjacent native choices each occupy one half of the row. The pointer
    // stays inside it, so A always activates the choice underneath the ring.
    internal sealed class PermissionCursor
    {
        internal double X { get; private set; } = 0.25;
        internal double Y { get; private set; } = 0.78;
        internal bool PointsAtAllow => X >= 0.5;

        internal void Snap(bool allow)
        {
            X = allow ? 0.75 : 0.25;
            Y = 0.78;
        }

        internal bool Move(double x, double y, double width, double height, double seconds)
        {
            double magnitude = Math.Sqrt(x * x + y * y);
            const double deadZone = 0.17;
            if (magnitude <= deadZone || width <= 0 || height <= 0 || seconds <= 0) return false;
            double speed = 560 * ((Math.Min(1, magnitude) - deadZone) / (1 - deadZone));
            double step = speed * Math.Min(seconds, 0.07) / magnitude;
            X = Math.Max(0, Math.Min(1, X + x * step / width));
            Y = Math.Max(0, Math.Min(1, Y - y * step / height));
            return true;
        }
    }
}
