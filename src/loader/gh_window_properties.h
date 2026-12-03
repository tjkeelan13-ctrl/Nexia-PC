// Win32 property list for the guest's synthetic main HWND.
#pragma once
#include <windows.h>
#include <algorithm>
#include <utility>
#include <mutex>
#include <string>
#include <type_traits>
#include <vector>

namespace ghwndprops {

enum class Operation { Set, Get, Remove };

template<class Char, size_t N>
static size_t CopyKey(const Char* source, Char (&out)[N]) noexcept
{
    // A guest can retire its window storage during shutdown. Keep reads from
    // guest addresses outside the property lock, inside a bounded SEH leaf.
    __try {
        for (size_t n = 0; n < N; ++n) {
            if (!(out[n] = source[n])) return n;
        }
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ||
                GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {}
    return 0;
}

struct Key {
    UINT_PTR atom = 0;
    std::wstring name;

    template<class Char>
    bool Read(const Char* key)
    {
        if (!key) return false;
        const UINT_PTR value = reinterpret_cast<UINT_PTR>(key);
        if (value <= 0xffff) {
            if (value >= 0xc000) {
                // Win32 allows setting by a registered global string atom then
                // reading by name. The runtime may omit the global atom export.
                using Fn = UINT (WINAPI*)(ATOM, LPWSTR, int);
                static const auto get = reinterpret_cast<Fn>(GetProcAddress(
                    GetModuleHandleW(L"kernel32.dll"), "GlobalGetAtomNameW"));
                wchar_t buf[256]{};
                const UINT n = get ? get(static_cast<ATOM>(value), buf, 256) : 0;
                if (n) { name.assign(buf, n); return true; }
            }
            atom = value;
            return true;
        }
        if constexpr (std::is_same_v<Char, wchar_t>) {
            wchar_t buf[256];
            const size_t n = CopyKey(key, buf);
            if (!n) return false;
            name.assign(buf, n);
        } else {
            char source[1021];
            const size_t n = CopyKey(key, source);
            if (!n) return false;
            wchar_t buf[255];
            const int count = MultiByteToWideChar(CP_ACP, 0, source, static_cast<int>(n), buf, 255);
            if (!count) return false;
            name.assign(buf, count);
        }
        return true;
    }

    bool Matches(const Key& other) const
    {
        if (atom || other.atom) return atom == other.atom;
        return CompareStringOrdinal(name.c_str(), static_cast<int>(name.size()), other.name.c_str(),
                                    static_cast<int>(other.name.size()), TRUE) == CSTR_EQUAL;
    }
};

class Store {
    struct Property { Key key; HANDLE value; };
    std::mutex lock;
    std::vector<Property> properties;
public:
    template<class Char>
    HANDLE Apply(Operation op, const Char* name, HANDLE value = nullptr)
    {
        Key key;
        if (!key.Read(name)) { SetLastError(ERROR_INVALID_PARAMETER); return nullptr; }
        std::lock_guard<std::mutex> guard(lock);
        auto it = std::find_if(properties.begin(), properties.end(),
                               [&](const Property& property) { return property.key.Matches(key); });
        if (op == Operation::Set) {
            if (it != properties.end()) it->value = value;
            else {
                if (properties.size() >= 256) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return nullptr; }
                properties.push_back({std::move(key), value});
            }
            return reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(TRUE));
        }
        if (it == properties.end()) return nullptr;
        const HANDLE result = it->value;
        if (op == Operation::Remove) properties.erase(it);
        return result;
    }

    void Clear()
    {
        std::lock_guard<std::mutex> guard(lock);
        properties.clear();
    }
};

// Preserve normal USER32 behavior for HWNDs owned by the OS. The compact Xbox
// USER32 may lack a desktop export, so resolve it lazily instead of adding IAT dependencies.
template<class Char, HWND const& mainWindow, Store& store>
struct Beds {
    static BOOL WINAPI Set(HWND h, const Char* key, HANDLE value)
    {
        if (h == mainWindow) return store.Apply(Operation::Set, key, value) != nullptr;
        static const auto real = reinterpret_cast<decltype(&Set)>(GetProcAddress(GetModuleHandleW(L"user32.dll"),
            std::is_same_v<Char, wchar_t> ? "SetPropW" : "SetPropA"));
        return real ? real(h, key, value) : FALSE;
    }
    template<Operation Op>
    static HANDLE WINAPI Read(HWND h, const Char* key)
    {
        if (h == mainWindow) return store.Apply(Op, key);
        constexpr bool get = Op == Operation::Get;
        static const auto real = reinterpret_cast<HANDLE (WINAPI*)(HWND, const Char*)>(GetProcAddress(
            GetModuleHandleW(L"user32.dll"), std::is_same_v<Char, wchar_t> ? (get ? "GetPropW" : "RemovePropW")
                                                                          : (get ? "GetPropA" : "RemovePropA")));
        return real ? real(h, key) : nullptr;
    }
};

} // namespace ghwndprops
