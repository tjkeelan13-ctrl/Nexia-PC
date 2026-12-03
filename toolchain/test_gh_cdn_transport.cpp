#include "cm_cdn_transport.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using Bytes = std::vector<uint8_t>;

struct MockTransport {
    using Handle = int;
    enum class Fail { None, Open, Connect, Get };
    Fail fail = Fail::None;
    Handle next = 1, session = 0, connection = 0;
    int opens = 0, connects = 0, requests = 0;
    std::wstring activeHost;

    Handle openSession() {
        assert(!session && !connection);
        ++opens;
        if (fail == Fail::Open) return 0;
        return session = next++;
    }

    Handle connect(Handle parent, const std::wstring& host) {
        assert(session && parent == session && !connection);
        ++connects;
        if (fail == Fail::Connect) return 0;
        activeHost = host;
        return connection = next++;
    }

    Bytes get(Handle handle, const std::wstring& path) {
        assert(connection && handle == connection);
        ++requests;
        if (fail == Fail::Get) return {};
        const std::wstring payload = activeHost + path;
        return Bytes(payload.begin(), payload.end());
    }

    void close(Handle handle) {
        assert(handle);
        if (handle == connection) {
            connection = 0;
            activeHost.clear();
        } else {
            assert(handle == session && !connection);
            session = 0;
        }
    }
};

using Client = ghdl::CdnConnection<MockTransport>;

static void exerciseSizedChunk() {
    Bytes source(1024 * 1024);
    for (size_t i = 0; i < source.size(); ++i) source[i] = static_cast<uint8_t>(i / 11);
    for (size_t fragment : {size_t(997), source.size()}) {
        size_t offset = 0, calls = 0;
        std::vector<uint8_t*> targets;
        std::vector<size_t> offsets;
        auto read = [&](uint8_t* dest, size_t capacity) -> ptrdiff_t {
            ++calls;
            size_t count = std::min({fragment, capacity, source.size() - offset});
            if (count) {
                targets.push_back(dest);
                offsets.push_back(offset);
                std::memcpy(dest, source.data() + offset, count);
                offset += count;
            }
            return static_cast<ptrdiff_t>(count);
        };
        auto body = ghdl::read_sized_chunk(source.size(), 2 * source.size(), read);
        assert(body == source);
        for (size_t n = 0; n < targets.size(); ++n)
            assert(targets[n] == body.data() + offsets[n]);
        if (fragment == source.size()) {
            assert(calls == 17);
            std::printf("1 MiB scripted response: %zu reads including EOF, all payload reads "
                        "targeted final storage. Original 16 KiB loop required 65 reads.\n", calls);
        }
    }

    size_t calls = 0;
    const auto eof = [&](uint8_t*, size_t) { ++calls; return 0; };
    assert(ghdl::read_sized_chunk(0, 1, eof).empty());
    assert(ghdl::read_sized_chunk(2, 1, eof).empty());
    assert(calls == 0);
    assert(ghdl::read_sized_chunk(1, 1, eof).empty() && calls == 1);
    // Error, early EOF, or a read reporting more than requested after one byte.
    for (int next : {-1, 0, 2}) {
        calls = 0;
        auto read = [&](uint8_t*, size_t) { return ++calls == 1 ? 1 : next; };
        assert(ghdl::read_sized_chunk(2, 2, read).empty() && calls == 2);
    }
    // Reject trailing bytes and cancellation at the final EOF check.
    for (int next : {1, -1}) {
        calls = 0;
        auto read = [&](uint8_t*, size_t) { return ++calls == 1 ? 1 : next; };
        assert(ghdl::read_sized_chunk(1, 1, read).empty() && calls == 2);
    }
}

