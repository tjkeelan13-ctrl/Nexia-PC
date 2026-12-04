// Isolate the research window on a disposable desktop. Only the local test
// fixtures may be saved. Remote-page measurements never leave memory.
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
    [DllImport("user32.dll")] private static extern bool IsIconic(IntPtr window);
    [DllImport("user32.dll")] private static extern IntPtr WindowFromPoint(PointNative point);

    [DllImport("user32.dll")] private static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] private static extern void mouse_event(uint flags, int x, int y, uint data, UIntPtr extra);

    private static bool OwnsForeground(IntPtr window, PointNative origin, Rect bounds)
    {
        if (GetAncestor(GetForegroundWindow(), 2) != window) return false;
        for (int y = 1; y < bounds.Bottom; y += 16)
            for (int x = 1; x < bounds.Right; x += 16)
            {
                var point = new PointNative { X = origin.X + x, Y = origin.Y + y };
                if (GetAncestor(WindowFromPoint(point), 2) != window) return false;
            }
        return true;
    }

    private static Rect GetBounds(IntPtr window, out PointNative origin)
    {
        if (window == IntPtr.Zero || IsIconic(window))
            throw new InvalidOperationException("The research window is missing or minimized.");
        Rect bounds;
        origin = new PointNative();
        if (!GetClientRect(window, out bounds) || !ClientToScreen(window, ref origin) ||
            bounds.Right < 100 || bounds.Bottom < 100)
            throw new InvalidOperationException("Cannot locate the research window.");
        return bounds;
    }

    public static Bitmap ReadForeground(IntPtr window)
    {
        window = GetAncestor(window, 2);
        PointNative origin;
        Rect bounds = GetBounds(window, out origin);
        if (!OwnsForeground(window, origin, bounds))
            throw new InvalidOperationException("Research window must own the visible area.");
        var bitmap = new Bitmap(bounds.Right, bounds.Bottom, PixelFormat.Format32bppRgb);
        try
        {
            using (var graphics = Graphics.FromImage(bitmap))
                graphics.CopyFromScreen(origin.X, origin.Y, 0, 0, bitmap.Size);
            if (GetAncestor(GetForegroundWindow(), 2) != window)
                throw new InvalidOperationException("Research application lost foreground.");
            return bitmap;
        }
        catch { bitmap.Dispose(); throw; }
    }

    // Click only fixture coordinates resolved by OCR. Called before opening any
    // external address, after checking that the local research window owns the point.
    public static void ClickFixture(IntPtr window, int x, int y)
    {
        window = GetAncestor(window, 2);
        PointNative origin;
        Rect bounds = GetBounds(window, out origin);
        if (x < 0 || x >= bounds.Right || y < 0 || y >= bounds.Bottom ||
            !OwnsForeground(window, origin, bounds))
            throw new InvalidOperationException("Fixture button is unavailable.");
        if (!SetCursorPos(origin.X + x, origin.Y + y))
            throw new InvalidOperationException("Cannot point at fixture button.");
        mouse_event(2, 0, 0, 0, UIntPtr.Zero);
        mouse_event(4, 0, 0, 0, UIntPtr.Zero);
    }

    public static IntPtr ForegroundHandle() { return GetForegroundWindow(); }

    public static void ScrollLocalFixture(IntPtr window)
    {
        window = GetAncestor(window, 2);
        PointNative origin;
        Rect bounds = GetBounds(window, out origin);
        if (!OwnsForeground(window, origin, bounds)) throw new InvalidOperationException("The fixture lost foreground.");
        if (!SetCursorPos(origin.X + bounds.Right / 2, origin.Y + bounds.Bottom / 2))
            throw new InvalidOperationException("Cannot point at fixture.");
        mouse_event(0x800, 0, 0, unchecked((uint)-480), UIntPtr.Zero);
    }

    public static bool LooksWhite(Bitmap bitmap)
    {
        int pale = 0, count = 0;
        // Ignore the native XAML header, toolbar and footer around WebView2.
        for (int y = bitmap.Height / 3; y < bitmap.Height * 3 / 4; y += 8)
            for (int x = bitmap.Width / 5; x < bitmap.Width * 4 / 5; x += 8)
            {
                Color c = bitmap.GetPixel(x, y);
                if (c.R >= 245 && c.G >= 245 && c.B >= 245) pale++;
                count++;
            }
        return count > 0 && pale >= count * 0.995;
    }

    public static void Save(IntPtr window, string directory, string fixture)
    {
        if (fixture != "Headset" && fixture != "Video") throw new ArgumentException("Unrecognized local fixture.");
        Directory.CreateDirectory(directory);
        using (var bitmap = ReadForeground(window))
            bitmap.Save(Path.Combine(directory, fixture + "-foreground.png"), ImageFormat.Png);
    }
}
