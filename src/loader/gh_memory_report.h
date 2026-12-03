// Temporary field-test inbox. Store only allowlisted synthetic experiment results.
#pragma once
#include "gh_memory_experiment.h"
#include "gh_crash_collection.h"
#include "gh_json.h"
#include <charconv>
#include <optional>
#include <limits>

namespace ghmemreport {
using ghmemexp::Result;
using ghmemexp::State;
constexpr size_t MaxBody = 1024;
constexpr size_t Slots = 8;
constexpr unsigned AutoAttempts = 2;
constexpr uint64_t SendWindow = 3ull * 86400 * 10000000; // FILETIME ticks

inline std::optional<Result> ParseResult(std::string_view text)
{
    ghjson::Value root;
    std::string error;
    if (text.empty() || text.size() > MaxBody || !ghjson::Parser::Parse(text.data(), text.size(), root, error)) return {};
    const auto* schema = root.get("schema");
    const auto* status = root.get("status");
    if (!schema || !schema->isStr() || schema->s != "nexia.memory-experiment/1" || !status || !status->isStr()) return {};
    Result r;
    for (const auto state : {State::Verified, State::Cancelled, State::Storage, State::Space, State::Memory,
                             State::Read, State::Write, State::Integrity, State::Invalid})
        if (status->s == ghmemexp::Name(state)) r.state = state;
    if (r.state == State::Writing) return {};
    const struct {const char* key; uint64_t Result::*field;} metrics[] = {
        {"logicalTargetBytes", &Result::target}, {"evictedBytes", &Result::evicted}, {"verifiedBytes", &Result::verified},
        {"storageWrittenBytes", &Result::written}, {"storageReadBytes", &Result::read},
        {"peakArenaCommitBytes", &Result::peakCommitted}, {"bookkeepingBytes", &Result::bookkeeping},
        {"lz4Pages", &Result::lz4Pages}, {"rawPages", &Result::rawPages},
        {"appUsageBeforeBytes", &Result::appBefore}, {"sampledPeakAppUsageBytes", &Result::appHigh},
        {"appLimitBytes", &Result::appLimit}, {"evictionMs", &Result::writeMs}, {"restoreMs", &Result::readMs},
        {"slowestVerifiedWindowUs", &Result::worstReadWindowUs}
    };
    if (root.obj.size() != std::size(metrics) + 2) return {};
    for (const auto& m : metrics) {
        const auto* value = root.get(m.key);
        if (!value || !value->isNum() || !value->isInt || value->i < 0 || value->i > 9007199254740991ll) return {};
        r.*m.field = static_cast<uint64_t>(value->i);
    }
    if (r.target != ghmemexp::QuickBytes && r.target != ghmemexp::FullBytes) return {};
    const uint64_t pages = r.lz4Pages + r.rawPages;
    if (r.verified > r.evicted || r.evicted > r.target || r.read > r.written ||
        r.written > ghmemexp::BackingLimit(r.target) || r.peakCommitted > ghmemexp::WindowBytes ||
        pages > r.target / ghmemexp::PageBytes) return {};
    if (r.state == State::Verified && (r.verified != r.target || r.read != r.written || !r.read ||
                                      pages != r.target / ghmemexp::PageBytes)) return {};
    return r;
}

struct Record {
    uint64_t savedAt = 0, firstAttempt = 0, version = 0;
    unsigned attempts = 0;
    bool sent = false, retired = false;
    std::string id, body; // Canonical result without a newline.
    uint64_t target = 0; // Derived from the stored body, including older journals.
    bool Expired(uint64_t now) const {
        return firstAttempt && (now < firstAttempt || now - firstAttempt >= SendWindow);
    }
    bool Eligible(uint64_t consent, uint64_t now, bool manual) const {
        return !sent && !retired && now && !Expired(now) && (manual ||
            (attempts < AutoAttempts && consent && consent <= savedAt && savedAt <= now));
    }
};
class Journal {
public:
    std::vector<Record> rows;
    Record* Find(std::string_view id) {
        for (auto& r : rows) if (r.id == id) return &r;
        return nullptr;
    }
    Record* Latest(uint64_t target) {
        // Insertion order survives a restart and an adjustment to the console clock.
        for (auto it = rows.rbegin(); it != rows.rend(); ++it)
            if (it->target == target) return &*it;
        return nullptr;
    }
    Record* Observe(uint64_t savedAt, std::string body, const std::string& id, uint64_t now,
                    uint64_t version, std::string_view replaceUnrequested = {}) {
        for (auto& r : rows) if (r.savedAt == savedAt && r.body == body) return &r;
        if (!savedAt || !version || !ghcollect::ValidReportId(id) || Find(id)) return nullptr;
        const auto result = ParseResult(body);
        if (!result) return nullptr;
        const auto target = result->target;
        const auto* other = Latest(target == ghmemexp::QuickBytes ? ghmemexp::FullBytes : ghmemexp::QuickBytes);
        // A newer local-only result of the same size can replace one that was
        // never requested. Keep pending requests and the other test's receipt.
        auto reusable = std::find_if(rows.begin(), rows.end(), [&](const auto& r) {
            return r.target == target && !r.attempts && r.id == replaceUnrequested;
        });
        if (reusable != rows.end()) rows.erase(reusable);
        else if (rows.size() >= Slots) {
            reusable = std::find_if(rows.begin(), rows.end(), [&](const auto& r) {
                return &r != other && (r.sent || r.retired || r.Expired(now));
            });
            if (reusable == rows.end()) return nullptr;
            rows.erase(reusable);
        }
        rows.push_back({savedAt, 0, version, 0, false, false, id, std::move(body), target});
        return &rows.back();
    }
    // Persist the original version, request ID and attempt before a POST.
    template<class Save>
    bool Begin(Record& r, uint64_t consent, uint64_t now, bool manual, const Save& save) {
        if (!r.Eligible(consent, now, manual) || !r.version ||
            r.attempts == (std::numeric_limits<unsigned>::max)()) return false;
        const auto previous = r;
        if (!r.attempts) r.firstAttempt = now;
        ++r.attempts;
        if (save()) return true;
        r = previous;
        return false;
    }
    static bool Finish(Record& row, unsigned status, std::string_view receipt) {
        if (ghcollect::AcceptedReceipt(status, row.id, receipt)) row.sent = true;
        else if (status == 404 || status == 410) row.retired = true;
        return row.sent || row.retired;
    }
    std::string Encode() const {
        std::string bytes = "nexia.memory-outbox/1\n";
        for (const auto& r : rows) {
            bytes += std::to_string(r.savedAt) + " " + std::to_string(r.firstAttempt) + " " +
                std::to_string(r.version) + " " + std::to_string(r.attempts) + " " +
                (r.sent ? "1 " : r.retired ? "2 " : "0 ") + r.id + " " + r.body + "\n";
        }
        return bytes;
    }
    bool Restore(std::string_view bytes) {
        constexpr std::string_view prefix = "nexia.memory-outbox/1\n";
        if (!bytes.starts_with(prefix)) return false;
        bytes.remove_prefix(prefix.size());
        Journal restored;
        while (!bytes.empty()) {
            if (restored.rows.size() == Slots) return false;
            const auto newline = bytes.find('\n');
            if (newline == bytes.npos) return false;
            auto line = bytes.substr(0, newline);
            bytes.remove_prefix(newline + 1);
            const auto field = [&]() {
                const auto end = line.find(' ');
                if (end == line.npos) return std::string_view{};
                const auto value = line.substr(0, end);
                line.remove_prefix(end + 1);
                return value;
            };
            const auto number = [&](auto& output) {
                const auto token = field();
                if (token.empty()) return false;
                const auto end = token.data() + token.size();
                const auto result = std::from_chars(token.data(), end, output);
                return result.ec == std::errc{} && result.ptr == end;
            };
            Record r;
            unsigned sent = 0;
            if (!number(r.savedAt) || !r.savedAt || !number(r.firstAttempt) || !number(r.version) ||
                !number(r.attempts) || !number(sent) || sent > 2 ||
                ((r.firstAttempt != 0) != (r.attempts != 0)) || !r.version ||
                (sent && !r.attempts)) return false;
            r.sent = sent == 1;
            r.retired = sent == 2;
            r.id = field();
            const auto parsed = ParseResult(line);
            if (!ghcollect::ValidReportId(r.id) || restored.Find(r.id) || !parsed) return false;
            r.target = parsed->target;
            r.body = ghmemexp::Json(*parsed);
            r.body.pop_back();
            restored.rows.push_back(std::move(r));
        }
        rows.swap(restored.rows);
        return true;
    }
};
} // namespace ghmemreport
