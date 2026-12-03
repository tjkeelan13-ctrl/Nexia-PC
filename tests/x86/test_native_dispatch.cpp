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
    auto& library = machine.dlls.emplace_back();
    library.name = "fixture.dll";
    library.base = 0x10000;
    library.exports.push_back({"", 0x2410, 42, ""});
    library.exports.push_back({"_Fixture", 0x3700, 43, ""});
    ghx86::Pe32Import dependency{};
    dependency.ordinal = 42;
    assert(machine.resolve_for_module("fixture.dll", "#42", dependency) == 0x12410);
    dependency.name = "_Fixture";
    assert(machine.resolve_for_module("fixture.dll", "Fixture", dependency) == 0x13700);
    auto& forwarder = machine.dlls.emplace_back();
    forwarder.exports.push_back({"Ordinal", 0, 15, "FIXTURE.#42"});
    forwarder.exports.push_back({"Named", 0, 16, "FIXTURE._Fixture"});
    forwarder.exports.push_back({"Missing", 0, 17, "FIXTURE.#99"});
    forwarder.exports.push_back({"Bad", 0, 18, "FIXTURE.#65536"});
    forwarder.exports.push_back({"Mixed", 0, 19, "FIXTURE.#42a"});
    assert(machine.export_addr(forwarder, "Ordinal", 0) == 0x12410);
    assert(machine.export_addr(forwarder, "Named", 0) == 0x13700);
    assert(machine.export_addr(forwarder, "Missing", 0) == 0);
    assert(machine.export_addr(forwarder, "Bad", 0) == 0);
    assert(machine.export_addr(forwarder, "Mixed", 0) == 0);
    puts("native dispatch classifications and guest ordinal resolution passed");
}
