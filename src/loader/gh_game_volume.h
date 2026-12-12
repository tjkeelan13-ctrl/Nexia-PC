// The DirectSound and native x86 waveOut bridges share one process-lifetime
// mastering voice. Its gain multiplies every source after the guest's own mix.
#pragma once
#include <algorithm>
#include <mutex>

namespace ghds {
template<class Voice>
class GameVolume {
public:
    int Percent() const {
        std::lock_guard lock(mutex_);
        return percent_;
    }
    bool Set(int percent) {
        std::lock_guard lock(mutex_);
        percent = std::clamp(percent, 0, 100);
        if (master_ && master_->SetVolume(percent / 100.0f) < 0) return false;
        percent_ = percent;
        return true;
    }
    void Attach(Voice& master) {
        std::lock_guard lock(mutex_);
        master_ = &master;
        // A new XAudio2 master starts at unity. A selection made before
        // the game opens its audio device takes effect before any voice plays.
        if (percent_ != 100 && master_->SetVolume(percent_ / 100.0f) < 0)
            percent_ = 100;
    }

private:
    mutable std::mutex mutex_;
    Voice* master_ = nullptr;
    int percent_ = 100;
};
} // namespace ghds
