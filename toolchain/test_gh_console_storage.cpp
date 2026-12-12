#include "gh_storage_usage.h"
#include "../corpus/downloader/cm_install_record.h"
#include <cassert>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;

static void File(const fs::path& path, size_t bytes)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    assert(out);
    out << std::string(bytes, 'x');
}

int main(int argc, char** argv)
{
    using namespace ghstorage;
    assert(ghdl::complete_install_record("app=9\ncomplete=1\n"));
    assert(ghdl::complete_install_record("app=4294967295\ncomplete=1\n", UINT32_MAX));
    assert(!ghdl::complete_install_record("app=9\ncomplete=1\n", 8));
    for (auto bad : {"app=0", "app=07", "app= 7", "app=4294967296", "app=4x", "app=+4"})
        assert(!ghdl::complete_install_record(std::string(bad) + "\ncomplete=1\n"));
    assert(!ghdl::complete_install_record("app=9\ncomplete=0\n"));
    assert(!ghdl::complete_install_record("app=9\ncomplete=1\nextra"));
    assert(argc == 2);
    const fs::path base(argv[1]), games = base / "games", custom = base / "custom",
                   local = base / "local", elsewhere = base / "outside";
    File(games / "running" / "game.exe", 64);
    File(games / "running" / "base" / "SAVE" / "one.sav", 17);
    File(games / "partial" / "SAVE" / "partial.sav", 54);
    File(games / "Workshop" / "content" / "addon.bin", 70);
    File(custom / ".staging" / "id" / "staged.dat", 38);
    File(custom / "id" / "sub" / "game.exe", 72);
    File(local / "NexiaSaveBackups" / "70" / "first.nxb", 31);
    File(local / "gamedata" / "slot", 20);
    File(base / "ghbake" / "shader.bin", 90);
    File(local / "art" / "cover.jpg", 42);
    File(local / "nexia_store_app_7.json", 24);
    File(local / "nexia_store_3_basic.json", 11);
    File(local / "nexia_store_other.json", 8);
    File(local / "nexia_store_app_7.json.bak", 17);
    File(local / "nexia_store_app_7_basic.json", 19);
    File(local / "nexia_store_0.json" / "private", 200);
    File(local / "private" / "ignored", 122);
    File(elsewhere / "unmanaged.bin", 512);
    fs::create_directory_symlink(games, games / "running" / "cycle");
    fs::create_directory_symlink(elsewhere, custom / "outside");
    fs::create_symlink(elsewhere / "unmanaged.bin", custom / "file-link");

    const std::vector<Root> roots{{games, RootKind::Games}, {custom, RootKind::Custom},
        {local / "NexiaSaveBackups", RootKind::Backups},
        {local / "gamedata", RootKind::Saves}, {local / "art", RootKind::Cache},
        {local, RootKind::LoosePageCache}, {base / "ghbake", RootKind::ShaderCache}, {base / "missing", RootKind::Cache}};
    std::atomic<bool> cancel{false};
    auto partial = [](const fs::path& path) { return path.filename() == "partial"; };
    auto totals = Measure(roots, partial, cancel);
    auto bytes = [&](Area area) { return totals.bytes[static_cast<size_t>(area)]; };
    assert(bytes(Area::Games) == 136);
    assert(bytes(Area::Workshop) == 70);
    assert(bytes(Area::Incomplete) == 92);
    assert(bytes(Area::Backups) == 31);
    assert(bytes(Area::Saves) == 37);
    assert(bytes(Area::Cache) == 77);
    assert(bytes(Area::ShaderCache) == 90);
    assert(totals.skipped == 3 && !totals.limited);
    assert(Measure(roots, partial, cancel, 4).limited);
    assert(Measure(roots, partial, cancel, 200, 1).skipped);
    fs::create_directory_symlink(elsewhere, base / "link-root");
    const auto linked = Measure({{base / "link-root", RootKind::Cache}}, partial, cancel);
    assert(linked.skipped == 1 && linked.visited == 0);
    cancel = true;
    assert(Measure(roots, partial, cancel).visited == 0);

    assert(OfflineStatus(false, false, false, false, true, false, true, true) == Travel::Install);
    assert(OfflineStatus(false, true, true, false, true, false, true, true) == Travel::Finish);
    assert(OfflineStatus(true, false, false, true, true, true, true, true) == Travel::Executable);
    assert(OfflineStatus(true, false, true, true, true, true, true, true) == Travel::Blocked);
    assert(OfflineStatus(true, false, true, false, true, true, false, true) == Travel::SignIn);
    assert(OfflineStatus(true, false, true, false, true, false, true, false) == Travel::Runtime);
    assert(OfflineStatus(true, false, true, false, true, false, true, true) == Travel::OnlineSteam);
    assert(OfflineStatus(true, false, true, false, true, false, false, false) == Travel::OptionalSteam);
    assert(OfflineStatus(true, false, true, false, false, true, false, false) == Travel::Local);
    std::cout << "Storage scan and travel eligibility passed\n";
}
