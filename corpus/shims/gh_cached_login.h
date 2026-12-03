#pragma once
#include "gh_cached_login_status.h"
#include <charconv>
#include <cstdint>
#include <cstring>

namespace ghcachedlogin {
// The console recovery writer accepts a complete private record up to 16 KiB.
// Storage for the extra terminal NUL belongs to the calling worker.
constexpr size_t MaxRecord = 16 * 1024;
struct Record {
    char* account = nullptr;
    char* token = nullptr;
    uint64_t sid = 0;
};

// Parse all three fields in place. A prefix read or an invalid SteamID must
// never be submitted to the runtime as an apparently complete credential.
inline bool Parse(char* data, size_t count, Record& record) {
    record = {};
    if (!data || !count || count > MaxRecord || std::memchr(data, 0, count)) return false;
    data[count] = 0;
    char* sid = std::strchr(data, '\n');
    if (!sid) return false;
    *sid++ = 0;
    size_t nameLength = std::strlen(data);
    while (nameLength && (data[nameLength - 1] == '\r' || data[nameLength - 1] == ' ')) data[--nameLength] = 0;
    if (!nameLength || std::strchr(data, '\r')) return false;
    char* token = std::strchr(sid, '\n');
    if (!token) return false;
    *token++ = 0;
    char* endSid = token - 1;
    if (endSid != sid && endSid[-1] == '\r') --endSid;
    uint64_t value = 0;
    const auto result = std::from_chars(sid, endSid, value);
    if (result.ec != std::errc() || result.ptr != endSid || !value) return false;
    char* end = data + count;
    while (end > token && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t')) --end;
    *end = 0;
    if (end == token || std::strpbrk(token, "\r\n\t ")) return false;
    record = {data, token, value};
    return true;
}

// A foreign runtime call may itself stall. The launcher separately enforces
// its UI timeout. Between calls stop at the first unconfirmed prerequisite.
template<class Engine, class Notify>
uint64_t Resume(Engine& engine, uint64_t expected, Notify notify) {
    auto wait = [&](unsigned polls, auto predicate) {
        for (unsigned n = 0; n < polls; ++n) {
            if (predicate()) return true;
            engine.SleepPoll();
        }
        return predicate();
    };
    if (engine.LoggedOn() && engine.AccountId() == expected) return expected;
    notify(Stage::Disconnecting);
    engine.LogOff();
    if (!wait(40, [&] { return engine.Disconnected(); })) { notify(Stage::DisconnectTimeout); return 0; }
    notify(Stage::Connecting);
    engine.Connect();
    if (!wait(100, [&] { return engine.Connected(); })) { notify(Stage::ConnectTimeout); return 0; }
    notify(Stage::Confirming);
    engine.Submit();
    uint64_t observed = 0;
    if (wait(150, [&] {
        if (!engine.LoggedOn()) return false;
        observed = engine.AccountId();
        return observed == expected;
    })) return expected;
    notify(observed ? Stage::AccountMismatch : Stage::ConfirmTimeout);
    return 0;
}
}
