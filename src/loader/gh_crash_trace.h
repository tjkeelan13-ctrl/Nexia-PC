// A short log of trusted loader milestones. There is no free-text capture API.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

namespace ghcollect {
enum class TraceEvent : uint8_t {
    None, SteamBridgeLoaded, SteamEngineBegin, SteamEngineReturned, GuestRead,
    X86Begin, X86Failed, X86Returned, ImageAllocated, ImageRelocated, ImportsBound,
    ProtectionsSet, TlsCallbacks, EntryCalled, GuestException, EntryReturned, GuestExit
};

inline constexpr auto TraceNames = std::to_array<std::string_view>({
    "", "steam_bridge_loaded", "steam_engine_begin", "steam_engine_returned", "guest_read",
    "x86_begin", "x86_failed", "x86_returned", "image_allocated", "image_relocated", "imports_bound",
    "protections_set", "tls_callbacks", "entry_called", "guest_exception", "entry_returned", "guest_exit"
});
static_assert(TraceNames.size() == static_cast<size_t>(TraceEvent::GuestExit) + 1);

class Trace {
public:
    static constexpr size_t Capacity = 16;
    size_t Size() const { return count; }
    TraceEvent operator[](size_t i) const { return events[i]; }
    bool operator==(const Trace&) const = default;

    void Add(TraceEvent event) noexcept
    {
        if (event == TraceEvent::None || static_cast<size_t>(event) >= TraceNames.size() ||
            (count && events[count-1] == event)) return;
        if (count == Capacity) {
            std::move(events.begin()+1, events.end(), events.begin());
            --count;
        }
        events[count++] = event;
    }
private:
    std::array<TraceEvent, Capacity> events{};
    size_t count = 0;
};

inline std::string EncodeTrace(const Trace& trace)
{
    std::string bytes;
    for (size_t i = 0; i < trace.Size(); ++i) bytes.push_back(static_cast<char>(trace[i]));
    return bytes;
}

inline bool DecodeTrace(std::string_view bytes, Trace& result)
{
    result = {};
    if (bytes.size() > Trace::Capacity) return false;
    Trace parsed;
    for (const unsigned char value : bytes) {
        if (!value || value >= TraceNames.size() ||
            (parsed.Size() && parsed[parsed.Size()-1] == static_cast<TraceEvent>(value))) return false;
        parsed.Add(static_cast<TraceEvent>(value));
    }
    result = parsed;
    return true;
}

// The body is the typed report from ghsession::ToJson. A previous build or a
// previous process can have a valid report without an associated trace.
inline std::string WithTrace(std::string body, const Trace& trace)
{
    if (!trace.Size()) return body;
    const auto end = body.find_last_not_of(" \t\r\n");
    if (end == std::string::npos || body[end] != '}') return {};
    body.resize(end);
    body += ",\"events\":[";
    for (size_t i = 0; i < trace.Size(); ++i) {
        if (i) body += ',';
        body += '"';
        body += TraceNames[static_cast<size_t>(trace[i])];
        body += '"';
    }
    body += "]}\n";
    return body;
}

// Only the worker assigned to this run may record. Lifecycle and failure
// handling never wait for a worker which could be in the middle of shutdown.
class SessionTrace {
public:
    uint64_t Begin() noexcept
    {
        active.store(0);
        std::unique_lock lock(mutex, std::try_to_lock);
        if (!lock) return 0;
        trace = {};
        ++generation;
        if (!generation) ++generation;
        active.store(generation);
        return generation;
    }
    uint64_t Active() const noexcept { return active.load(); }
    void Finish() noexcept { active.store(0); }

    void Record(uint64_t worker, TraceEvent event) noexcept
    {
        if (!worker || worker != Active()) return;
        std::unique_lock lock(mutex, std::try_to_lock);
        if (lock && worker == Active() && worker == generation) trace.Add(event);
    }
    Trace Snapshot(uint64_t run) noexcept
    {
        if (!run) return {};
        std::unique_lock lock(mutex, std::try_to_lock);
        return lock && run == generation ? trace : Trace{};
    }
private:
    std::atomic<uint64_t> active{};
    std::mutex mutex;
    uint64_t generation = 0;
    Trace trace;
};
} // namespace ghcollect
