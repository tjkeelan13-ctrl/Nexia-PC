// Local diagnostics summaries contain typed counters only. There is no API
// for inserting log text, file paths, identifiers, or arbitrary ZIP entries.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include "gh_zip.h"

namespace ghdiag {

enum class Cause {
    GuestCrash,
    StubCalled,
    PointerSetupFailed,
    InputHandlersFailed,
    SavedProfileUnavailable,
    SpillOpenFailed,
    StubAllocationFailed,
    GraphicsInitFailed,
    DeviceRemoved,
    InvalidNumericSetting,
    TitleConfigRejected,
    DatasetUnavailable,
    LaunchRefused,
    LaunchFailed,
    InstallMetadataFailed,
    InstallFilesIncomplete,
    InstallStorageFull,
    InstallMarkerFailed,
    InstallProviderFailed,
    Count
};

// Cause ordinals form the checkpoint's on-disk schema. Bump the format
// version if an existing ordinal changes meaning.
struct CauseInfo {
    std::string_view category, name;
};

inline constexpr auto kCauses = std::to_array<CauseInfo>({
    {"crash", "guest_crash"},
    {"missing_api", "stub_called_first_seen"},
    {"input", "pointer_setup_failed"},
    {"input", "input_handlers_failed"},
    {"input", "saved_profile_unavailable"},
    {"memory", "spill_open_failed"},
    {"memory", "stub_allocation_failed"},
    {"gpu", "graphics_init_failed"},
    {"gpu", "device_removed"},
    {"configuration", "invalid_numeric_setting"},
    {"configuration", "title_config_rejected"},
    {"compatibility", "dataset_unavailable"},
    {"compatibility", "launch_refused"},
    {"compatibility", "launch_failed"},
    {"download", "metadata_failed"},
    {"download", "files_incomplete"},
    {"download", "storage_full"},
    {"download", "marker_failed"},
    {"download", "provider_failed"},
});
static_assert(kCauses.size() == static_cast<size_t>(Cause::Count));
static_assert(std::atomic<uint64_t>::is_always_lock_free);

// Only fixed cause codes enter an export. Provider-supplied text stays in the UI.
inline Cause InstallFailure(std::wstring_view phase) noexcept
{
    if (phase == L"error-incomplete-files") return Cause::InstallFilesIncomplete;
    if (phase == L"error-install-marker") return Cause::InstallMarkerFailed;
    if (phase == L"storage full") return Cause::InstallStorageFull;
    if (phase == L"error-connect" || phase == L"error-logon" || phase == L"error-appinfo" ||
        phase == L"error-servers" || phase == L"error-depotkey" || phase == L"error-nodepots" ||
        phase == L"error-manifest" || phase == L"error-manifest-dl" || phase == L"error-manifest-data")
        return Cause::InstallMetadataFailed;
    return Cause::InstallProviderFailed;
}

using Snapshot = std::array<uint64_t, kCauses.size()>;

inline void PutLe(std::string& bytes, uint32_t value, unsigned width)
{
    for (unsigned i = 0; i < width; ++i)
        bytes += static_cast<char>((value >> (8 * i)) & 0xFF);
}

// A history is loaded once at startup. Each checkpoint serializes the same
// previous-process prefix with the latest current-process snapshot, so a
// retry or second export cannot append the current process twice.
class History {
    static constexpr size_t kHeaderBytes = 16;
    static constexpr size_t kChecksumBytes = 4;
    static constexpr size_t kRunBytes = kCauses.size() * 4;

public:
    static constexpr size_t kCapacity = 8;
    static constexpr uint32_t kMaxCount = 1000000;
    static constexpr size_t kMaxBytes = kHeaderBytes + kCapacity * kRunBytes + kChecksumBytes;

    explicit History(uint64_t packageVersion = 0) : packageVersion_(packageVersion) {}

