using System;

namespace Nexia.DiscordResearch
{
    internal static class HeadsetLevel
    {
        // Interleaved 32-bit float PCM as produced by Windows AudioGraph on x64.
        // A scalar in the same -60 dBFS .. 0 dBFS range as the web microphone meter.
        internal static double FromFloatPcm(byte[] bytes)
        {
            int samples = bytes.Length / 4;
            if (samples == 0) return 0;
            double sum = 0;
            for (int i = 0; i < samples; i++)
            {
                float v = BitConverter.ToSingle(bytes, i * 4);
                if (!float.IsNaN(v) && !float.IsInfinity(v)) sum += v * (double)v;
            }
            return Math.Max(0, Math.Min(100, 100 + (100.0 / 60) * 10 * Math.Log10(Math.Max(1e-6, sum / samples))));
        }
    }
}
