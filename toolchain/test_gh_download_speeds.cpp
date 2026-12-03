#include "gh_download_speeds.h"
#include <cassert>
#include <cmath>
#include <cstdio>

static void Check(double value, double expected) { assert(std::abs(value - expected) < 0.000001); }

int main()
{
    assert(ghdownload::DiskRate(0) == L"Idle");
    assert(ghdownload::DiskRate(.000184) == L"184 B/s");
    assert(ghdownload::DiskRate(.0142) == L"14.2 kB/s");
    assert(ghdownload::DiskRate(13.4) == L"13.4 MB/s");
    assert(ghdownload::Amount(418) == L"418 B");
    assert(ghdownload::Amount(3891230) == L"3.9 MB");
    ghdownload::SpeedMeter meter;
    ghdownload::Counters totals{100, 8000000, 5000000, 1000000};
    meter.Update(totals);
    assert(!meter.Rates().ready);
    // Sampling starts at the first observation, which may already contain a large backlog.
    totals.elapsedMs += 499;
    totals.networkBytes += 500000;
    meter.Update(totals);
    assert(!meter.Rates().ready);
    assert(meter.Latest().networkBytes == totals.networkBytes);
    totals.elapsedMs++;
    totals.diskReadBytes += 1000000;
    totals.diskWriteBytes += 1500000;
    meter.Update(totals);
    assert(meter.Rates().ready);
    Check(meter.Rates().downloadMbps, 8);
    Check(meter.Rates().readMBps, 2);
    Check(meter.Rates().writeMBps, 3);
    Check(meter.RatesAfterQuiet(500).readMBps, 1);
    Check(meter.RatesAfterQuiet(2000).readMBps, 0);
    Check(meter.Rates().readMBps, 2); // Drawing a quiet interval leaves the provider samples untouched.

    // Lots of small input ticks still leave just a two-second rolling history.
    for (int i = 0; i < 800; ++i) {
        totals.elapsedMs += 5;
        totals.networkBytes += 625000; // 1 Gbps
        meter.Update(totals);
    }
    Check(meter.Rates().downloadMbps, 1000);
    Check(meter.Rates().writeMBps, 0);
    for (int i = 0; i < 4; ++i) {
        totals.elapsedMs += 500;
        meter.Update(totals);
    }
    Check(meter.Rates().downloadMbps, 0);
    // A single large gap uses the wall clock interval, including waiting time.
    totals.elapsedMs += 20000;
    totals.diskReadBytes += 100000000;
    meter.Update(totals);
    Check(meter.Rates().readMBps, 5);

    --totals.networkBytes;
    meter.Update(totals);
    assert(!meter.Rates().ready);
    totals.elapsedMs = 3;
    meter.Update(totals);
    assert(!meter.Rates().ready);
    assert(!ghdownload::SpeedMeter{}.Rates().ready);
    std::puts("Rolling Steam transfer speed checks passed.");
}
