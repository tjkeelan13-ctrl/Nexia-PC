// The outbox contains only typed, user-authorized reports and their scoped receipts.
#pragma once
#include "gh_crash_collection.h"
#include "gh_crash_delivery_view.h"
#include "gh_crash_trace.h"
#include <algorithm>
#include <array>
#include <utility>

namespace ghcollect {

struct DeliveryRecord {
    ghsession::Result report;
    Trace trace{};
    std::string id;
    uint64_t automaticConsent = 0; // zero denotes an explicit, one-report request
    bool accepted = false;
    bool attempted = false;        // transient: an explicit retry can rearm this request
};

inline bool CanReportSdkImport(const ghsession::Result& result)
{
    return result.missingApi && result.architecture == ghsession::Architecture::X64 &&
           result.phase >= ghsession::Phase::GuestExecution;
}

inline bool SameIncident(ghsession::Result left, ghsession::Result right)
{
    left.shareArmed = right.shareArmed = false; // claiming changes only the local policy bit
    left.launcherSite = right.launcherSite = 0; // an older journal may lack the optional evidence
    return ghsession::Checkpoint(left) == ghsession::Checkpoint(right);
}

class CrashOutbox {
    static constexpr size_t maxReports = 8;
    std::vector<DeliveryRecord> rows;
    std::optional<DeliveryRecord> observed; // only in memory until authorized
    // A deliberate send may need an older queued request to finish before it
    // can be journaled. Pin this exact incident, never a later observed report.
    std::optional<DeliveryRecord> waitingForSpace;
    std::string inFlight;
    bool storageError = false;

    DeliveryRecord* Find(std::string_view id)
    {
        if (!id.empty()) for (auto& item : rows) if (item.id == id) return &item;
        return nullptr;
    }
    const DeliveryRecord* Current() const
    {
        if (observed) {
            for (const auto& item : rows) if (item.id == observed->id) return &item;
            return &*observed;
        }
        return rows.empty() ? nullptr : &rows.back();
    }
public:
    static constexpr size_t maxBytes = 1024;
    void Observe(const ghsession::Result& result, const Trace& trace, std::string id, bool replay)
    {
        if (!Reportable(result)) return;
        if (replay) {
            if (observed && SameIncident(observed->report, result)) return;
            for (auto it = rows.rbegin(); it != rows.rend(); ++it) {
                if (SameIncident(it->report, result)) { observed = *it; return; }
            }
        }
        Trace evidence = ghsession::IsSteamSetupFailure(result.reason) ? Trace{} : trace;
        if (!CanReportSdkImport(result)) evidence.SetSdkImport(0);
        if (!ghsession::HasLauncherReadEvidence(result)) evidence.SetLauncherSite(0);
        else if (result.launcherSite) evidence.SetLauncherSite(result.launcherSite);
        observed = DeliveryRecord{result, evidence, std::move(id)};
        storageError = false;
    }

    DeliveryView View(uint64_t now) const
    {
        const auto* current = Current();
        if (!current) return {};
        if (!ghsession::Recent(current->report, now)) return {DeliveryState::Expired, {}};
        if (current->accepted) return {DeliveryState::Sent, current->id};
        if (storageError) return {DeliveryState::StorageError, {}};
        if (!inFlight.empty() && current->id == inFlight) return {DeliveryState::Sending, {}};
        for (const auto& row : rows)
            if (row.id == current->id) return {row.attempted ? DeliveryState::Retry : DeliveryState::Queued, {}};
        return {DeliveryState::Ready, {}};
    }

    template<class NewId> void RecoverMissingId(const NewId& generate)
    {
        if (observed && !ValidReportId(observed->id)) observed->id = generate();
    }

    // Serialize immutable request bodies and the matching receipt before transmission.
    // The server can safely acknowledge the same UUID after a response is lost.
    std::string Encode() const
    {
        std::string s = "NXQ2";
        for (const auto& r : rows) {
            s.push_back(r.accepted ? 1 : 0);
            for (unsigned shift = 0; shift < 64; shift += 8) s.push_back(char(r.automaticConsent >> shift));
            s += r.id;
            s += ghsession::Checkpoint(r.report);
            const auto trace = EncodeTrace(r.trace);
            s.push_back(static_cast<char>(trace.size()));
            s += trace;
        }
        const auto crc = ghzip::Crc32(reinterpret_cast<const uint8_t*>(s.data()), s.size());
        for (unsigned shift = 0; shift < 32; shift += 8) s.push_back(char(crc >> shift));
        return s;
    }

