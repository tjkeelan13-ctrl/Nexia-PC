// Build with the x64 MSVC developer prompt from the repo root.
// cl /nologo /std:c++20 /EHsc /MT /O1 /I src/loader tests/x86/test_native_dispatch.cpp
#define NOMINMAX
#include <windows.h>
#include "x86/jit/gh_jit_stubs.h"
#include "x86/gh_x86_win.h"
#include <cassert>
#include <cstdio>

// A synthetic Machine with a bounded byte array and local functions. No guest program is loaded.
int main()
{
    ghx86::Machine machine;
    auto reason = ghx86::Machine::CallFailure::PointerWidth;
    assert(!machine.dispatch_hostcall(&reason) && reason == ghx86::Machine::CallFailure::Frame);
    machine.thunks.emplace_back();
    assert(!machine.dispatch_hostcall(&reason) && reason == ghx86::Machine::CallFailure::MissingImport);
    auto& slot = machine.thunks.back();
    ghx86::HostFn api;
    api.name = "LocalTest";
    api.dll = "fixture";
    api.invoke = [](ghx86::Machine&, const uint32_t*) -> uint64_t { return 1ull << 32; };
    api.returns_pointer = true;
    slot.fn = &api;
    uint32_t frame[2] = {0, 0};
    machine.cpu.mem_base = reinterpret_cast<uintptr_t>(frame);
    machine.cpu.mem_limit = sizeof(frame);
    machine.cpu.mem_low = 0;
    machine.cpu.gpr[ghx86::REG_ESP] = 4;
    assert(!machine.dispatch_hostcall(&reason) && reason == ghx86::Machine::CallFailure::Frame);
    machine.cpu.gpr[ghx86::REG_ESP] = 0;
    assert(!machine.dispatch_hostcall(&reason) && reason == ghx86::Machine::CallFailure::PointerWidth);
    api.returns_pointer = false;
    assert(machine.dispatch_hostcall(&reason));
    puts("native dispatch classifications passed");
}
