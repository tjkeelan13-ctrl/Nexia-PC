#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace ghdl {

inline constexpr size_t kChunkLaneCount = 4;
inline constexpr size_t kChunkWireLimit = 8u << 20;
inline constexpr size_t kChunkWindowBytes = 16u << 20;
inline constexpr size_t kExceptionalChunkLimit = 64u << 20;

inline constexpr size_t chunk_reservation(size_t wire, size_t raw) {
    return raw > kChunkWireLimit && raw > wire ? raw : wire;
}

// Only Fetch runs on a worker. File inspection, cancellation callbacks, validation,
// and writes all stay on the owning thread. A finished worker keeps its result in
// its lane until all earlier offsets have committed; completed work counts against
// the same reservation as an in-flight request.
class ChunkPipeline {
    using Body = std::vector<uint8_t>;
    enum class State { idle, queued, fetching, ready };
    struct Lane {
        std::thread thread;
        State state = State::idle;
        std::function<Body()> job;
        Body body;
        size_t index = 0;
        size_t cap = 0;
    };

    std::array<Lane,kChunkLaneCount> lanes_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::atomic<bool> stop_{false};
    bool shutdown_ = false;

    void worker(Lane& lane) {
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            changed_.wait(lock, [&] { return shutdown_ || lane.state == State::queued; });
            if (shutdown_) return;
            auto job = std::move(lane.job);
            lane.state = State::fetching;
            lock.unlock();
            Body body;
            try {
                if (!stop_.load()) body = job();
            } catch (...) {
                // A failed request never supplies data for an output write.
            }
            job = {};
            lock.lock();
            lane.body = std::move(body);
            lane.state = State::ready;
            changed_.notify_all();
        }
    }

    void submit(size_t id, size_t index, size_t cap, std::function<Body()> job) {
        Lane& lane = lanes_[id];
        std::lock_guard<std::mutex> lock(mutex_);
        if (!lane.thread.joinable()) lane.thread = std::thread(&ChunkPipeline::worker, this, std::ref(lane));
        lane.index = index;
        lane.cap = cap;
        lane.job = std::move(job);
        lane.state = State::queued;
        changed_.notify_all();
    }

    template<class Poll>
    void discardPending(Poll& poll) {
        stop_.store(true);
        std::unique_lock<std::mutex> lock(mutex_);
        auto drained = [&] {
            for (const auto& lane : lanes_)
                if (lane.state == State::queued || lane.state == State::fetching) return false;
            return true;
        };
        while (!changed_.wait_for(lock, std::chrono::milliseconds(40), drained)) {
            lock.unlock();
            try { poll(); } catch (...) {}
            lock.lock();
        }
        for (auto& lane : lanes_) {
            Body().swap(lane.body);
            lane.state = State::idle;
        }
    }

public:
    ChunkPipeline() = default;
    ChunkPipeline(const ChunkPipeline&) = delete;
    ChunkPipeline& operator=(const ChunkPipeline&) = delete;
    ~ChunkPipeline() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            shutdown_ = true;
            changed_.notify_all();
        }
        for (auto& lane : lanes_)
            if (lane.thread.joinable()) lane.thread.join();
    }

    // Prepare returns zero for an extent already verified on disk. Fetch must
    // enforce cap while reading and observe stop before retries. The pool drains
    // every outstanding call before returning, including after an error.
    template<class Prepare, class Fetch, class Consume, class Cancel>
    bool run(size_t count, Prepare prepare, Fetch fetch, Consume consume, Cancel cancel,
             size_t maxReservation = kChunkWireLimit) {
        stop_.store(false);
        bool exclusive = false;
        size_t next = 0, head = 0, pending = 0, reserved = 0, nextCap = 0;
        try {
            while (next < count || pending) {
                while (next < count && pending < lanes_.size()) {
                    if (cancel()) { discardPending(cancel); return false; }
                    if (!nextCap) nextCap = prepare(next);
                    if (!nextCap) { ++next; continue; }
                    if (nextCap > maxReservation || nextCap > kExceptionalChunkLimit) {
                        discardPending(cancel);
                        return false;
                    }
                    // A large raw or compressed chunk gets the whole pipeline to
                    // itself: drain normal lanes before it, and drain it before
                    // submitting any further request.
                    if (pending && (exclusive || nextCap > kChunkWireLimit ||
                                    nextCap > kChunkWindowBytes - reserved)) break;
                    exclusive = nextCap > kChunkWireLimit;
                    const size_t laneId = (head + pending) % lanes_.size();
                    const size_t index = next++, cap = nextCap;
                    submit(laneId, index, cap, [&, laneId, index, cap] { return fetch(laneId, index, cap, stop_); });
                    reserved += cap;
                    ++pending;
                    nextCap = 0;
                }
                if (cancel()) { discardPending(cancel); return false; }
                if (!pending) continue;
                Lane& lane = lanes_[head];
                std::unique_lock<std::mutex> lock(mutex_);
                if (!changed_.wait_for(lock, std::chrono::milliseconds(40), [&] { return lane.state == State::ready; }))
                    continue;
                Body body = std::move(lane.body);
                const size_t index = lane.index, cap = lane.cap;
                lane.state = State::idle;
                lock.unlock();
                if (cancel() || body.empty() || body.size() > cap || !consume(index, body)) {
                    discardPending(cancel);
                    return false;
                }
                reserved -= cap;
                --pending;
                if (!pending) exclusive = false;
                head = (head + 1) % lanes_.size();
            }
            return true;
        } catch (...) {
            discardPending(cancel);
            return false;
        }
    }
};

} // namespace ghdl
