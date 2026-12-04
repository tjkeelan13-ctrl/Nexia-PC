#pragma once
#if !defined(_M_X64) && !defined(__x86_64__)
#error Build the routing fixture for Windows x64.
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define NOGDI
#include <windows.h>
#include <cstring>

using Create = void* (WINAPI*)(void*);
using MakeCurrent = BOOL (WINAPI*)(void*, void*);
using Destroy = BOOL (WINAPI*)(void*);
using Version = const unsigned char* (WINAPI*)(unsigned);
using Extension = unsigned (WINAPI*)();
using Resolve = FARPROC (WINAPI*)(const char*);
using Begin = BOOL (WINAPI*)(HMODULE, void*);
using End = BOOL (WINAPI*)();
inline constexpr unsigned glVersion = 0x1f02;
inline constexpr char extName[] = "glFixtureScalarNexia";

template <typename T> T symbol(HMODULE module, const char* name) {
    return module ? reinterpret_cast<T>(GetProcAddress(module, name)) : nullptr;
}