    bool Restore(std::span<const uint8_t> bytes, uint64_t consent, uint64_t now)
    {
        if (bytes.size() < 8 || bytes.size() > maxBytes) return false;
        const auto end = bytes.size() - 4;
        if (std::string_view(reinterpret_cast<const char*>(bytes.data()), 4) != "NXQ2" ||
            ghzip::Crc32(bytes.data(), end) != ghzip::Rd32(bytes.data() + end)) return false;
        std::vector<DeliveryRecord> valid;
        std::vector<std::string> ids;
        for (size_t at = 4; at < end;) {
            constexpr size_t fixed = 1 + 8 + 36 + ghsession::CheckpointBytes + 1;
            if (end - at < fixed || ids.size() >= maxReports) return false;
            DeliveryRecord item{};
            if (bytes[at] > 1) return false;
            item.accepted = bytes[at++] == 1;
            item.automaticConsent = ghzip::Rd32(bytes.data() + at) | (uint64_t{ghzip::Rd32(bytes.data() + at + 4)} << 32);
            at += 8;
            item.id.assign(reinterpret_cast<const char*>(bytes.data() + at), 36);
            at += 36;
            if (!ValidReportId(item.id) || std::find(ids.begin(), ids.end(), item.id) != ids.end()) return false;
            ids.push_back(item.id);
            if (!ghsession::Restore(bytes.subspan(at, ghsession::CheckpointBytes), item.report) || !Reportable(item.report))
                return false;
            at += ghsession::CheckpointBytes;
            const size_t count = bytes[at++];
            if (count > Trace::MaxEncoded || end - at < count || !DecodeTrace({reinterpret_cast<const char*>(bytes.data() + at), count}, item.trace))
                return false;
            at += count;
            if (item.trace.SdkImport() && !CanReportSdkImport(item.report)) return false;
            if (ghsession::IsSteamSetupFailure(item.report.reason) && count) return false;
            if (!ghsession::Recent(item.report, now)) continue;
            if (item.automaticConsent && !item.accepted && !Pending{item.automaticConsent, item.report}.Eligible(consent, now))
                continue;
            valid.push_back(std::move(item));
        }
        rows = std::move(valid);
        return true;
    }

    void RetryAuthorized()
    {
        for (auto& row : rows)
            if (!row.accepted && row.id != inFlight) row.attempted = false;
    }

    template<class Save> bool Queue(uint64_t consent, uint64_t now, bool manual, const Save& save)
    {
        const auto* selected = Current();
        if (!selected || !ghsession::Recent(selected->report, now)) return false;
        if (auto* row = Find(selected->id)) {
            if (manual && !row->accepted) {
                if (row->automaticConsent) {
                    const auto previous = row->automaticConsent;
                    row->automaticConsent = 0;
                    if (!save(Encode())) { row->automaticConsent = previous; storageError = true; return false; }
                }
                if (row->id != inFlight) row->attempted = false;
            }
            storageError = false;
            return true;
        }
        if (!manual && !Pending{consent, selected->report}.Eligible(consent, now)) return false;
        auto item = *selected;
        if (!ValidReportId(item.id)) { storageError = true; return false; }
        // Roll back all changes if the file replacement fails, including a potential eviction.
        auto prior = rows;
        std::erase_if(rows, [&](const auto& row){ return !ghsession::Recent(row.report, now) && row.id != inFlight; });
        if (rows.size() == maxReports) {
            const auto old = std::find_if(rows.begin(), rows.end(), [](const auto& row){ return row.accepted; });
            if (old == rows.end()) {
                if (manual && (!waitingForSpace || waitingForSpace->id == item.id)) {
                    item.automaticConsent = 0;
                    item.accepted = item.attempted = false;
                    waitingForSpace = item;
                }
                storageError = true;
                return false;
            }
            rows.erase(old);
        }
        item.automaticConsent = manual ? 0 : consent;
        item.accepted = item.attempted = false;
        rows.push_back(std::move(item));
        if (!save(Encode())) { rows.swap(prior); storageError = true; return false; }
        if (waitingForSpace && waitingForSpace->id == selected->id) waitingForSpace.reset();
        storageError = false;
        return true;
    }

    std::optional<DeliveryRecord> Begin(uint64_t consent, uint64_t now)
    {
        if (!inFlight.empty()) return std::nullopt;
        for (auto& r : rows) {
            if (r.accepted || r.attempted || !ghsession::Recent(r.report, now) ||
                (r.automaticConsent && !Pending{r.automaticConsent, r.report}.Eligible(consent, now))) continue;
            auto attempt = r;
            inFlight = r.id;
            r.attempted = true;
            return attempt;
        }
        return std::nullopt;
    }

    template<class Save> void End(std::string_view id, unsigned status, std::string_view receipt, const Save& save)
    {
        if (id != inFlight) return;
        inFlight.clear();
        if (auto* row = Find(id); row && AcceptedReceipt(status, id, receipt)) {
            row->accepted = true;
            // An interrupted/missed receipt write leaves the identical request ID on disk.
            // Its replay cannot insert a duplicate at the inbox.
            if (waitingForSpace) {
                auto before = rows;
                // Rows are full here; this request has an actual receipt and can
                // give up its slot. Submission of the deferred request still
                // requires a durable queue write before the worker can take it.
                std::erase_if(rows, [&](const auto& old){ return old.id == id; });
                rows.push_back(*waitingForSpace);
                if (save(Encode())) {
                    if (observed && observed->id == waitingForSpace->id) storageError = false;
                    waitingForSpace.reset();
                    return;
                }
                rows.swap(before);
            }
            save(Encode());
        }
    }

    bool SendingAutomatic() const
    {
        for (const auto& r : rows) if (r.id == inFlight) return r.automaticConsent != 0;
        return false;
    }
    template<class Save> bool RevokeAutomatic(const Save& save)
    {
        std::erase_if(rows, [](const auto& r){ return r.automaticConsent && !r.accepted; });
        return save(Encode());
    }
};
}
