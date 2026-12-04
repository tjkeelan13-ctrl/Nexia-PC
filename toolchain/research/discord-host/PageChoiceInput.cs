using System;

namespace Nexia.DiscordResearch
{
    // The Xbox shell can send focus to the WebView even when native buttons
    // are visible. Read controller edges for a native choice independently.
    internal sealed class PageChoiceInput
    {
        private bool primed, previousA;
        private int previousDirection;
        private long repeatAt;

        internal void Reset() { primed = false; }

        internal void Read(bool a, bool left, bool right, bool up, bool down,
            double x, double y, long milliseconds, out int move, out bool choose)
        {
            int direction;
            if (left || right || up || down)
                direction = (right || down ? 1 : 0) - (left || up ? 1 : 0);
            else
            {
                double axis = Math.Abs(x) >= Math.Abs(y) ? x : -y;
                // Releasing below the smaller threshold avoids repeated focus
                // steps when the stick hovers near its activation threshold.
                double threshold = previousDirection == Math.Sign(axis) ? 0.35 : 0.56;
                direction = Math.Abs(axis) >= threshold ? Math.Sign(axis) : 0;
            }
            move = 0;
            choose = primed && a && !previousA;
            if (!primed || direction != previousDirection)
            {
                move = primed ? direction : 0;
                repeatAt = milliseconds + 390;
            }
            else if (direction != 0 && milliseconds >= repeatAt)
            {
                move = direction;
                repeatAt = milliseconds + 155;
            }
            primed = true;
            previousA = a;
            previousDirection = direction;
        }
    }
}
