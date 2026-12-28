#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

// Shared by the provider and launcher. Check the authorized download plan
// independently from files left on disk by an earlier branch.
namespace ghtitlefiles {
struct Entry {
    uint32_t app;
    std::string_view branch;
    uint32_t depot;
    const char* path;
    bool amd64;
    // A generous lower bound catches stubs and interrupted writes. Steam
    // manifest verification remains authoritative for full file integrity.
    uint32_t minBytes = 1;
};
inline constexpr Entry Files[] = {
#include "../titles/steam-route-files.inc"
};

template<class Check>
inline bool Complete(uint32_t app, std::string_view branch, Check check)
{
    for (const auto& file : Files)
        if (app == file.app && branch == file.branch && !check(file)) return false;
    return true;
}

// Bound the probe to the beginning of the file. A stub, PE32 image or
// truncated COFF header cannot stand in for the selected x64 entry.
inline bool Amd64(const uint8_t* data, std::size_t size)
{
    if (size < 64 || data[0] != 'M' || data[1] != 'Z') return false;
    const uint32_t pe = data[60] | (uint32_t(data[61]) << 8) |
                        (uint32_t(data[62]) << 16) | (uint32_t(data[63]) << 24);
    return pe >= 64 && pe <= size - 26 &&
           data[pe] == 'P' && data[pe+1] == 'E' && !data[pe+2] && !data[pe+3] &&
           data[pe+4] == 0x64 && data[pe+5] == 0x86 &&
           data[pe+24] == 0x0b && data[pe+25] == 0x02;
}
}
