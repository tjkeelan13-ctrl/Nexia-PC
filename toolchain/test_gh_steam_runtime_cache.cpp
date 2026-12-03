// Source-built Windows fixture. Runtime input consists solely of test strings.
#define NOMINMAX
#include "gh_steam_runtime_cache.h"
#include <cassert>

int wmain(int argc, wchar_t** argv) {
    using ghsteamrt::Failure;
    assert(argc >= 2);
    const std::wstring root = std::wstring(argv[1]) + L"\\";
    const auto cache = root + L"runtime\\";
    const auto previous = root + L"packages\\steam-runtime\\1.0.2.0\\";
    assert(ghrepo::MakeDirs(previous));

    const std::string valid = "sample";
    const auto hash = ghrepo::Sha256Hex(valid.data(), valid.size());
    ghsteamrt::Member files[]{
        {"fixture-one.dll", 0, 6, 6, hash.c_str()},
        {"fixture-two.dll", 6, 6, 6, hash.c_str()},
        {"fixture-three.dll", 12, 6, 6, hash.c_str()}
    };
    assert(ghrepo::WriteFileAtomic(previous + L"fixture-one.dll", valid));
    assert(SetFileAttributesW((previous + L"fixture-one.dll").c_str(), FILE_ATTRIBUTE_READONLY));
    const auto dirs = ghsteamrt::PreviousInstalls(root + L"packages\\");
    assert(dirs.size() == 1 && dirs[0] == previous);
    volatile LONG cancel = 0;
    int calls = 0;
    bool corrupt = true;
    auto fetch = [&](const ghsteamrt::Member& m, const std::wstring& part) {
        ++calls;
        return ghrepo::WriteFileAtomic(part, corrupt && m.offset == 12 ? "broken" : valid) ? Failure::None : Failure::Storage;
    };
    auto setup = [&] { return ghsteamrt::Prepare(cache, files, dirs, cancel, fetch); };
    assert(setup() == Failure::Integrity && calls == 2);
    assert(GetFileAttributesW((previous + L"fixture-one.dll").c_str()) & FILE_ATTRIBUTE_READONLY);
    assert(!(GetFileAttributesW((cache + L"fixture-one.dll").c_str()) & FILE_ATTRIBUTE_READONLY));
    assert(GetFileAttributesW((cache + L"fixture-three.dll").c_str()) == INVALID_FILE_ATTRIBUTES);
    assert(GetFileAttributesW((cache + L"fixture-three.dll.part").c_str()) == INVALID_FILE_ATTRIBUTES);
    corrupt = false;
    assert(setup() == Failure::None && calls == 3);
    assert(setup() == Failure::None && calls == 3);  // subsequent update, no network
    assert(ghrepo::WriteFileAtomic(cache + L"fixture-two.dll", "broken"));
    assert(SetFileAttributesW((cache + L"fixture-two.dll").c_str(), FILE_ATTRIBUTE_READONLY));
    const auto interrupted = cache + L"fixture-two.dll.part";
    assert(ghrepo::WriteFileAtomic(interrupted, "stale"));
    assert(SetFileAttributesW(interrupted.c_str(), FILE_ATTRIBUTE_READONLY));
    cancel = 1;
    assert(setup() == Failure::Cancelled && calls == 3);
    cancel = 0;
    assert(setup() == Failure::None && calls == 4);
    assert(ghrepo::WriteFileAtomic(cache + L"unknown.dll", valid));
    assert(setup() == Failure::CacheContents && calls == 4);
    assert(DeleteFileW((cache + L"unknown.dll").c_str()));
    assert(DeleteFileW((cache + L"fixture-three.dll").c_str()));
    assert(ghsteamrt::Prepare(cache, files, dirs, cancel, [&](auto&, const auto& staging) {
        cancel = 1;
        return ghrepo::WriteFileAtomic(staging, valid) ? Failure::None : Failure::Storage;
    }) == Failure::Cancelled);
    assert(GetFileAttributesW((cache + L"fixture-three.dll").c_str()) == INVALID_FILE_ATTRIBUTES);
    cancel = 0;
    const auto managed = root + ghsteamrt::kDirectory;
    assert(ghrepo::MakeDirs(managed));
    assert(ghrepo::WriteFileAtomic(managed + L"unrelated.txt", "leave this alone"));
    assert(ghrepo::WriteFileAtomic(managed + L"fixture-one.dll", valid));
    std::wstring selected;
    calls = 0;
    auto recover = [&] { return ghsteamrt::PrepareRuntime(root, files, {}, cancel, fetch, selected); };
    assert(recover() == Failure::None && calls == 2 && selected == root + ghsteamrt::kRepairDirectory);
    assert(recover() == Failure::None && calls == 2);
    std::vector<uint8_t> preserved;
    assert(ghrepo::ReadFileAll(managed + L"unrelated.txt", preserved, 16) &&
           std::string(preserved.begin(), preserved.end()) == "leave this alone");
    // Simulate a new process after the old managed folder was cleaned up. The
    // complete repair cache is already installed; no migration or network I/O.
    assert(DeleteFileW((managed + L"unrelated.txt").c_str()));
    assert(DeleteFileW((managed + L"fixture-one.dll").c_str()));
    assert(RemoveDirectoryW(managed.c_str()));
    assert(recover() == Failure::None && calls == 2 && selected == root + ghsteamrt::kRepairDirectory);
    assert(!ghsteamrt::Directory(managed));
    assert(ghrepo::MakeDirs(managed) && ghrepo::WriteFileAtomic(managed + L"unrelated.txt", "preserve"));
    assert(ghrepo::WriteFileAtomic(selected + L"unknown.dll", valid));
    assert(recover() == Failure::CacheContents && selected.empty() && calls == 2);
    for (auto failure : {Failure::Download, Failure::Integrity, Failure::Memory, Failure::Storage}) {
        assert(ghsteamrt::Prepare(cache, files, {}, cancel, [&](auto&, const auto&) { return failure; }) == failure);
    }
    for (const auto& member : ghsteamrt::kLibraries) {
        auto source = ghsteamrt::Source(member);
        assert(source.from.url.starts_with("https://client-update.steamstatic.com/") &&
               source.from.sha256 == source.sha256 && source.from.patches.empty());
    }
    if (argc == 3) {
        // This isolated test process never starts a real Steam session.
        SetEnvironmentVariableW(L"SteamAppId", nullptr);
        SetEnvironmentVariableW(L"SteamGameId", nullptr);
        HMODULE bridge = LoadLibraryExW(argv[2], nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        assert(bridge);
        using Login = int(*)(void(*)(void*, int), void*, const wchar_t*);
        auto login = reinterpret_cast<Login>(GetProcAddress(bridge, "GhRunCachedGameLogin"));
        auto done = reinterpret_cast<int(*)()>(GetProcAddress(bridge, "GhLoginDone"));
        auto app = reinterpret_cast<unsigned(*)(void*)>(GetProcAddress(bridge, "SteamAPI_ISteamUtils_GetAppID"));
        assert(login && done && app && !done() && app(nullptr) == 0);
        assert(!login(nullptr, nullptr, L"gh_cred.txt") && !done());
        assert(!login(nullptr, nullptr, L"C:\\unrelated\\gh_cred.txt") && !done());
        assert(SetEnvironmentVariableW(L"SteamAppId", L"42") && app(nullptr) == 42);
        assert(FreeLibrary(bridge));
        puts("Bundled Steam bridge keeps sign-in private and uses the selected title");
    }
    puts("Steam runtime cache migration, offline reuse, repair and cancellation passed");
}
