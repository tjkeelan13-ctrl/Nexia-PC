// Build with the x64 MSVC developer prompt from the repo root.
// cl /nologo /std:c++20 /EHsc /MT /O1 /I src/loader tests/x86/test_native_dispatch.cpp
#define NOMINMAX
#include <windows.h>
#include "x86/jit/gh_jit_stubs.h"
#include "x86/gh_x86_win.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>

// Walk the actual linker outputs with the same PE/export lookup used by a guest.
static std::vector<uint8_t> MapCrtDll(ghx86::Machine::GuestDll& dll, const std::filesystem::path& path)
{
    std::vector<uint8_t> file;
    std::string error;
    assert(ghx86::Machine::read_file(path.wstring(), file));
    assert(ghx86::pe32_parse(file.data(), file.size(), dll.info, error));
    dll.name = path.filename().string();
    dll.base = dll.info.image_base;
    std::vector<uint8_t> image(dll.info.image_size);
    assert(ghx86::pe32_map_into(file.data(), file.size(), dll.info, image.data(), error));
    assert(ghx86::pe32_exports(image.data(), dll.info, dll.exports, error));
    return image;
}

static bool CheckPackagedCrt(const std::filesystem::path& directory, const std::filesystem::path& contract)
{
    ghx86::Machine machine;
    auto& runtime = machine.dlls.emplace_back();
    auto image = MapCrtDll(runtime, directory / "ucrtbase.dll");
    std::ifstream source(contract);
    assert(source.is_open());
    ghx86::Machine::GuestDll* api = nullptr;
    size_t resolved = 0, missing = 0;
    for (std::string line; std::getline(source, line);) {
        line = line.substr(0, line.find('#'));
        const auto begin = line.find_first_not_of(" \r\t");
        if (begin == line.npos) continue;
        line = line.substr(begin, line.find_last_not_of(" \r\t") - begin + 1);
        if (line.front() == '[') {
            assert(line.back() == ']');
            api = &machine.dlls.emplace_back();
            auto bytes = MapCrtDll(*api, directory / line.substr(1, line.size() - 2));
            std::vector<ghx86::Pe32Import> imports;
            std::string error;
            assert(ghx86::pe32_imports(bytes.data(), api->info, imports, error));
            // Forwarders have to bring in the shared CRT before any export is called.
            assert(std::any_of(imports.begin(), imports.end(), [](const auto& imp) {
                return imp.dll == "ucrtbase.dll" && imp.name == "_gh_ucrt_anchor";
            }));
            continue;
        }
        assert(api);
        const auto name = line.substr(0, line.find('='));
        const uint32_t expected = machine.export_addr(runtime, name, 0);
        if (expected && machine.export_addr(*api, name, 0) == expected) ++resolved;
        else {
            if (!missing) std::fprintf(stderr, "First unresolved packaged export: %s!%s\n", api->name.c_str(), name.c_str());
            ++missing;
        }
    }
    std::printf("Packaged x86 CRT exports: %zu resolved, %zu missing\n", resolved, missing);
    if (!resolved || missing) return false;

    // Execute the packaged strlen reached through vcruntime140, with a 32-bit
    // pointer and stack in the interpreter. The input and code are source-built.
    auto* vcruntime = machine.dll_by_name("vcruntime140.dll");
    assert(vcruntime);
    const uint32_t stringOffset = runtime.info.image_size, size = stringOffset + 4096;
    image.resize(size);
    std::memcpy(image.data() + stringOffset, "GoldSrc", 8);
    auto& cpu = machine.cpu;
    cpu.mem_base = reinterpret_cast<uintptr_t>(image.data()) - runtime.base;
    cpu.mem_low = runtime.base;
    cpu.mem_limit = runtime.base + size;
    const uint32_t arg = runtime.base + stringOffset, stackTop = runtime.base + size - 16;
    std::memcpy(image.data() + size - 16, &arg, sizeof arg);
    assert(cpu.call_guest(machine.export_addr(*vcruntime, "strlen", 0), stackTop));
    assert(cpu.run(10000) == ghx86::Status::Halt && cpu.gpr[ghx86::REG_EAX] == 7);
    return true;
}

// A synthetic Machine with a bounded byte array and local functions. No guest program is loaded.
int wmain(int argc, wchar_t** argv)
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
    if (argc > 1 && (argc != 3 || !CheckPackagedCrt(argv[1], argv[2]))) return 1;
    puts("native dispatch classifications and guest ordinal resolution passed");
}
