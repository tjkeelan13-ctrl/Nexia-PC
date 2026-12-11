#include "../src/loader/gh_library_match.h"
#include <cassert>
#include <iostream>
#include <random>

struct Row {
    uint32_t app;
    std::wstring display, guest;
    const char* source;
    bool operator==(const Row&) const = default;
};

// Literal reference for the previous launcher's matching and enrichment rule.
static size_t Reference(std::vector<Row>& rows, uint32_t app, const std::wstring& display)
{
    for (size_t i = 0; i < rows.size(); ++i) {
        auto& e = rows[i];
        if (!std::strcmp(e.source,"custom") || (e.app && app && e.app != app)) continue;
        auto eq = [&](const std::wstring& name) {
#ifdef _WIN32
            return _wcsicmp(name.c_str(), display.c_str()) == 0;
#else
            return wcscasecmp(name.c_str(), display.c_str()) == 0;
#endif
        };
        const auto folder = ghlibrary::FolderOf(e.guest);
        if ((app && app == e.app) || eq(e.display) || (!folder.empty() && eq(folder)) || eq(ghlibrary::ExeBase(e.guest))) {
            if (!e.app) e.app = app;
            return i;
        }
    }
    return rows.size();
}

static void MatchesOriginal()
{
    std::vector<Row> rows{
        {0,L"Game",L"Upload/game.exe","custom"},
        {0,L"",L"game/loader.exe","usb"},
        {17,L"Name from an install",L"elsewhere/other.exe","installed"},
        {0,L"Other",L"another/LoaDER.Exe","configured"},
        {23,L"Name from an install",L"folder/game.exe","installed"},
    };
    auto expected = rows;
    ghlibrary::MergeIndex index;
    auto emit = [&](uint32_t id, const std::wstring& display) {
        size_t i = index.Claim(rows,id,display);
        assert(i == Reference(expected,id,display));
        if (i == rows.size()) {
            const Row row{id,display,L"@@addon","steam"};
            rows.push_back(row); expected.push_back(row);
        } else if (rows[i].display.empty()) {
            rows[i].display = expected[i].display = display;
        }
        return i;
    };
    assert(emit(17,L"GaMe") == 1);  // an earlier unknown folder beats a later exact ID
    assert(emit(42,L"loader") == 3); // its claimed exe alias cannot steal a second ID
    assert(emit(23,L"GAME") == 4);
    assert(emit(100,L"Name from an install") == 5); // conflicting IDs are distinct, even with the same name
    assert(emit(100,L"Other label") == 5);
    // Old add-ons may emit further on-disk launch rows between owned rows.
    rows.push_back({0,L"Mixed Case",L"sub/path.exe","other-addon"});
    expected.push_back(rows.back());
    assert(emit(101,L"MIXED CASE") == 6);

    std::mt19937 rng(701);
    for (int n = 0; n < 1500; ++n) {
        auto name = L"Title " + std::to_wstring(rng() % 80);
        if (rng() % 4 == 0) {
            rows.push_back({rng() % 2 ? 0u : uint32_t(1 + rng() % 180), name,
                            name + L"/binary.exe", rng() % 3 ? "installed" : "custom"});
            expected.push_back(rows.back());
        } else emit(1 + rng() % 180, name);
    }
    assert(rows == expected);
}

static void LargeLibrary()
{
    struct Collection {
        std::vector<Row> entries;
        size_t reads = 0;
        size_t size() const { return entries.size(); }
        Row& operator[](size_t i) { ++reads; return entries[i]; }
    } rows;
    ghlibrary::MergeIndex index;
    constexpr uint32_t count = 20000;
    for (uint32_t i = 0; i < count; ++i)
        rows.entries.push_back({0,L"Local " + std::to_wstring(i),L"local.exe","installed"});
    for (uint32_t i = 0; i < count; ++i) {
        const auto title = L"Owned " + std::to_wstring(i);
        assert(index.Claim(rows,1+i,title) == rows.size());
        rows.entries.push_back({1+i,title,L"@@addon","steam"});
    }
    for (uint32_t i = 0; i < count; ++i) {
        assert(index.Claim(rows,1+count+i,L"LOCAL") == i); // same alias, consume in row order
        assert(index.Claim(rows,1+i,L"Changed") == count+i);
    }
    assert(rows.reads < 12 * count);
    std::cout << "Large-library merge: 40,000 rows, 60,000 claims, " << rows.reads << " row reads\n";
}

int main()
{
    MatchesOriginal();
    LargeLibrary();
}
