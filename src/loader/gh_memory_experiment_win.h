// Windows file and virtual-memory operations used by the Xbox tool and CI.
#pragma once
#include "gh_memory_experiment.h"
#include <windows.h>
#include <bcrypt.h>
#include <utility>

namespace ghmemexp {
class ConsoleStorage {
    std::wstring directory;
    uint8_t* arena = nullptr;
    HANDLE file = INVALID_HANDLE_VALUE;
    uint64_t cursor = 0;

    bool Seek(uint64_t offset)
    {
        if (offset == cursor) return true;
        LARGE_INTEGER position{};
        position.QuadPart = static_cast<LONGLONG>(offset);
        if (!SetFilePointerEx(file, position, nullptr, FILE_BEGIN)) return false;
        cursor = offset;
        return true;
    }
public:
    explicit ConsoleStorage(std::wstring root) : directory(std::move(root))
    {
        if (!directory.empty() && directory.back() != L'\\') directory.push_back(L'\\');
    }
    ConsoleStorage(const ConsoleStorage&) = delete;
    ConsoleStorage& operator=(const ConsoleStorage&) = delete;
    ~ConsoleStorage()
    {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        if (arena) VirtualFree(arena, 0, MEM_RELEASE);
    }

    State CheckSpace(uint64_t remaining) const
    {
        ULARGE_INTEGER available{};
        if (!GetDiskFreeSpaceExW(directory.c_str(), &available, nullptr, nullptr)) return State::Storage;
        return available.QuadPart < remaining + StorageReserve ? State::Space : State::Writing;
    }

    State Open(uint64_t bytes)
    {
        const State space = CheckSpace(BackingLimit(bytes));
        if (space != State::Writing) return space;
        arena = static_cast<uint8_t*>(VirtualAlloc(nullptr, static_cast<SIZE_T>(bytes), MEM_RESERVE, PAGE_READWRITE));
        if (!arena) return State::Memory;
        uint64_t nonce{};
        if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&nonce), sizeof(nonce), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
            return State::Storage;
        const auto path = directory + L"NexiaMemoryProbe-" + std::to_wstring(nonce) + L".tmp";
        file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        return file == INVALID_HANDLE_VALUE ? State::Storage : State::Writing;
    }
    uint8_t* Commit(uint64_t offset, size_t count)
    {
        return static_cast<uint8_t*>(VirtualAlloc(arena + offset, count, MEM_COMMIT, PAGE_READWRITE));
    }
    bool Decommit(uint64_t offset, size_t count) { return !!VirtualFree(arena + offset, count, MEM_DECOMMIT); }
    bool Write(uint64_t offset, std::span<const uint8_t> data)
    {
        DWORD written{};
        if (!Seek(offset) || !WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) ||
            written != data.size()) return false;
        cursor += written;
        return true;
    }
    bool Read(uint64_t offset, std::span<uint8_t> data)
    {
        DWORD read{};
        if (!Seek(offset) || !ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr) ||
            read != data.size()) return false;
        cursor += read;
        return true;
    }
    bool Flush() { return !!FlushFileBuffers(file); }
};

} // namespace ghmemexp
