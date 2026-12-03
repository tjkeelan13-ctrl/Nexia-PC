// Capture only the research application's own foreground client area on a
// disposable test desktop. The caller invokes this only on packaged fixtures.
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;

public static class FixtureCapture
{
    [StructLayout(LayoutKind.Sequential)]
    private struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)]
    private struct PointNative { public int X, Y; }

    [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] private static extern IntPtr GetAncestor(IntPtr window, uint flags);
    [DllImport("user32.dll")] private static extern bool GetClientRect(IntPtr window, out Rect bounds);
    [DllImport("user32.dll")] private static extern bool ClientToScreen(IntPtr window, ref PointNative point);
    [DllImport("user32.dll")] private static extern bool PrintWindow(IntPtr window, IntPtr device, uint flags);
    [DllImport("user32.dll")] private static extern bool IsIconic(IntPtr window);
    [DllImport("user32.dll")] private static extern IntPtr WindowFromPoint(PointNative point);

    public static void Save(IntPtr window, string directory, string fixture)
    {
        if (fixture != "Headset" && fixture != "Video") throw new ArgumentException("Unrecognized local fixture.");
        if (window == IntPtr.Zero || IsIconic(window))
            throw new InvalidOperationException("The research window is missing or minimized.");
        window = GetAncestor(window, 2);
        Rect bounds;
        var origin = new PointNative();
        if (!GetClientRect(window, out bounds) || !ClientToScreen(window, ref origin))
            throw new InvalidOperationException("Cannot locate the research window.");
        if (bounds.Right < 100 || bounds.Bottom < 100)
            throw new InvalidOperationException("The research window has no visible client area.");
        Directory.CreateDirectory(directory);
        using (var bitmap = new Bitmap(bounds.Right, bounds.Bottom, PixelFormat.Format32bppRgb))
        {
            bool printed;
            using (var graphics = Graphics.FromImage(bitmap))
            {
                IntPtr device = graphics.GetHdc();
                try { printed = PrintWindow(window, device, 3); } // PW_CLIENTONLY | PW_RENDERFULLCONTENT
                finally { graphics.ReleaseHdc(device); }
            }
            if (printed) bitmap.Save(Path.Combine(directory, fixture + "-window.png"), ImageFormat.Png);
            if (GetAncestor(GetForegroundWindow(), 2) != window) return;
            // Some GPU-backed WebView surfaces are not drawn by PrintWindow.
            // Capture client pixels only when the test window owns the area.
            for (int y = 1; y < bounds.Bottom; y += 16)
                for (int x = 1; x < bounds.Right; x += 16)
                {
                    var point = new PointNative { X = origin.X + x, Y = origin.Y + y };
                    if (GetAncestor(WindowFromPoint(point), 2) != window) return;
                }
            using (var graphics = Graphics.FromImage(bitmap))
                graphics.CopyFromScreen(origin.X, origin.Y, 0, 0, bitmap.Size);
            if (GetAncestor(GetForegroundWindow(), 2) == window)
                bitmap.Save(Path.Combine(directory, fixture + "-foreground.png"), ImageFormat.Png);
        }
    }
}
