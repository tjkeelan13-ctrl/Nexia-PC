// Local diagnostics summaries contain typed counters only. There is no API
// for inserting log text, file paths, identifiers, or arbitrary ZIP entries.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include "gh_zip.h"

namespace ghdiag {

inline bool OptedIn(std::string_view value) noexcept
{
    constexpr std::string_view whitespace = " \t\r\n";
    const size_t first = value.find_first_not_of(whitespace);
    return first != std::string_view::npos && value[first] == '1' &&
           value.find_first_not_of(whitespace, first + 1) == std::string_view::npos;
}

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
    Count
};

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
});
static_assert(kCauses.size() == static_cast<size_t>(Cause::Count));
static_assert(std::atomic<uint64_t>::is_always_lock_free);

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
        json += ",\"counts\":[";
        for (size_t i = 0; i < kCauses.size(); ++i) {
            if (i) json += ',';
            json += "{\"category\":\"";
            json += kCauses[i].category;
            json += "\",\"cause\":\"";
            json += kCauses[i].name;
            json += "\",\"count\":";
            json += std::to_string(counts_[i].load(std::memory_order_relaxed));
            json += '}';
        }
        json += "]}\n";
        return Zip(json);
    }

private:
    std::array<std::atomic<uint64_t>, kCauses.size()> counts_{};

    static void Put(std::string& zip, uint32_t value, unsigned bytes)
    {
        for (unsigned i = 0; i < bytes; ++i)
            zip += static_cast<char>((value >> (8 * i)) & 0xFF);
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
        Put(zip, 0x04034B50, 4); // Local file header
        Put(zip, 20, 2);         // ZIP version needed
        Put(zip, 0, 2);          // Flags
        Put(zip, 0, 2);          // Stored
        Put(zip, 0, 2);          // DOS time
        Put(zip, dosDate, 2);
        Put(zip, crc, 4);
        Put(zip, size, 4);       // Stored size
        Put(zip, size, 4);       // Original size
        Put(zip, static_cast<uint32_t>(name.size()), 2);
        Put(zip, 0, 2);          // Extra field length
        zip += name;
        zip += data;

        const uint32_t directory = static_cast<uint32_t>(zip.size());
        Put(zip, 0x02014B50, 4); // Central directory entry
        Put(zip, 20, 2);         // ZIP version made by
        Put(zip, 20, 2);         // ZIP version needed
        Put(zip, 0, 2);          // Flags
        Put(zip, 0, 2);          // Stored
        Put(zip, 0, 2);          // DOS time
        Put(zip, dosDate, 2);
        Put(zip, crc, 4);
        Put(zip, size, 4);
        Put(zip, size, 4);
        Put(zip, static_cast<uint32_t>(name.size()), 2);
        Put(zip, 0, 2);          // Extra field length
        Put(zip, 0, 2);          // Comment length
        Put(zip, 0, 2);          // Disk number
        Put(zip, 0, 2);          // Internal attributes
        Put(zip, 0, 4);          // External attributes
        Put(zip, 0, 4);          // Local header starts at byte 0
        zip += name;

        const uint32_t directorySize = static_cast<uint32_t>(zip.size()) - directory;
        Put(zip, 0x06054B50, 4); // End of central directory
        Put(zip, 0, 2);          // Disk number
        Put(zip, 0, 2);          // Central directory disk number
        Put(zip, 1, 2);          // Entries on this disk
        Put(zip, 1, 2);          // Total entries
        Put(zip, directorySize, 4);
        Put(zip, directory, 4);
        Put(zip, 0, 2);          // Comment length
        return zip;
    }
};

} // namespace ghdiag
