// A small, separate queue keeps gameplay snapshots from displacing crash records.
// Decode only numbers, fixed categories and validated one-report UUIDs. Never
// send a JSON body read from disk.
#pragma once
#include "gh_gameplay.h"
#include "gh_crash_collection.h"
#include <deque>

namespace ghgame {
struct Pending {
    std::string id;
    uint64_t consent{}, at{};
    Report report{};
    bool Eligible(uint64_t active, uint64_t now) const {
        return consent && consent == active && at >= consent / ghcollect::kFileTimeTicksPerSecond &&
               now >= at && now-at < 259200 && ghcollect::ValidReportId(id);
    }
};

class Outbox {
    std::deque<Pending> rows;
    static constexpr size_t width = 36 + 15*8 + 4;
public:
    static constexpr size_t capacity = 12, maxBytes = width*capacity;
    bool Empty() const { return rows.empty(); }
    const Pending& Oldest() const { return rows.front(); }
    void Remove(const std::string& id) { if (!Empty() && Oldest().id==id) rows.pop_front(); }
    void Add(Pending p) {
        if (rows.size() == capacity) rows.pop_front();
        rows.push_back(std::move(p));
    }
    std::string Encode() const {
        std::string data;
        for (const auto& p : rows) {
            const auto start = data.size();
            data += p.id;
            const auto& r = p.report;
            const uint64_t fields[] = {p.consent,p.at,r.version,unsigned(r.title),unsigned(r.reason),
                r.elapsedSec,r.spanMs,r.frames,r.maxGapMs,r.gapMs,unsigned(r.evidence.map),
                unsigned(r.evidence.graph),unsigned(r.presentation),unsigned(r.pad),
                // Preserve the previous record length. Legacy stage words have zero high bits.
                unsigned(r.stage) | (uint64_t(r.details)<<8)};
            static_assert(sizeof(fields) == width-40);
            for (auto x : fields)
                for (unsigned i=0; i<64; i+=8) data += char(x>>i);
            const auto crc = ghzip::Crc32(reinterpret_cast<const uint8_t*>(data.data()+start),width-4);
            for (unsigned i=0; i<32; i+=8) data += char(crc>>i);
        }
        return data;
    }
    void Restore(std::span<const uint8_t> bytes, uint64_t consent, uint64_t now) {
        rows.clear();
        if (bytes.size() > maxBytes || bytes.size()%width || !consent) return;
        for (;!bytes.empty(); bytes = bytes.subspan(width)) {
            if (ghzip::Rd32(bytes.data()+width-4) != ghzip::Crc32(bytes.data(),width-4)) continue;
            uint64_t x[15]{};
            for (size_t i=0; i<sizeof(x); ++i) x[i/8] |= uint64_t(bytes[36+i]) << ((i%8)*8);
            if (!x[2] || x[3]>=ghsession::TitleNames.size() || x[4]>=std::size(kinds) ||
                x[5]>259200 || x[6]>limitMs || x[7]>2147483647 || x[8]>limitMs || x[9]>limitMs ||
                x[10]>=ghsequence::mapNames.size() || x[11]>=std::size(graphs) ||
                x[12]>=std::size(presentations) || x[13]>=std::size(pads) || (x[14]&255)>=std::size(stages) ||
                (x[14]>>8)>65535 || (x[3]==unsigned(ghsession::Title::Other) && (x[14]>>8)) ||
                (x[3]!=unsigned(ghsession::Title::HalfLife) && x[10]) || (x[10]<2 && x[11])) continue;
            Pending p;
            p.id.assign(reinterpret_cast<const char*>(bytes.data()),36);
            p.consent=x[0]; p.at=x[1];
            if (!p.Eligible(consent,now)) continue;
            p.report={x[2],ghsession::Title(x[3]),Kind(x[4]),x[5],x[6],x[7],x[8],x[9],
                {ghsequence::Map(x[10]),ghsequence::Graph(x[11])},ghsequence::Present(x[12]),Pad(x[13]),Stage(x[14]&255),unsigned(x[14]>>8)};
            Add(std::move(p));
        }
    }
};
}
