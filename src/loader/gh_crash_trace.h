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
    ProtectionsSet, TlsCallbacks, EntryCalled, GuestException, EntryReturned, GuestExit, GlContextDeclined,
    WindowClassRegistered, WindowHandleReturned, X86CrtAbort,
    X86CrtAssert, X86CrtTerminate, X86CrtParameter, X86CrtPurecall, X86CrtLength, X86CrtThread,
    X86AssertGameUi, X86AssertVgui, X86AssertInput, X86AssertEngine, X86AssertFiles,
    GlDeviceContext, GlPixelFormat, GlCurrent, GlSwap, GlSecondDc, GlSecondFormat, GlSecondCurrent
};

inline constexpr auto TraceNames = std::to_array<std::string_view>({
    "", "steam_bridge_loaded", "steam_engine_begin", "steam_engine_returned", "guest_read",
    "x86_begin", "x86_failed", "x86_returned", "image_allocated", "image_relocated", "imports_bound",
    "protections_set", "tls_callbacks", "entry_called", "guest_exception", "entry_returned", "guest_exit", "gl_context_declined",
    "window_class_registered", "window_handle_returned", "x86_crt_abort",
    "x86_crt_assert", "x86_crt_terminate", "x86_crt_parameter", "x86_crt_purecall", "x86_crt_length", "x86_crt_thread",
    "x86_assert_gameui", "x86_assert_vgui", "x86_assert_input", "x86_assert_engine", "x86_assert_files",
    "gl_device_context", "gl_pixel_format", "gl_current", "gl_swap",
    "gl_second_dc", "gl_second_format", "gl_second_current"
});
static_assert(TraceNames.size() == static_cast<size_t>(TraceEvent::GlSecondCurrent) + 1);

inline constexpr TraceEvent CrtMarker(std::string_view symbol)
{
    using enum TraceEvent;
    if (symbol == "nexia_crt_abort_marker") return X86CrtAbort;
    if (symbol == "nexia_crt_assert_marker") return X86CrtAssert;
    if (symbol == "nexia_crt_terminate_marker") return X86CrtTerminate;
    if (symbol == "nexia_crt_parameter_marker") return X86CrtParameter;
    if (symbol == "nexia_crt_purecall_marker") return X86CrtPurecall;
    if (symbol == "nexia_crt_length_marker") return X86CrtLength;
    if (symbol == "nexia_crt_thread_marker") return X86CrtThread;
    return None;
}

class Trace {
public:
    static constexpr size_t Capacity = 16;
    static constexpr size_t MaxEncoded = Capacity + 6;
    uint16_t SdkImport() const { return sdkImport; }
    void SetSdkImport(uint16_t id) { sdkImport = id; }
    uint16_t LauncherSite() const { return site; }
    void SetLauncherSite(uint16_t id) { site = id; }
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
    uint16_t site = 0, sdkImport = 0;
};

inline std::string EncodeTrace(const Trace& trace)
{
    std::string bytes;
    for (size_t i = 0; i < trace.Size(); ++i) bytes.push_back(static_cast<char>(trace[i]));
    if (const auto id = trace.SdkImport()) {
        bytes.push_back(static_cast<char>(0xfe));
        bytes.push_back(static_cast<char>(id & 255));
        bytes.push_back(static_cast<char>(id >> 8));
    }
    if (const auto site = trace.LauncherSite()) {
        bytes.push_back(static_cast<char>(0xff));
        bytes.push_back(static_cast<char>(site & 255));
        bytes.push_back(static_cast<char>(site >> 8));
    }
    return bytes;
}

