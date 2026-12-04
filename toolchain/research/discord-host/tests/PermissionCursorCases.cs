using System;

namespace Nexia.DiscordResearch
{
    public static class PermissionCursorCases
    {
        private static void Check(bool condition)
        {
            if (!condition) throw new InvalidOperationException("Unexpected microphone cursor position.");
        }

        public static void Run()
        {
            var pointer = new PermissionCursor();
            Check(!pointer.PointsAtAllow);
            Check(!pointer.Move(0.05, -0.05, 500, 58, 0.035) && pointer.X == 0.25);
            Check(!pointer.Move(1, 0, 0, 58, 0.035));
            Check(pointer.Move(1, 0, 500, 58, 5) && !pointer.PointsAtAllow);
            for (int i = 0; i < 40; i++) pointer.Move(1, 1, 500, 58, 0.035);
            Check(pointer.PointsAtAllow && pointer.X == 1 && pointer.Y == 0);
            pointer.Snap(false);
            Check(pointer.X == 0.25 && !pointer.PointsAtAllow);
            pointer.Snap(true);
            for (int i = 0; i < 40; i++) pointer.Move(-1, -1, 500, 58, 0.035);
            Check(!pointer.PointsAtAllow && pointer.X == 0 && pointer.Y == 1);
            Console.WriteLine("Microphone prompt pointer movement and choice geometry passed.");
        }
    }
}