    uint64_t PackageVersion() const { return packageVersion_; }
    std::span<const Snapshot> Previous() const { return {runs_.data(), count_}; }

    bool Restore(std::span<const uint8_t> data)
    {
        if (!packageVersion_ || data.size() < kHeaderBytes + kChecksumBytes || data.size() > kMaxBytes) return false;
        const uint8_t* p = data.data();
        const size_t causeCount = p[5];
        constexpr size_t previousCauseCount = static_cast<size_t>(Cause::LaunchFailed) + 1;
        if (ghzip::Rd32(p) != kSignature || p[4] != kFormatVersion ||
            (causeCount != kCauses.size() && causeCount != previousCauseCount)) return false;
        const size_t count = ghzip::Rd16(p + 6);
        if (count == 0 || count > kCapacity || data.size() != kHeaderBytes + count * causeCount * 4 + kChecksumBytes)
            return false;
        const uint64_t version = ghzip::Rd32(p + 8) | (uint64_t{ghzip::Rd32(p + 12)} << 32);
        if (version != packageVersion_) return false;
        const size_t payloadBytes = data.size() - kChecksumBytes;
        if (ghzip::Crc32(p, payloadBytes) != ghzip::Rd32(p + payloadBytes)) return false;

        std::array<Snapshot, kCapacity> restored{};
        p += kHeaderBytes;
        for (size_t i = 0; i < count; ++i) {
            for (uint64_t& value : std::span(restored[i]).first(causeCount)) {
                value = ghzip::Rd32(p);
                p += 4;
                if (value > kMaxCount) return false;
            }
        }
        runs_ = restored;
        count_ = count;
        return true;
    }

    std::string Checkpoint(const Snapshot& current) const
    {
        if (!packageVersion_) return {};
        const size_t first = count_ == kCapacity ? 1 : 0;
        std::string bytes;
        PutLe(bytes, kSignature, 4);
        PutLe(bytes, kFormatVersion, 1);
        PutLe(bytes, static_cast<uint32_t>(kCauses.size()), 1);
        PutLe(bytes, static_cast<uint32_t>(count_ - first + 1), 2);
        PutLe(bytes, static_cast<uint32_t>(packageVersion_), 4);
        PutLe(bytes, static_cast<uint32_t>(packageVersion_ >> 32), 4);
        const auto write = [&](const Snapshot& run) {
            for (uint64_t value : run)
                PutLe(bytes, value > kMaxCount ? kMaxCount : static_cast<uint32_t>(value), 4);
        };
        for (size_t i = first; i < count_; ++i) write(runs_[i]);
        write(current);
        PutLe(bytes, ghzip::Crc32(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()), 4);
        return bytes;
    }

private:
    static constexpr uint32_t kSignature = 0x4844584e; // NXDH
    static constexpr uint8_t kFormatVersion = 1;
    static_assert(kCauses.size() <= 255);
    uint64_t packageVersion_;
    std::array<Snapshot, kCapacity> runs_{};
    size_t count_ = 0;
};

class Counters {
public:
    void Record(Cause cause) noexcept
    {
        const auto index = static_cast<size_t>(cause);
        if (index < counts_.size())
            counts_[index].fetch_add(1, std::memory_order_relaxed);
    }

    std::string ExportZip(uint64_t packageVersion) const
    {
        return ExportZip(packageVersion, Read());
    }

    Snapshot Read() const noexcept
    {
        Snapshot data{};
        for (size_t i = 0; i < data.size(); ++i)
            data[i] = counts_[i].load(std::memory_order_relaxed);
        return data;
    }

