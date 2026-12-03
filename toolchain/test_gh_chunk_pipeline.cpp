#include "cm_chunk_pipeline.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

using Bytes = std::vector<uint8_t>;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

static constexpr size_t chunkSize = 4096;
static Bytes payload(size_t index) {
    Bytes result(chunkSize);
    for (size_t n = 0; n < result.size(); ++n) result[n] = static_cast<uint8_t>(n + 17 * index);
    return result;
}

// The first wave meets at a barrier. Chunk zero returns after another chunk,
// independent of host scheduling. Wall-clock times are informational only.
struct SyntheticOrigin {
    explicit SyntheticOrigin(size_t width) : firstWave(width) {}
    const size_t firstWave;
    size_t active = 0, peak = 0, completed = 0;
    std::mutex mutex;
    std::condition_variable changed;

    Bytes get(size_t index) {
        {
            std::unique_lock lock(mutex);
            peak = std::max(peak, ++active);
            changed.notify_all();
            if (index < firstWave) changed.wait(lock, [&] { return peak >= firstWave; });
        }
        std::this_thread::sleep_for(8ms);
        Bytes body = payload(index);
        {
            std::unique_lock lock(mutex);
            if (!index && firstWave > 1) changed.wait(lock, [&] { return completed > 0; });
            --active;
            ++completed;
            changed.notify_all();
        }
        return body;
    }
};

static void compareTransfers(ghdl::ChunkPipeline& pool) {
    constexpr size_t count = 24;
    SyntheticOrigin one(1), four(4);
    Bytes sequential, parallel;
    const auto before = Clock::now();
    for (size_t i = 0; i < count; ++i) {
        const auto body = one.get(i);
        sequential.insert(sequential.end(), body.begin(), body.end());
    }
    const auto afterSerial = Clock::now();
    const auto caller = std::this_thread::get_id();
    assert(pool.run(count,
        [&](size_t) {
            assert(std::this_thread::get_id() == caller);
            return chunkSize;
        },
        [&](size_t lane, size_t i, size_t cap, const std::atomic<bool>& stop) {
            assert(lane < 4 && cap == chunkSize && !stop.load());
            assert(std::this_thread::get_id() != caller);
            return four.get(i);
        },
        [&](size_t i, const Bytes& body) {
            assert(std::this_thread::get_id() == caller && i * chunkSize == parallel.size());
            parallel.insert(parallel.end(), body.begin(), body.end());
            return true;
        },
        [&] {
            assert(std::this_thread::get_id() == caller);
            return false;
        }));
    const auto end = Clock::now();
    assert(parallel == sequential && sequential.size() == count * chunkSize);
    assert(one.peak == 1 && four.peak == 4 && four.completed == count);
    const auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
    std::printf("Synthetic %zu x %zu B, 8 ms/request: serial %.1f ms, four workers %.1f ms; "
                "peak concurrent fetches %zu vs %zu, identical ordered output.\n",
                count, chunkSize, ms(afterSerial-before), ms(end-afterSerial), one.peak, four.peak);
}

static void failureAndResume(ghdl::ChunkPipeline& pool) {
    constexpr size_t count = 10;
    std::array<Bytes, count> disk{};
    disk[0] = payload(0);
    disk[4] = payload(4);
    std::array<std::atomic<unsigned>, count> requests{};
    auto prepare = [&](size_t i) { return disk[i].empty() ? chunkSize : 0; };
    auto consume = [&](size_t i, const Bytes& body) {
        assert(disk[i].empty() && body == payload(i));
        disk[i] = body;
        return true;
    };
    const auto keepGoing = [] { return false; };
    bool reject = true;
    auto fetch = [&](size_t, size_t i, size_t, const std::atomic<bool>&) {
        ++requests[i];
        if (reject && i == 2) return Bytes{};
        return payload(i);
    };
    assert(!pool.run(count, prepare, fetch, consume, keepGoing));
    assert(disk[1] == payload(1) && requests[0] == 0 && requests[4] == 0);
    for (size_t i = 2; i < count; ++i) {
        if (i != 4) assert(disk[i].empty());
    }
    for (auto& n : requests) n = 0;
    reject = false;
    assert(pool.run(count, prepare, fetch, consume, keepGoing));
    for (size_t i = 0; i < count; ++i) {
        assert(disk[i] == payload(i));
        assert(requests[i] == (i == 0 || i == 1 || i == 4 ? 0u : 1u));
    }
}

static void cancellation(ghdl::ChunkPipeline& pool) {
    std::atomic<unsigned> entered{0}, exited{0};
    unsigned writes = 0;
    auto fetch = [&](size_t, size_t, size_t, const std::atomic<bool>& stop) {
        ++entered;
        while (!stop.load()) std::this_thread::sleep_for(1ms);
        ++exited;
        return Bytes{};
    };
    const auto prepare = [](size_t) { return size_t{1}; };
    auto write = [&](size_t, const Bytes&) { ++writes; return true; };
    assert(!pool.run(8, prepare, fetch, write, [] { return true; }));
    assert(entered == 0 && writes == 0);
    assert(!pool.run(8, prepare, fetch, write, [&] { return entered.load() >= 4; }));
    assert(entered == 4 && exited == 4 && writes == 0);
}

