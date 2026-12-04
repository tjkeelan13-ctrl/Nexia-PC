// Extra bytes belonging to the synthetic main HWND. Win32 indexes these by
// byte offset; the LONG and LONG_PTR APIs have different widths on x64.
#pragma once
#include <windows.h>
#include <cstring>
#include <mutex>
#include <vector>

namespace ghwincreate {
class MainExtra {
    std::mutex mutex;
    std::vector<BYTE> bytes;
    bool destroying = false;
public:
    bool Begin(int count)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (count <= 0 || count > 65536) {
            SetLastError(ERROR_INVALID_PARAMETER);
            return false;
        }
        if (!bytes.empty()) {
            SetLastError(ERROR_ALREADY_EXISTS);
            return false;
        }
        bytes.assign(static_cast<size_t>(count), 0);
        return true;
    }

    bool Alive()
    {
        std::lock_guard<std::mutex> lock(mutex);
        return !destroying && !bytes.empty();
    }

    template<class T>
    T Access(int index, const T* replacement = nullptr)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (bytes.empty()) return 0; // Legacy windows have no reserved slots.
        if (index < 0 || static_cast<size_t>(index) + sizeof(T) > bytes.size()) {
            SetLastError(ERROR_INVALID_INDEX);
            return 0;
        }
        T old;
        std::memcpy(&old, bytes.data() + index, sizeof(old));
        if (replacement) std::memcpy(bytes.data() + index, replacement, sizeof(old));
        return old;
    }

    bool BeginDestroy()
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (destroying || bytes.empty()) return false;
        destroying = true;
        return true;
    }

    void Clear()
    {
        std::lock_guard<std::mutex> lock(mutex);
        bytes.clear();
        destroying = false;
    }
};

// Fetch the current procedure for each message: the class can subclass the
// window during WM_NCCREATE. Never hold the storage or class lock in guest code.
template<class CreateStruct, class Send>
bool NotifyCreate(CreateStruct& cs, const Send& send)
{
    const auto lp = reinterpret_cast<LPARAM>(&cs);
    if (!send(WM_NCCREATE, lp)) {
        send(WM_NCDESTROY, 0);
        return false;
    }
    if (send(WM_CREATE, lp) == -1) {
        send(WM_DESTROY, 0);
        send(WM_NCDESTROY, 0);
        return false;
    }
    return true;
}
} // namespace ghwincreate
