#include "gh_diagnostics.h"
#include "gh_nexia_config.h"

#include <fstream>
#include <limits>
#include <thread>

static std::span<const uint8_t> Bytes(const std::string& data)
{
    return {reinterpret_cast<const uint8_t*>(data.data()), data.size()};
}

int main(int argc, char** argv)
{
    if (argc != 4) return 1;
    if (!ghnexia::OptedIn("1") || !ghnexia::OptedIn(" 1\r\n") ||
        ghnexia::OptedIn("") || ghnexia::OptedIn("0") || ghnexia::OptedIn("true") ||
        ghnexia::OptedIn("bad 1") || ghnexia::OptedIn("01") ||
        ghnexia::OptedIn(std::string_view("1\0", 2))) return 1;
    ghdiag::Counters counters;
    const auto write = [](const char* path, const std::string& zip) {
        std::ofstream stream(path, std::ios::binary);
        return static_cast<bool>(stream.write(zip.data(), static_cast<std::streamsize>(zip.size())));
    };
    if (!write(argv[1], counters.ExportZip(0))) return 1;

    if (ghdiag::InstallFailure(L"error-incomplete-files") != ghdiag::Cause::InstallFilesIncomplete ||
        ghdiag::InstallFailure(L"error-manifest-data") != ghdiag::Cause::InstallMetadataFailed ||
        ghdiag::InstallFailure(L"unknown provider text") != ghdiag::Cause::InstallProviderFailed) return 1;
    for (size_t i = 0; i < ghdiag::kCauses.size(); ++i)
        counters.Record(static_cast<ghdiag::Cause>(i));
    counters.Record(ghdiag::Cause::Count);
    counters.Record(static_cast<ghdiag::Cause>(-1));
    std::array<std::thread, 4> producers;
    for (auto& producer : producers) {
        producer = std::thread([&] {
            for (int i = 0; i < 500; ++i)
                counters.Record(ghdiag::Cause::DeviceRemoved);
        });
    }
    for (auto& producer : producers) producer.join();
    constexpr uint64_t version = 0x0001000200030004ULL;
    if (!write(argv[2], counters.ExportZip(version))) return 1;

    ghdiag::History history(version);
    ghdiag::Snapshot sample{};
    // Same-package checkpoints from the previous format had 14 cause counters.
    std::string legacy;
    ghdiag::PutLe(legacy, 0x4844584e, 4);
    legacy.append({1,14,1,0});
    ghdiag::PutLe(legacy, static_cast<uint32_t>(version), 4);
    ghdiag::PutLe(legacy, static_cast<uint32_t>(version >> 32), 4);
    for (unsigned i=0; i<14; ++i) ghdiag::PutLe(legacy, i, 4);
    ghdiag::PutLe(legacy, ghzip::Crc32(Bytes(legacy).data(), legacy.size()), 4);
    ghdiag::History migrated(version);
    if (!migrated.Restore(Bytes(legacy)) || migrated.Previous()[0][13] != 13 ||
        migrated.Previous()[0][14] != 0) return 1;
    if (!ghdiag::History().Checkpoint(sample).empty()) return 1;
    for (size_t ordinal = 1; ordinal <= 10; ++ordinal) {
        sample[0] = ordinal;
        const auto checkpoint = history.Checkpoint(sample);
        ghdiag::History restarted(version);
        if (!restarted.Restore(Bytes(checkpoint))) return 1;
        history = restarted;
    }
    if (history.Previous().size() != ghdiag::History::kCapacity ||
        history.Previous().front()[0] != 3 || history.Previous().back()[0] != 10) return 1;

    sample[0] = 11;
    const auto first = history.Checkpoint(sample);
    sample[0] = 12;
    sample[1] = std::numeric_limits<uint64_t>::max();
    const auto updated = history.Checkpoint(sample);
    ghdiag::History restarted(version);
    if (first == updated || updated.size() != ghdiag::History::kMaxBytes ||
        !restarted.Restore(Bytes(updated)) ||
        restarted.Previous().size() != ghdiag::History::kCapacity ||
        restarted.Previous().front()[0] != 4 ||
        restarted.Previous()[6][0] != 10 ||
        restarted.Previous().back()[0] != 12 ||
        restarted.Previous().back()[1] != ghdiag::History::kMaxCount) return 1;
    if (ghdiag::History(version + 1).Restore(Bytes(updated)) ||
        restarted.Restore(Bytes(updated.substr(0, updated.size() - 1))) ||
        restarted.Restore(Bytes(updated + "not a checkpoint field"))) return 1;
    for (size_t offset : {0u, 4u, 5u, 6u, 8u, 20u}) {
        auto bad = updated;
        bad[offset] ^= 1;
        if (restarted.Restore(Bytes(bad))) return 1;
    }
    auto excessive = updated;
    excessive[19] = 1; // First count > protocol cap, even with a valid CRC.
    const auto checksum = ghzip::Crc32(Bytes(excessive).data(), excessive.size() - 4);
    for (unsigned i = 0; i < 4; ++i)
        excessive[excessive.size() - 4 + i] = static_cast<char>((checksum >> (i * 8)) & 0xff);
    if (restarted.Restore(Bytes(excessive)) ||
        restarted.Previous().back()[0] != 12) return 1;

    const auto current = counters.Read();
    const auto historyZip = ghdiag::Counters::ExportZip(version, current, restarted);
    if (historyZip != ghdiag::Counters::ExportZip(version, current, restarted) ||
        ghdiag::Counters::ExportZip(version + 1, current, restarted) !=
            counters.ExportZip(version + 1)) return 1;
    return write(argv[3], historyZip) ? 0 : 1;
}