    static std::string ExportZip(uint64_t packageVersion, const Snapshot& current, const History& history = History())
    {
        std::string json = "{\"schema\":\"nexia.diagnostics/1\",\"scope\":\"process\",\"package_version\":";
        if (packageVersion) {
            json += '"';
            for (int shift : {48, 32, 16, 0}) {
                json += std::to_string((packageVersion >> shift) & 0xFFFF);
                if (shift) json += '.';
            }
            json += '"';
        } else {
            json += "null";
        }
        json += ",\"counts\":";
        AppendCounts(json, current);
        if (history.PackageVersion() == packageVersion && !history.Previous().empty()) {
            json += ",\"previous_processes\":[";
            const auto prior = history.Previous();
            for (size_t i = 0; i < prior.size(); ++i) {
                if (i) json += ',';
                json += "{\"counts\":";
                AppendCounts(json, prior[i]);
                json += '}';
            }
            json += ']';
        }
        json += "}\n";
        return Zip(json);
    }

private:
    std::array<std::atomic<uint64_t>, kCauses.size()> counts_{};

    static void AppendCounts(std::string& json, const Snapshot& counts)
    {
        json += '[';
        for (size_t i = 0; i < kCauses.size(); ++i) {
            if (i) json += ',';
            json += "{\"category\":\"";
            json += kCauses[i].category;
            json += "\",\"cause\":\"";
            json += kCauses[i].name;
            json += "\",\"count\":";
            json += std::to_string(counts[i]);
            json += '}';
        }
        json += ']';
    }

    static std::string Zip(const std::string& data)
    {
        // One fixed stored entry. Fields are bounded by the fixed set of
        // counters and there is no participant-supplied filename.
        constexpr std::string_view name = "diagnostics.json";
        constexpr uint16_t dosDate = 33; // 1980-01-01
        const uint32_t size = static_cast<uint32_t>(data.size());
        const uint32_t crc = ghzip::Crc32(reinterpret_cast<const uint8_t*>(data.data()), size);
        std::string zip;
        PutLe(zip, 0x04034B50, 4); // Local file header
        PutLe(zip, 20, 2);         // ZIP version needed
        PutLe(zip, 0, 2);          // Flags
        PutLe(zip, 0, 2);          // Stored
        PutLe(zip, 0, 2);          // DOS time
        PutLe(zip, dosDate, 2);
        PutLe(zip, crc, 4);
        PutLe(zip, size, 4);       // Stored size
        PutLe(zip, size, 4);       // Original size
        PutLe(zip, static_cast<uint32_t>(name.size()), 2);
        PutLe(zip, 0, 2);          // Extra field length
        zip += name;
        zip += data;

        const uint32_t directory = static_cast<uint32_t>(zip.size());
        PutLe(zip, 0x02014B50, 4); // Central directory entry
        PutLe(zip, 20, 2);         // ZIP version made by
        PutLe(zip, 20, 2);         // ZIP version needed
        PutLe(zip, 0, 2);          // Flags
        PutLe(zip, 0, 2);          // Stored
        PutLe(zip, 0, 2);          // DOS time
        PutLe(zip, dosDate, 2);
        PutLe(zip, crc, 4);
        PutLe(zip, size, 4);
        PutLe(zip, size, 4);
        PutLe(zip, static_cast<uint32_t>(name.size()), 2);
        PutLe(zip, 0, 2);          // Extra field length
        PutLe(zip, 0, 2);          // Comment length
        PutLe(zip, 0, 2);          // Disk number
        PutLe(zip, 0, 2);          // Internal attributes
        PutLe(zip, 0, 4);          // External attributes
        PutLe(zip, 0, 4);          // Local header starts at byte 0
        zip += name;

        const uint32_t directorySize = static_cast<uint32_t>(zip.size()) - directory;
        PutLe(zip, 0x06054B50, 4); // End of central directory
        PutLe(zip, 0, 2);          // Disk number
        PutLe(zip, 0, 2);          // Central directory disk number
        PutLe(zip, 1, 2);          // Entries on this disk
        PutLe(zip, 1, 2);          // Total entries
        PutLe(zip, directorySize, 4);
        PutLe(zip, directory, 4);
        PutLe(zip, 0, 2);          // Comment length
        return zip;
    }
};

} // namespace ghdiag
