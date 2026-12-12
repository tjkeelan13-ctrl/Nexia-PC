// Shared dashboard / in-game notification timeline. Events consist exclusively
// of local outcome codes; producers never pass paths or provider text to the UI.
#pragma once
#include <array>
#include <cstdint>
#include <mutex>

namespace ghconsole {
enum class Event { None, Connected, Downloaded, Repaired, Saved };
constexpr const wchar_t* Message(Event event) {
    switch (event) {
    case Event::Connected: return L"Controller connected";
    case Event::Downloaded: return L"Download complete";
    case Event::Repaired: return L"File verification complete";
    case Event::Saved: return L"Save backup created";
    default: return L"";
    }
}
class Notices {
    struct Slot { Event event{}; uint64_t until{}; };
    std::array<Slot, 5> queue_{};
    size_t head_{}, count_{};
    std::mutex mutex_;
    void Expire(uint64_t now) {
        while (count_ && now >= queue_[head_].until) {
            head_ = (head_+1) % queue_.size();
            --count_;
        }
    }
public:
    void Post(Event event, uint64_t now) {
        std::lock_guard lock(mutex_);
        Expire(now);
        if (event == Event::None || count_ == queue_.size()) return;
        // Do not let a flapping controller crowd out successful transfers.
        if (event == Event::Connected)
            for (size_t i=0; i<count_; ++i)
                if (queue_[(head_+i)%queue_.size()].event == event) return;
        const auto index = (head_+count_)%queue_.size();
        const auto start = count_ ? queue_[(index+queue_.size()-1)%queue_.size()].until : now;
        queue_[index] = {event, start+3200};
        ++count_;
    }
    Event Current(uint64_t now) {
        std::lock_guard lock(mutex_);
        Expire(now);
        return count_ ? queue_[head_].event : Event::None;
    }
};

// Only the transfer's consumer thread calls this, after committing progress
// and releasing the progress mutex. The bounded chunk queue applies back
// pressure to its CDN producers. No debt survives a return to smooth frames.
class Pacer {
    uint64_t previous_{}, remainder_{};
public:
    unsigned Delay(uint64_t bytes, bool pressure) {
        const auto delta = bytes > previous_ ? bytes - previous_ : 0;
        previous_ = bytes;
        if (!pressure || !bytes) { remainder_ = 0; return 0; }
        constexpr uint64_t step = 256*1024;
        // 8 ms per 256 KiB confirmed, at most 48 ms even for a large
        // pre-existing file. Tiny files accumulate instead of each sleeping.
        const auto total = remainder_ + (delta > 6*step ? 6*step : delta);
        remainder_ = total % step;
        return unsigned(total / step) * 8;
    }
};
}
