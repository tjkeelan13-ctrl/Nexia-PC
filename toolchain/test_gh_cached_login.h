#pragma once
#include "../corpus/shims/gh_cached_login.h"
#include <cassert>
#include <string>
#include <vector>

inline void CheckCachedGameBridge() {
    using namespace ghcachedlogin;
    auto record = [](std::string bytes, bool expected, const char* token = "") {
        const auto count = bytes.size();
        bytes.push_back(0);
        Record fields;
        assert(Parse(bytes.data(), count, fields) == expected);
        if (expected) {
            assert(fields.sid == 42 && std::strcmp(fields.account, "fixture") == 0);
            assert(std::strcmp(fields.token, token) == 0);
        } else assert(!fields.token && !fields.account && !fields.sid);
    };
    record("fixture\n42\nsample\n", true, "sample");
    record("fixture\r\n42\r\nsample\r\n", true, "sample");
    record("fixture\n42\nsample", true, "sample");
    const std::string prefix = "fixture\n42\n";
    std::string longValue(MaxRecord - prefix.size(), 'x');
    record(prefix + longValue, true, longValue.c_str());
    record(prefix + longValue + "z", false);
    record(prefix + std::string("sam\0ple", 7), false);
    record(prefix + "sample\nextra\n", false);
    record("fixture\n18446744073709551616\nsample", false);
    record("fixture\n42xyz\nsample", false);
    record("fixture\n0\nsample", false);
    record("fixture\n42\n", false);
    record("\r\n42\nsample", false);

    struct Engine {
        bool online = false, loggedOff = false, connected = false, submitted = false;
        bool canDisconnect = true, canConnect = true, canConfirm = true;
        uint64_t id = 0, reply = 42;
        unsigned sleeps = 0, logoffs = 0;
        bool LoggedOn() const { return online; }
        uint64_t AccountId() const { return id; }
        void LogOff() { ++logoffs; loggedOff = canDisconnect; online = false; id = 0; }
        bool Disconnected() const { return loggedOff; }
        void Connect() { assert(loggedOff); connected = canConnect; }
        bool Connected() const { return connected; }
        void Submit() { assert(connected); submitted = true; }
        void SleepPoll() { ++sleeps; if (submitted && canConfirm) { online = true; id = reply; } }
    };
    std::vector<Stage> steps;
    auto run = [&](Engine& engine) {
        steps.clear();
        return Resume(engine, 42, [&](Stage stage) { steps.push_back(stage); });
    };
    Engine engine;
    assert(run(engine) == 42 && engine.logoffs == 1);
    assert((steps == std::vector<Stage>{Stage::Disconnecting, Stage::Connecting, Stage::Confirming}));
    assert(run(engine) == 42 && engine.logoffs == 1 && steps.empty());
    engine = {};
    engine.canDisconnect = false;
    assert(!run(engine) && steps.back() == Stage::DisconnectTimeout && engine.sleeps == 40 && !engine.submitted);
    engine = {};
    engine.canConnect = false;
    assert(!run(engine) && steps.back() == Stage::ConnectTimeout && engine.sleeps == 100 && !engine.submitted);
    engine = {};
    engine.canConfirm = false;
    assert(!run(engine) && steps.back() == Stage::ConfirmTimeout && engine.sleeps == 150);
    engine = {};
    engine.reply = 51;
    assert(!run(engine) && steps.back() == Stage::AccountMismatch);
}