static void exerciseTransfers() {
    constexpr int chunks = 32;
    MockTransport reused, fresh;
    {
        Client acquisition(reused);
        for (int i = 0; i < chunks; ++i) {
            Client singleRequest(fresh);
            const std::wstring path = L"/chunk/" + std::to_wstring(i);
            const Bytes body = acquisition.get(L"A", path);
            assert(!body.empty() && body == singleRequest.get(L"A", path));
        }
        assert(reused.session && reused.connection);
    }
    assert(!reused.session && !fresh.session);
    assert(reused.opens == 1 && reused.connects == 1 && reused.requests == chunks);
    assert(fresh.opens == chunks && fresh.connects == chunks && fresh.requests == chunks);

    // Deterministic latency illustration. The handle counts above are measured.
    // The 40 ms connection setup and 10 ms GET costs below are model inputs.
    const auto modeledMs = [](const MockTransport& m) { return m.connects * 40 + m.requests * 10; };
    std::printf("32 synthetic GETs: fresh %d connections, reused %d. "
                "At 40 ms/setup + 10 ms/GET: %d ms vs %d ms modeled.\n",
                fresh.connects, reused.connects, modeledMs(fresh), modeledMs(reused));
}

static void exerciseHostSwitch() {
    MockTransport mock;
    {
        Client client(mock);
        assert(client.get(L"A", L"1") == Bytes({'A', '1'}));
        assert(client.get(L"B", L"1") == Bytes({'B', '1'}));
        assert(client.get(L"B", L"2") == Bytes({'B', '2'}));
        assert(client.get(L"A", L"3") == Bytes({'A', '3'}));
        assert(mock.opens == 1 && mock.connects == 3 && mock.requests == 4);
    }
    assert(!mock.connection && !mock.session);
}

static void exerciseFailures() {
    for (auto fault : {MockTransport::Fail::Open, MockTransport::Fail::Connect, MockTransport::Fail::Get}) {
        MockTransport mock;
        mock.fail = fault;
        {
            Client client(mock);
            assert(client.get(L"A", L"1").empty());
            assert(!mock.connection && !mock.session);
            mock.fail = MockTransport::Fail::None;
            assert(client.get(L"A", L"1") == Bytes({'A', '1'}));
            assert(mock.opens == 2);
            mock.fail = MockTransport::Fail::Get;
            assert(client.get(L"A", L"2").empty());
            assert(!mock.connection && !mock.session);
            mock.fail = MockTransport::Fail::None;
            assert(client.get(L"B", L"2") == Bytes({'B', '2'}));
            assert(mock.opens == 3);
        }
        assert(!mock.connection && !mock.session);
    }
}

static void exerciseRetryPolicy() {
    const std::vector<std::string> hosts = {"", "A", "B", "C", "D", "E"};
    std::vector<std::string> attempts;
    MockTransport mock;
    Client client(mock);
    auto fetch = [&](const std::string& host) {
        attempts.push_back(host);
        return client.get(std::wstring(host.begin(), host.end()), L"1");
    };
    const auto keepGoing = [] { return false; };
    mock.fail = MockTransport::Fail::Get;
    assert(ghdl::cdn_get_with_retry(hosts, fetch, keepGoing).empty());
    assert((attempts == std::vector<std::string>{"A", "A", "B", "B", "C", "C", "D", "D"}));
    assert(!mock.connection && !mock.session);

    attempts.clear();
    assert(ghdl::cdn_get_with_retry(hosts, fetch, [] { return true; }).empty());
    assert(attempts.empty());
    assert(ghdl::cdn_get_with_retry(hosts, fetch, [&] { return attempts.size() == 1; }).empty());
    assert((attempts == std::vector<std::string>{"A"}));

    attempts.clear();
    auto fallback = [&](const std::string& host) {
        if (host == "B") mock.fail = MockTransport::Fail::None;
        return fetch(host);
    };
    assert(ghdl::cdn_get_with_retry(hosts, fallback, keepGoing) == Bytes({'B', '1'}));
    assert((attempts == std::vector<std::string>{"A", "A", "B"}));

    attempts.clear();
    assert(ghdl::cdn_get_with_retry(hosts, fetch, keepGoing, 2) == Bytes({'B', '1'}));
    assert((attempts == std::vector<std::string>{"B"}));
    attempts.clear();
    auto wrap = [&](const std::string& host) {
        mock.fail = host == "A" ? MockTransport::Fail::None : MockTransport::Fail::Get;
        return fetch(host);
    };
    assert(ghdl::cdn_get_with_retry(hosts, wrap, keepGoing, 4) == Bytes({'A', '1'}));
    assert((attempts == std::vector<std::string>{"D", "D", "E", "E", "A"}));
}

int main() {
    exerciseSizedChunk();
    exerciseTransfers();
    exerciseHostSwitch();
    exerciseFailures();
    exerciseRetryPolicy();
}
