// Local launch history is independent of the crash-sharing consent and outbox.
#pragma once
#include <cstring>
#include "gh_session_outcome.h"
#include <vector>

namespace ghhistory {
constexpr size_t MaxRuns = 24;
struct Row { uint32_t app; ghsession::Result result; uint64_t localKey = 0; };
// Match a local game's current library label without storing its path or name.
inline uint64_t LocalKey(std::wstring_view guest) {
    if (guest.empty()) return 0;
    uint64_t key = 14695981039346656037ull;
    for (auto c : guest) {
        if (c >= L'A' && c <= L'Z') c += L'a'-L'A';
        if (c == L'/') c = L'\\';
        key = (key ^ uint16_t(c)) * 1099511628211ull;
    }
    return key;
}
inline constexpr size_t RowBytes = 12 + ghsession::CheckpointBytes;
inline std::string Encode(const std::vector<Row>& rows)
{
    std::string out = "NXH1";
    for (const auto& row : rows) {
        for (int shift = 0; shift < 32; shift += 8) out += char(row.app >> shift);
        for (int shift = 0; shift < 64; shift += 8) out += char(row.localKey >> shift);
        auto result = row.result;
        result.shareArmed = false;
        out += ghsession::Checkpoint(result);
    }
    const auto crc = ghzip::Crc32(reinterpret_cast<const uint8_t*>(out.data()),out.size());
    for (int shift = 0; shift < 32; shift += 8) out += char(crc >> shift);
    return out;
}
inline std::vector<Row> Decode(std::span<const uint8_t> data)
{
    if (data.size() < 8 || data.size() > 8 + MaxRuns * RowBytes ||
        (data.size() - 8) % RowBytes || std::memcmp(data.data(),"NXH1",4) ||
        ghzip::Crc32(data.data(),data.size()-4) != ghzip::Rd32(data.data()+data.size()-4)) return {};
    std::vector<Row> rows;
    for (size_t p = 4; p < data.size()-4; p += RowBytes) {
        Row row{ghzip::Rd32(data.data()+p),{}};
        row.localKey = ghzip::Rd32(data.data()+p+4) | (uint64_t(ghzip::Rd32(data.data()+p+8))<<32);
        if (row.app && row.localKey) return {};
        if (!ghsession::Restore(data.subspan(p+12,ghsession::CheckpointBytes),row.result)) return {};
        rows.push_back(row);
    }
    return rows;
}
inline void Begin(std::vector<Row>& rows, Row next)
{
    if (rows.size() >= MaxRuns) rows.erase(rows.begin());
    rows.push_back(std::move(next));
}
}
