// Temporary Xbox field test. The existing private inbox transport supplies TLS,
// consent rechecks and matching receipt validation. The backing file is never read here.
#pragma once
#include "gh_memory_report.h"
#include <deque>
#include <mutex>

namespace ghmemreport {
struct Request { std::string id; uint64_t consent; }; // zero denotes an explicit Send action
struct ConsoleInbox {
    std::mutex mutex;
    Journal journal;
    std::deque<Request> queue;
    std::string latestBody, latestId, active;
    uint64_t latestTarget = 0;
    bool loaded = false, blocked = false, worker = false, localError = false;
};
inline ConsoleInbox inbox;
inline std::wstring OutboxPath() { return std::wstring(kLocalState) + L"NexiaMemoryOutbox.dat"; }
inline bool Save() { return ghrepo::WriteFileAtomic(OutboxPath(), inbox.journal.Encode()); }

inline bool Permitted(uint64_t consent) {
    return !consent || LuiCrashCollectionAllowed(consent);
}

inline DWORD WINAPI Deliver(void*)
{
    try {
        for (;;) {
            Record request;
            Request grant;
            {
                std::lock_guard lock(inbox.mutex);
                if (inbox.queue.empty()) {
                    inbox.worker = false;
                    return 0;
                }
                grant = std::move(inbox.queue.front());
                inbox.queue.pop_front();
                auto* row = inbox.journal.Find(grant.id);
                const uint64_t now = LuiCrashCollectionClock();
                if (!row || !Permitted(grant.consent) || !row->Eligible(grant.consent, now, !grant.consent)) continue;
                if (!inbox.journal.Begin(*row, grant.consent, now, !grant.consent, Save)) {
                    inbox.localError = true;
                    continue;
                }
                request = *row;
                inbox.active = request.id;
            }
            ghcollect::HttpResponse response;
            try {
                response = ghcollect::PostPrivate(ghcollect::kMemoryRoute, request.body, request.id,
                    Permitted, grant.consent, request.version);
            } catch (...) {}
            {
                std::lock_guard lock(inbox.mutex);
                auto* row = inbox.journal.Find(request.id);
                if (row && Journal::Finish(*row, response.status, response.receipt)) {
                    if (!Save()) inbox.localError = true; // restart reuses the persisted request ID
                }
                inbox.active.clear();
            }
        }
    } catch (...) {}
    std::lock_guard lock(inbox.mutex);
    inbox.active.clear();
    inbox.queue.clear();
    inbox.localError = true;
    inbox.worker = false;
    return 0;
}

// Called under the queue lock. One attempt per startup/completion or explicit button,
// at most two automatic attempts in the lifetime of a receipt.
inline void Schedule(bool manual, const std::string& selectedId)
{
    if (inbox.blocked) return;
    const uint64_t consent = g_luiCrashConsent.load(), now = LuiCrashCollectionClock();
    for (const auto& row : inbox.journal.rows) {
        if (manual && row.id != selectedId) continue;
        if (!row.Eligible(consent, now, manual) || row.id == inbox.active ||
            std::any_of(inbox.queue.begin(), inbox.queue.end(), [&](const auto& item) { return item.id == row.id; })) continue;
        inbox.queue.push_back({row.id, manual ? 0 : consent});
    }
    if (inbox.queue.empty() || inbox.worker) return;
    if (HANDLE worker = CreateThread(nullptr, 0, Deliver, nullptr, 0, nullptr)) {
        inbox.worker = true;
        CloseHandle(worker);
    } else {
        inbox.queue.clear();
        inbox.localError = true;
    }
}

// Called under the queue lock. A failed save of the newest run must never
// let its Send button accidentally submit the previous result of that size.
inline Record* Selected(uint64_t target)
{
    if (!target || target == inbox.latestTarget) return inbox.journal.Find(inbox.latestId);
    return inbox.journal.Latest(target);
}

inline void LoadSaved(bool manual = false, uint64_t target = 0) noexcept
{
    try {
        std::lock_guard lock(inbox.mutex);
        std::vector<uint8_t> bytes;
        inbox.localError = false;
        if (!inbox.loaded) {
            const auto path = OutboxPath();
            if (ghrepo::ReadFileAll(path, bytes, Slots * (MaxBody + 160) + 64)) {
                inbox.blocked = bytes.empty() || !inbox.journal.Restore(
                    {reinterpret_cast<const char*>(bytes.data()), bytes.size()});
            } else {
                inbox.blocked = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES ||
                                GetLastError() != ERROR_FILE_NOT_FOUND;
            }
            inbox.loaded = true;
        }
        inbox.latestBody.clear();
        inbox.latestId.clear();
        inbox.latestTarget = 0;
        const auto path = std::wstring(kLocalState) + L"NexiaMemoryExperiment.json";
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            // One handle binds the original save time to the same measured bytes across atomic replacements.
            FILETIME stamp{};
            char sample[MaxBody + 1];
            DWORD count = 0;
            const bool read = GetFileTime(file, nullptr, nullptr, &stamp) &&
                              ReadFile(file, sample, sizeof(sample), &count, nullptr);
            CloseHandle(file);
            const auto result = read ? ParseResult({sample, count}) : std::nullopt;
            if (result) {
                inbox.latestTarget = result->target;
                const uint64_t savedAt = (uint64_t{stamp.dwHighDateTime} << 32) | stamp.dwLowDateTime;
                inbox.latestBody = ghmemexp::Json(*result);
                inbox.latestBody.pop_back();
                for (const auto& r : inbox.journal.rows) {
                    if (r.savedAt == savedAt && r.body == inbox.latestBody) inbox.latestId = r.id;
                }
                const uint64_t now = LuiCrashCollectionClock(), consent = g_luiCrashConsent.load();
                if (inbox.latestId.empty() && !inbox.blocked) {
                    // Keep the last measurement per test size locally even when
                    // sharing is off. Schedule still requires consent or an
                    // explicit Send for the selected result.
                    std::string replaceId;
                    const auto* prior = inbox.journal.Latest(result->target);
                    if (prior && !prior->attempts && prior->id != inbox.active &&
                        !prior->Eligible(consent, now, false) &&
                        std::none_of(inbox.queue.begin(), inbox.queue.end(),
                            [&](const auto& req) { return req.id == prior->id; })) replaceId = prior->id;
                    auto journal = inbox.journal;
                    auto* row = inbox.journal.Observe(savedAt, inbox.latestBody, LuiNewCrashId(), now,
                                                      GhOwnPackageVersion(), replaceId);
                    if (row && Save()) inbox.latestId = row->id;
                    else { inbox.journal = std::move(journal); inbox.localError = true; }
                }
            } else inbox.localError = true;
        }
        const auto* selected = Selected(target);
        Schedule(manual, selected ? selected->id : std::string{});
    } catch (...) {}
}

struct Display { std::wstring text; bool canSend = false; };
inline Display View(uint64_t target = 0)
{
    std::lock_guard lock(inbox.mutex);
    if (inbox.blocked) return {L"Private delivery unavailable. Local measurements are retained."};
    auto* row = Selected(target);
    const bool current = !target || target == inbox.latestTarget;
    if (row && row->sent)
        return {L"Private inbox received  " + std::wstring(row->id.begin(), row->id.end())};
    if (row && row->retired) return {L"Memory test inbox closed. Local result retained."};
    if (inbox.localError && current) return {L"Local report could not be prepared.", !inbox.latestBody.empty()};
    if (!row) return current && !inbox.latestBody.empty() ? Display{L"Saved on this console", true} : Display{};
    if (row->id == inbox.active) return {L"Sending to private inbox…"};
    for (const auto& pending : inbox.queue) if (pending.id == row->id) return {L"Queued for private inbox"};
    if (row->Expired(LuiCrashCollectionClock())) return {L"Delivery window ended. Local result retained."};
    return {row->attempts ? L"Delivery unconfirmed" : L"Saved on this console", true};
}
} // namespace ghmemreport
