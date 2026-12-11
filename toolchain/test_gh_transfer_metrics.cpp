#include "cm_transfer_metrics.h"
#include "gh_addon_abi.h"

#include <array>
#include <cassert>
#include <thread>

int main()
{
    constexpr size_t oldAddonEnd = offsetof(GhAddonApi, acquireCancels) + sizeof(uint32_t);
    constexpr size_t addonAlign = alignof(GhAddonApi);
    constexpr size_t oldAddonSize = (oldAddonEnd + addonAlign - 1) / addonAlign * addonAlign;
    static_assert(offsetof(GhAddonApi, parallelGameDownloads) >= oldAddonSize);
    constexpr size_t oldHostSize = offsetof(GhHostApi, steamFastDownloads) +
                                   sizeof(GhHostApi::steamFastDownloads);
    static_assert(offsetof(GhHostApi, downloadMetrics) >= oldHostSize);
    constexpr size_t previousHostSize = offsetof(GhHostApi, downloadMetrics) + sizeof(GhHostApi::downloadMetrics);
    static_assert(offsetof(GhHostApi, downloadIoMetrics) >= previousHostSize);
    constexpr size_t previousAddonEnd = offsetof(GhAddonApi, parallelGameDownloads) + sizeof(uint32_t);
    constexpr size_t previousAddonSize = (previousAddonEnd + addonAlign - 1) / addonAlign * addonAlign;
    static_assert(offsetof(GhAddonApi, reportsDownloadIo) >= previousAddonSize);

    GhHostApi beforePlan{};
    beforePlan.downloadPayloadPlan = [](uint64_t) {};
    beforePlan.size = offsetof(GhHostApi, steamMetadataFinished) + sizeof(GhHostApi::steamMetadataFinished);
    assert(!GH_HOST_HAS(&beforePlan, downloadPayloadPlan));
    beforePlan.size = sizeof(GhHostApi);
    assert(GH_HOST_HAS(&beforePlan, downloadPayloadPlan));

    static_assert(offsetof(GhHostApi, downloadSpaceShortfall) >=
                  offsetof(GhHostApi, downloadPayloadPlan) + sizeof(GhHostApi::downloadPayloadPlan));
    beforePlan.downloadSpaceShortfall = [](uint64_t) {};
    beforePlan.size = offsetof(GhHostApi, downloadPayloadPlan) + sizeof(GhHostApi::downloadPayloadPlan);
    assert(GH_HOST_HAS(&beforePlan, downloadPayloadPlan) && !GH_HOST_HAS(&beforePlan, downloadSpaceShortfall));
    beforePlan.size = sizeof(GhHostApi);
    assert(GH_HOST_HAS(&beforePlan, downloadSpaceShortfall));

    GhAddonApi addon{};
    addon.parallelGameDownloads = 1;
    addon.size = oldAddonSize;
    assert(!GH_ADDON_HAS(&addon, parallelGameDownloads));
    addon.size = sizeof(addon);
    assert(GH_ADDON_HAS(&addon, parallelGameDownloads));

    GhHostApi host{};
    host.downloadMetrics = [](uint64_t, uint64_t, uint64_t) {};
    host.downloadIoMetrics = [](uint64_t, uint64_t, uint64_t, uint64_t) {};
    host.size = oldHostSize;
    assert(!GH_HOST_HAS(&host, downloadMetrics));
    host.size = previousHostSize;
    assert(GH_HOST_HAS(&host, downloadMetrics) && !GH_HOST_HAS(&host, downloadIoMetrics));
    host.size = sizeof(host);
    assert(GH_HOST_HAS(&host, downloadMetrics) && GH_HOST_HAS(&host, downloadIoMetrics));

    ghdl::TransferMetrics counts(1000);
    auto initial = counts.Read(500);
    assert(initial.networkBytes == 0 && initial.installedBytes == 0 && initial.elapsedMs == 0 && initial.diskReadBytes == 0);
    std::array<std::thread, 4> chunks;
    for (auto& worker : chunks) {
        worker = std::thread([&] {
            for (int i = 0; i < 500; ++i) {
                counts.AddNetworkBytes(1000);
                counts.AddNetworkBytes(200);  // Body read on a retried request
                counts.AddInstalledBytes(3000);
                counts.AddDiskReadBytes(4096);
                counts.AddDiskReadBytes(37);  // Short payload read before EOF
            }
        });
    }
    for (auto& worker : chunks) worker.join();
    auto total = counts.Read(4000);
    assert(total.networkBytes == 2400000);
    assert(total.installedBytes == 6000000);
    assert(total.elapsedMs == 3000);
    assert(total.diskReadBytes == 8266000);
}
