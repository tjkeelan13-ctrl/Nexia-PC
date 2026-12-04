using System;

namespace Nexia.DiscordResearch
{
    public static class HeadsetLevelCases
    {
        public static void Run()
        {
            Check(0, new byte[0]);
            Check(0, new byte[3]);
            Check(0, Bytes(0, 0, 0));
            Check(0, Bytes(float.NaN, float.PositiveInfinity, float.NegativeInfinity));
            Check(50, Bytes(0.03162278f, -0.03162278f));
            Check(89.966, Bytes(0.5f, -0.5f));
            Check(100, Bytes(-1, 1, -1, 1));
            Check(100, Bytes(-2, 2));
        }

        private static byte[] Bytes(params float[] samples)
        {
            var data = new byte[samples.Length * 4];
            Buffer.BlockCopy(samples, 0, data, 0, data.Length);
            return data;
        }

        private static void Check(double expected, byte[] data)
        {
            double got = HeadsetLevel.FromFloatPcm(data);
            if (double.IsNaN(got) || Math.Abs(got - expected) > 0.01)
                throw new InvalidOperationException("Unexpected native microphone meter level.");
        }
    }
}
