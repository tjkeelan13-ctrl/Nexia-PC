// UI thread's final check before freeing a mapped guest executable and its unwind table.
#pragma once
#include <windows.h>
#include <span>
#include <mutex>
#include <vector>
#include <algorithm>

namespace ghthread {
// Thread IDs are reusable after exit. Keep an independent waitable handle
// until retirement so a later host/download thread cannot inherit its label.
class GuestStarts {
    struct Entry { DWORD id; HANDLE handle; };
    std::mutex mutex;
    std::vector<Entry> entries;
    unsigned starting = 0;
    bool closing = false, incomplete = false;
public:
    class Start {
        GuestStarts& ledger;
        bool accepted;
    public:
        explicit Start(GuestStarts& owner) : ledger(owner) {
            std::lock_guard lock(ledger.mutex);
            accepted = !ledger.closing;
            if (accepted) ++ledger.starting;
        }
        Start(const Start&) = delete;
        ~Start() {
            if (accepted) { std::lock_guard lock(ledger.mutex); --ledger.starting; }
        }
        explicit operator bool() const { return accepted; }
    };

    void Note(HANDLE original, DWORD expectedId) {
        std::lock_guard lock(mutex);
        HANDLE owned = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), original, GetCurrentProcess(), &owned,
                             SYNCHRONIZE | THREAD_QUERY_LIMITED_INFORMATION, FALSE, 0)) {
            incomplete = true;
            return;
        }
        const DWORD id = GetThreadId(owned);
        if (!id || (expectedId && id != expectedId)) {
            CloseHandle(owned);
            incomplete = true;
            return;
        }
        if (WaitForSingleObject(owned, 0) == WAIT_OBJECT_0) { CloseHandle(owned); return; }
        if ((entries.size() & 63u) == 63u)
            std::erase_if(entries, [](const Entry& e) {
                if (WaitForSingleObject(e.handle, 0) != WAIT_OBJECT_0) return false;
                CloseHandle(e.handle);
                return true;
            });
        try { entries.push_back({id, owned}); }
        catch (...) { CloseHandle(owned); incomplete = true; }
    }
    bool CloseStarts() {
        std::lock_guard lock(mutex);
        closing = true;
        return !starting && !incomplete;
    }
    bool OwnsLive(DWORD id) {
        std::lock_guard lock(mutex);
        return std::any_of(entries.begin(), entries.end(), [id](const Entry& e) {
            return (!id || e.id == id) && WaitForSingleObject(e.handle, 0) == WAIT_TIMEOUT;
        });
    }
    void Reset() {
        std::lock_guard lock(mutex);
        for (const auto& e : entries) CloseHandle(e.handle);
        entries.clear();
        incomplete = closing = false;
    }
};

struct ExitCandidate {
    DWORD tid;
    HANDLE handle;
    bool created;
    const char* held = nullptr;
};
struct Inspection { bool complete; const char* match; };
struct FreezeResult { bool safe; unsigned attempts; unsigned held; };

// No allocation or logging between the first suspension and the lock probe.
// An expired snapshot entry may be ignored only if its thread has actually exited.
template<class Inspect, class Probe, class Delay>
FreezeResult FreezeForUnmap(std::span<ExitCandidate> threads, Inspect inspect, Probe probe, Delay delay)
{
    constexpr unsigned maxAttempts = 12;
    for (unsigned attempt = 1; attempt <= maxAttempts; ++attempt) {
        unsigned held = 0;
        bool readable = true;
        for (auto& t : threads) {
            if (WaitForSingleObject(t.handle, 0) == WAIT_OBJECT_0) continue;
            if (SuspendThread(t.handle) == DWORD(-1)) {
                if (WaitForSingleObject(t.handle, 0) == WAIT_OBJECT_0) continue;
                readable = false;
                break;
            }
            const auto ownership = t.created ? Inspection{true, "created"} : inspect(t.handle);
            t.held = ownership.match;
            if (t.held) {
                ++held;
            } else {
                const bool resumed = ResumeThread(t.handle) != DWORD(-1);
                if ((!resumed || !ownership.complete) && WaitForSingleObject(t.handle, 0) != WAIT_OBJECT_0) {
                    readable = false;
                    break;
                }
            }
        }
        if (readable && (!held || probe())) return {true, attempt, held};
        for (auto& t : threads) {
            if (!t.held) continue;
            if (ResumeThread(t.handle) == DWORD(-1) && WaitForSingleObject(t.handle, 0) != WAIT_OBJECT_0)
                readable = false;
            t.held = nullptr;
        }
        if (!readable || attempt == maxAttempts) return {false, attempt, 0};
        delay(attempt);
    }
    return {false, maxAttempts, 0};
}
} // namespace ghthread