static void byteBounds(ghdl::ChunkPipeline& pool) {
    const auto keepGoing = [] { return false; };
    size_t retained = 0, peak = 0;
    std::mutex mutex;
    std::condition_variable changed;
    assert(pool.run(8, [](size_t) { return ghdl::kChunkWireLimit; },
        [&](size_t, size_t, size_t cap, const std::atomic<bool>&) {
            std::unique_lock lock(mutex);
            retained += cap;
            peak = std::max(peak, retained);
            assert(retained <= ghdl::kChunkWindowBytes);
            changed.notify_all();
            changed.wait(lock, [&] { return peak == 2 * ghdl::kChunkWireLimit; });
            return Bytes{1};
        },
        [&](size_t, const Bytes&) {
            std::lock_guard lock(mutex);
            retained -= ghdl::kChunkWireLimit;
            return true;
        }, keepGoing));
    assert(retained == 0 && peak == ghdl::kChunkWindowBytes);

    auto noWrites = [](size_t, const Bytes&) -> bool { assert(false); return false; };
    assert(!pool.run(1, [](size_t) { return ghdl::kChunkWireLimit + 1; },
        [](size_t, size_t, size_t, const std::atomic<bool>&) -> Bytes { assert(false); return {}; },
        noWrites, keepGoing));
    assert(!pool.run(1, [](size_t) { return size_t{1}; },
        [](size_t, size_t, size_t, const std::atomic<bool>&) { return Bytes{1,2}; },
        noWrites, keepGoing));
    size_t commits = 0;
    assert(!pool.run(8, [](size_t) { return size_t{1}; },
        [](size_t, size_t, size_t, const std::atomic<bool>&) { return Bytes{1}; },
        [&](size_t i, const Bytes&) { assert(i == 0); ++commits; return false; }, keepGoing));
    assert(commits == 1);
}

static void emptyAndInterrupted(ghdl::ChunkPipeline& pool) {
    const auto keepGoing = [] { return false; };
    auto noWrites = [](size_t, const Bytes&) -> bool { assert(false); return false; };
    auto noFetch = [](size_t, size_t, size_t, const std::atomic<bool>&) -> Bytes { assert(false); return {}; };
    assert(pool.run(0, [](size_t) -> size_t { assert(false); return 0; }, noFetch, noWrites, keepGoing));
    size_t inspected = 0;
    assert(pool.run(8, [&](size_t i) { assert(i == inspected++); return size_t{0}; }, noFetch, noWrites, keepGoing));
    assert(inspected == 8);

    auto prepare = [](size_t) { return size_t{1}; };
    assert(!pool.run(1, prepare, [](size_t, size_t, size_t, const std::atomic<bool>&) -> Bytes {
        throw std::runtime_error("synthetic read failure");
    }, noWrites, keepGoing));
    assert(pool.run(1, prepare, [](size_t, size_t, size_t, const std::atomic<bool>&) { return Bytes{42}; },
                    [](size_t, const Bytes& bytes) { return bytes == Bytes{42}; }, keepGoing));
}

static void exclusiveReservations(ghdl::ChunkPipeline& pool) {
    constexpr size_t largeDecoded = 4, largeResponse = 5;
    constexpr size_t small = 256, large = ghdl::kExceptionalChunkLimit;
    static_assert(ghdl::chunk_reservation(small, ghdl::kChunkWireLimit) == small);
    static_assert(ghdl::chunk_reservation(small, ghdl::kChunkWireLimit + 1) == ghdl::kChunkWireLimit + 1);
    const auto reservation = [](size_t i) {
        if (i == largeDecoded) return ghdl::chunk_reservation(small, large);
        if (i == largeResponse) return ghdl::chunk_reservation(large, small);
        return ghdl::chunk_reservation(small, small);
    };
    const auto keepGoing = [] { return false; };
    size_t outstanding = 0, committed = 0, firstWave = 0, lastWave = 0;
    std::mutex mutex;
    std::condition_variable changed;
    assert(pool.run(10, reservation,
        [&](size_t, size_t i, size_t cap, const std::atomic<bool>&) {
            std::unique_lock lock(mutex);
            ++outstanding; // Includes completed responses until the caller writes them.
            if (i == largeDecoded || i == largeResponse) {
                assert(cap == large && outstanding == 1 && committed == i);
            } else {
                assert(cap == small);
                size_t& wave = i < largeDecoded ? firstWave : lastWave;
                if (i > largeResponse) assert(committed > largeResponse);
                ++wave;
                changed.notify_all();
                changed.wait(lock, [&] { return wave == 4; });
            }
            return Bytes{static_cast<uint8_t>(i)};
        },
        [&](size_t i, const Bytes& body) {
            std::lock_guard lock(mutex);
            assert(committed == i && body == Bytes{static_cast<uint8_t>(i)});
            if (i == largeDecoded || i == largeResponse) assert(outstanding == 1);
            --outstanding;
            ++committed;
            return true;
        }, keepGoing, large));
    assert(committed == 10 && outstanding == 0 && firstWave == 4 && lastWave == 4);

    const auto noFetch = [](size_t, size_t, size_t, const std::atomic<bool>&) -> Bytes { assert(false); return {}; };
    const auto noWrite = [](size_t, const Bytes&) -> bool { assert(false); return false; };
    assert(!pool.run(1, [](size_t) { return large; }, noFetch, noWrite, keepGoing, large - 1));
    assert(!pool.run(1, [](size_t) { return large + 1; }, noFetch, noWrite, keepGoing, large + 1));
}

int main() {
    ghdl::ChunkPipeline pool;
    compareTransfers(pool);
    failureAndResume(pool);
    cancellation(pool);
    byteBounds(pool);
    emptyAndInterrupted(pool);
    exclusiveReservations(pool);
}
