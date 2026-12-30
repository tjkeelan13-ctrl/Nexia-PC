// Source-built Windows fixture. Runtime input consists solely of test strings.
#define NOMINMAX
#include "gh_steam_runtime_cache.h"
#include "../corpus/shims/gh_cached_login_status.h"
#include <cassert>

int wmain(int argc, wchar_t** argv) {
    using ghsteamrt::Failure;
    assert(argc >= 2);
    wchar_t absolute[32768]{};
    const DWORD length = GetFullPathNameW(argv[1], 32768, absolute, nullptr);
    assert(length && length < 32768);
    const std::wstring root = std::wstring(absolute) + L"\\";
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
    const auto local = root + L"LocalState\\";
    const auto recoveryCache = local + ghsteamrt::kRecoveryDirectory;
    const auto privateCache = local + ghsteamrt::kPrivateDirectory;
    const auto repair = root + ghsteamrt::kRepairDirectory;
    auto recover = [&] { return ghsteamrt::PrepareRuntime(root, local, files, {}, cancel, fetch, selected); };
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
    // The primary and repair folders both have extra files. No whole-folder
    // migration: recover individual members from both, including a read-only
    // one. A same-size damaged member in the primary never reaches the loader.
    assert(ghrepo::WriteFileAtomic(repair + L"unknown.dll", "keep unknown"));
    assert(ghrepo::WriteFileAtomic(managed + L"fixture-one.dll", valid));
    assert(SetFileAttributesW((managed + L"fixture-one.dll").c_str(), FILE_ATTRIBUTE_READONLY));
    assert(ghrepo::WriteFileAtomic(managed + L"fixture-two.dll", "broken"));
    assert(DeleteFileW((repair + L"fixture-one.dll").c_str()));
    assert(ghrepo::MakeDirs(repair + L"config\\"));
    assert(ghrepo::WriteFileAtomic(repair + L"config\\settings.txt", "keep settings"));
    auto read = [](const std::wstring& path) {
        std::vector<uint8_t> bytes;
        assert(ghrepo::ReadFileAll(path, bytes, 32));
        return std::string(bytes.begin(), bytes.end());
    };
    assert(recover() == Failure::None && selected == privateCache && calls == 2);
    for (const auto& m : files) assert(ghsteamrt::Verified(selected + ghrepo::Widen(m.name), m));
    assert(ghsteamrt::Inspect(selected, files) == ghsteamrt::Contents::Clean);
    assert(read(managed + L"fixture-two.dll") == "broken" && read(managed + L"unrelated.txt") == "preserve");
    assert(read(repair + L"config\\settings.txt") == "keep settings" && read(repair + L"unknown.dll") == "keep unknown");
    assert(GetFileAttributesW((managed + L"fixture-one.dll").c_str()) & FILE_ATTRIBUTE_READONLY);
    // Play and the explicit repair button share this procedure. A fresh
    // caller with no in-memory state reuses the private cache offline.
    selected.clear();
    assert(recover() == Failure::None && selected == privateCache && calls == 2);
    assert(ghrepo::WriteFileAtomic(selected + L"fixture-two.dll", "broken"));
    assert(ghrepo::WriteFileAtomic(selected + L"fixture-two.dll.part", "stale"));
    selected.clear();
    assert(recover() == Failure::None && selected == privateCache && calls == 2);
    assert(GetFileAttributesW((selected + L"fixture-two.dll.part").c_str()) == INVALID_FILE_ATTRIBUTES);
    // All three copies of one member corrupt: only this member is fetched.
    assert(ghrepo::WriteFileAtomic(repair + L"fixture-two.dll", "broken"));
    assert(ghrepo::WriteFileAtomic(selected + L"fixture-two.dll", "broken"));
    assert(recover() == Failure::None && selected == privateCache && calls == 3);

    const auto dataRoot = ghsteamrt::AccountDataDirectory(local, L"fixture-one");
    const auto otherRoot = ghsteamrt::AccountDataDirectory(local, L"fixture-two");
    const auto anonymous = ghsteamrt::AccountDataDirectory(local, L"");
    assert(!dataRoot.empty() && !otherRoot.empty() && !anonymous.empty());
    assert(dataRoot != otherRoot && dataRoot != anonymous && anonymous != otherRoot);
    assert(dataRoot.find(L"fixture-one") == dataRoot.npos);
    assert(ghsteamrt::AccountDataDirectory(local, L"fixture-one") == dataRoot);
    for (const auto& code : {managed, repair, privateCache, recoveryCache}) {
        std::wstring_view suffix(code);
        assert(ghsteamrt::ManagedSuffix(suffix, root, local) && suffix.empty());
        for (const auto* state : {L"config", L"config\\example.vdf", L"Appcache\\db", L"userdata\\save", L"logs\\out"}) {
            assert(ghsteamrt::WorkingDataPath(code + state, {}, code, dataRoot) == dataRoot + state);
            assert(ghsteamrt::WorkingDataPath(state, code, code, dataRoot) == dataRoot + state);
        }
        assert(ghsteamrt::WorkingDataPath(L"..\\config\\example.vdf", code + L"logs", code, dataRoot) ==
               dataRoot + L"config\\example.vdf");
        for (const auto* unrelated : {L"steam.exe", L"fixture-one.dll", L"configOther", L"config\\..\\unsafe", L"logs\\bad:stream"})
            assert(ghsteamrt::WorkingDataPath(code + unrelated, {}, code, dataRoot).empty());
        assert(ghsteamrt::WorkingDataPath(previous + L"config\\existing", {}, code, dataRoot).empty());
        assert(ghsteamrt::WorkingDataPath(L"config\\existing", previous, code, dataRoot).empty());
    }
    const auto privateConfig = ghsteamrt::WorkingDataPath(privateCache + L"config", {}, privateCache, dataRoot);
    assert(ghrepo::MakeDirs(privateConfig + L"\\"));
    const auto tempName = ghsteamrt::WorkingDataPath(L"config\\test.tmp", privateCache, privateCache, dataRoot);
    const auto finalName = ghsteamrt::WorkingDataPath(privateCache + L"config\\test.vdf", {}, privateCache, dataRoot);
    assert(ghrepo::WriteFileAtomic(tempName, "fixture settings"));
    assert(MoveFileExW(tempName.c_str(), finalName.c_str(), MOVEFILE_REPLACE_EXISTING));
    assert(read(ghsteamrt::WorkingDataPath(L"test.vdf", privateCache + L"config", privateCache, dataRoot)) == "fixture settings");
    WIN32_FIND_DATAW fd{};
    HANDLE find = FindFirstFileW(ghsteamrt::WorkingDataPath(L"config", privateCache, privateCache, dataRoot).c_str(), &fd);
    assert(find != INVALID_HANDLE_VALUE && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && FindClose(find));
    assert(ghsteamrt::WorkingDataPath(L".\\test.vdf", privateCache + L"config", privateCache, dataRoot) == finalName);
    const auto wildcard = ghsteamrt::WorkingDataPath(L"config\\*.vdf", privateCache, privateCache, dataRoot);
    find = FindFirstFileW(wildcard.c_str(), &fd);
    assert(find != INVALID_HANDLE_VALUE && !wcscmp(fd.cFileName, L"test.vdf") && FindClose(find));
    for (const auto& isolated : {otherRoot, anonymous})
        assert(GetFileAttributesW(ghsteamrt::WorkingDataPath(L"config\\test.vdf", privateCache, privateCache, isolated).c_str()) == INVALID_FILE_ATTRIBUTES);
    assert(ghsteamrt::Inspect(privateCache, files) == ghsteamrt::Contents::Clean);
    assert(ghrepo::WriteFileAtomic(privateCache + L"preserve.bin", "preserve all"));
    assert(recover() == Failure::None && selected == recoveryCache && calls == 3);
    assert(ghsteamrt::Inspect(recoveryCache, files) == ghsteamrt::Contents::Clean);
    assert(recover() == Failure::None && selected == recoveryCache && calls == 3);
    assert(ghrepo::WriteFileAtomic(recoveryCache + L"preserve.bin", "no more slots"));
    assert(recover() == Failure::CacheContents && selected.empty() && calls == 3);
    assert(read(recoveryCache + L"preserve.bin") == "no more slots");
    assert(read(privateCache + L"preserve.bin") == "preserve all");
    const auto occupied = root + L"occupied";
    assert(ghrepo::WriteFileAtomic(occupied, "preserve a file"));
    assert(ghsteamrt::Inspect(occupied + L"\\", files) == ghsteamrt::Contents::Unexpected);
    assert(ghsteamrt::Inspect(root + L"absent\\", files) == ghsteamrt::Contents::Absent);
    const auto locked = root + L"locked";
    assert(CreateDirectoryW(locked.c_str(), nullptr));
    HANDLE exclusive = CreateFileW(locked.c_str(), FILE_LIST_DIRECTORY, 0, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    assert(exclusive != INVALID_HANDLE_VALUE);
    assert(ghsteamrt::Inspect(locked + L"\\", files) == ghsteamrt::Contents::Inaccessible);
    assert(CloseHandle(exclusive));
    assert(ghsteamrt::Inspect(locked + L"\\", files) == ghsteamrt::Contents::Clean);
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
        // Deliberately use an isolated directory inside this fixture. A missing
        // or malformed record is a local failure before any Steam/network call.
        const auto fakeLocal = root + L"Packages\\Greenhouse.Launcher_mgw46vk3ppz9w\\LocalState\\";
        assert(ghrepo::MakeDirs(fakeLocal));
        const auto fakeRecord = fakeLocal + L"gh_cred.txt";
        std::vector<int> stages;
        auto progress = [](void* p, int stage) { static_cast<std::vector<int>*>(p)->push_back(stage); };
        auto localFailure = [&] {
            stages.clear();
            assert(!login(progress, &stages, fakeRecord.c_str()) && !done());
            using ghcachedlogin::Stage;
            assert((stages == std::vector<int>{static_cast<int>(Stage::Reading), static_cast<int>(Stage::LocalRecord)}));
        };
        localFailure();
        assert(ghrepo::WriteFileAtomic(fakeRecord, "fixture\r\n42junk\r\ninvalid-test-value\r\n"));
        localFailure();
        assert(DeleteFileW(fakeRecord.c_str()));
        assert(SetEnvironmentVariableW(L"SteamAppId", L"42") && app(nullptr) == 42);
        assert(FreeLibrary(bridge));
        puts("Bundled Steam bridge keeps sign-in private and uses the selected title");
    }
    puts("Steam runtime verified, including dual contaminated caches, private offline reuse and repair");
}