inline bool DecodeTrace(std::string_view bytes, Trace& result)
{
    result = {};
    if (bytes.size() > Trace::MaxEncoded) return false;
    Trace parsed;
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[bytes.size()-3]) == 0xff) {
        const auto end = reinterpret_cast<const uint8_t*>(bytes.data()+bytes.size());
        const auto site = uint16_t(end[-2] | (uint16_t(end[-1]) << 8));
        if (!site) return false;
        parsed.SetLauncherSite(site);
        bytes.remove_suffix(3);
    }
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[bytes.size()-3]) == 0xfe) {
        const auto end = reinterpret_cast<const uint8_t*>(bytes.data()+bytes.size());
        const auto id = uint16_t(end[-2] | (uint16_t(end[-1]) << 8));
        if (!id) return false;
        parsed.SetSdkImport(id);
        bytes.remove_suffix(3);
    }
    if (bytes.size() > Trace::Capacity) return false;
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
    if (!trace.Size() && !trace.LauncherSite() && !trace.SdkImport()) return body;
    const auto end = body.find_last_not_of(" \t\r\n");
    if (end == std::string::npos || body[end] != '}') return {};
    body.resize(end);
    body += ",\"events\":[";
    const size_t total = trace.Size() + (trace.LauncherSite() != 0) + (trace.SdkImport() != 0);
    const size_t first = total > Trace::Capacity ? total - Trace::Capacity : 0;
    for (size_t i = first; i < trace.Size(); ++i) {
        if (i != first) body += ',';
        body += '"';
        body += TraceNames[static_cast<size_t>(trace[i])];
        body += '"';
    }
    if (const auto site = trace.LauncherSite()) {
        if (trace.Size()) body += ',';
        body += "{\"launcherSite\":" + std::to_string(site) + '}';
    }
    if (const auto id = trace.SdkImport()) {
        if (trace.Size() || trace.LauncherSite()) body += ',';
        body += "{\"sdkImport\":" + std::to_string(id) + '}';
    }
    body += "]}\n";
    return body;
}

// Only the worker assigned to this run may record. Lifecycle and failure
// handling never wait for a worker which could be in the middle of shutdown.
class SessionTrace {
public:
    uint64_t Begin(bool captureGuestWindow = false) noexcept
    {
        active.store(0);
        std::unique_lock lock(mutex, std::try_to_lock);
        if (!lock) return 0;
        trace = {};
        insideEntry = false;
        armWindowOnEntry = captureGuestWindow;
        secondDc = 0;
        pendingWindowEvents = {};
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
        if (!lock || worker != Active() || worker != generation) return;
        if (event == TraceEvent::EntryCalled) insideEntry = true;
        if (event == TraceEvent::GuestException || event == TraceEvent::GuestExit || event == TraceEvent::EntryReturned)
            insideEntry = false;
        // Steam uses the same window shims during bootstrap. Only the selected
        // guest worker can contribute window and graphics observations after PE entry.
        if (event == TraceEvent::EntryCalled && armWindowOnEntry) {
            pendingWindowEvents.fill(true);
            armWindowOnEntry = false;
        } else if (event == TraceEvent::WindowClassRegistered || event == TraceEvent::WindowHandleReturned ||
                   (event >= TraceEvent::GlDeviceContext && event <= TraceEvent::GlSwap)) {
            const size_t slot = event >= TraceEvent::GlDeviceContext ?
                2 + size_t(event) - size_t(TraceEvent::GlDeviceContext) :
                size_t(event) - size_t(TraceEvent::WindowClassRegistered);
            auto& pending = pendingWindowEvents[slot];
            if (!pending) {
                // One extra DC acquisition after the probe context is current
                // and before the first swap. Never record handles or GL strings.
                if (!pendingWindowEvents[5] || pendingWindowEvents[4]) return;
                if (event == TraceEvent::GlDeviceContext && !secondDc) {
                    secondDc = 1; event = TraceEvent::GlSecondDc;
                } else if (event == TraceEvent::GlPixelFormat && secondDc == 1) {
                    secondDc = 2; event = TraceEvent::GlSecondFormat;
                } else if (event == TraceEvent::GlCurrent && (secondDc == 1 || secondDc == 2)) {
                    secondDc = 3; event = TraceEvent::GlSecondCurrent;
                } else return;
            }
            pending = false;
        } else if (event == TraceEvent::GuestException || event == TraceEvent::GuestExit ||
                   event == TraceEvent::EntryReturned) {
            pendingWindowEvents = {};
        }
        trace.Add(event);
    }
    void RecordSdkImport(uint64_t worker, uint16_t id) noexcept
    {
        if (!id || !worker || worker != Active()) return;
        std::unique_lock lock(mutex, std::try_to_lock);
        if (lock && worker == Active() && worker == generation && insideEntry) trace.SetSdkImport(id);
    }
    void RecordLauncherSite(uint64_t worker, uint16_t site) noexcept
    {
        if (!site || !worker || worker != Active()) return;
        std::unique_lock lock(mutex, std::try_to_lock);
        if (lock && worker == Active() && worker == generation) trace.SetLauncherSite(site);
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
    bool armWindowOnEntry = false, insideEntry = false;
    unsigned secondDc = 0;
    std::array<bool, 6> pendingWindowEvents{};
    Trace trace;
};
} // namespace ghcollect
