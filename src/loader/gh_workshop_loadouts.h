// Exact Workshop sets belong to one title on one console. Names are display
// text only. The selected set and its contents are committed in the same file.
#pragma once
#include "gh_workshop.h"
#ifdef _WIN32
#include <windows.h>
#endif

namespace ghws {
inline constexpr size_t MaxLoadouts = 12;
inline constexpr size_t MaxLoadoutBytes = 1300000;
inline constexpr std::string_view Vanilla = "!";
inline bool ValidLoadoutName(std::string_view name) {
    if (name.empty() || name.size() > 32 || name.front() == ' ' || name.back() == ' ') return false;
    return std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == ' ' || c == '-' || c == '_';
    }) && name != "-";
}
inline bool SameName(std::string_view a, std::string_view b) {
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; };
    return a.size() == b.size() && std::equal(a.begin(),a.end(),b.begin(),
        [&](char x,char y) { return lower(x) == lower(y); });
}
struct Loadout {
    std::string name;
    std::set<uint64_t> ids;
    bool paused = false;
};
struct Loadouts {
    std::string active; // empty restores the pre-existing per-title policy
    std::vector<Loadout> sets;
    int Find(std::string_view name) const {
        for (size_t i = 0; i < sets.size(); ++i) if (SameName(sets[i].name,name)) return static_cast<int>(i);
        return -1;
    }
    bool Create(std::string name, std::set<uint64_t> ids) {
        if (sets.size() >= MaxLoadouts || !ValidLoadoutName(name) || SameName(name,"Vanilla") ||
            SameName(name,"Standard") || Find(name) >= 0 || ids.size() > MaxItems || ids.count(0)) return false;
        sets.push_back({std::move(name),std::move(ids),false});
        return true;
    }
    bool Apply(Policy& policy) const {
        if (active == Vanilla) {
            policy = {}; policy.paused = true; policy.only.emplace();
            return true;
        }
        const int i = Find(active);
        if (i < 0) return false;
        policy = {}; policy.only = sets[i].ids; policy.paused = sets[i].paused;
        return true;
    }
};
inline std::string EncodeLoadouts(const Loadouts& saved) {
    std::string bytes = "nexia.workshop-loadouts/1\n" + (saved.active.empty() ? "-" : saved.active) + '\n';
    for (const auto& item : saved.sets) {
        bytes += item.name + (item.paused ? "\tpaused" : "\tactive");
        for (const auto id : item.ids) bytes += '\t' + std::to_string(id);
        bytes += '\n';
    }
    return bytes;
}
inline bool ParseLoadouts(std::string_view bytes, Loadouts& out) {
    constexpr std::string_view schema = "nexia.workshop-loadouts/1\n";
    if (bytes.size() > MaxLoadoutBytes || !bytes.starts_with(schema)) return false;
    bytes.remove_prefix(schema.size());
    const auto end = bytes.find('\n');
    if (end == bytes.npos || !end || end > 32) return false;
    Loadouts next;
    if (bytes.substr(0,end) != "-") next.active = bytes.substr(0,end);
    bytes.remove_prefix(end+1);
    while (!bytes.empty()) {
        const auto nl = bytes.find('\n');
        if (nl == bytes.npos) return false;
        auto row = bytes.substr(0,nl);
        bytes.remove_prefix(nl+1);
        const auto tab = row.find('\t');
        if (tab == row.npos || tab > 32 || !next.Create(std::string(row.substr(0,tab)),{})) return false;
        row.remove_prefix(tab+1);
        const auto split = row.find('\t');
        const auto mode = row.substr(0,split);
        if (mode != "paused" && mode != "active") return false;
        auto& profile = next.sets.back();
        profile.paused = mode == "paused";
        if (split == row.npos) continue;
        row.remove_prefix(split+1);
        for (;;) {
            const auto pos = row.find('\t');
            uint64_t id = 0;
            if (!Id(row.substr(0,pos),id) || profile.ids.size() >= MaxItems || !profile.ids.insert(id).second) return false;
            if (pos == row.npos) break;
            row.remove_prefix(pos+1);
        }
    }
    if (!next.active.empty() && next.active != Vanilla && next.Find(next.active) < 0) return false;
    out = std::move(next);
    return true;
}
// Inventory lines come from the Steam add-on's completed local sync. Do not
// silently save a partial snapshot if a file was damaged or exceeds the bound.
inline bool SnapshotInstalled(std::string_view rows, const Policy& current, std::set<uint64_t>& out) {
    std::set<uint64_t> items, seen;
    size_t count = 0;
    while (!rows.empty()) {
        const auto nl = rows.find('\n');
        if (nl == rows.npos || ++count > MaxItems) return false;
        const auto line = rows.substr(0,nl);
        const auto tab = line.find('\t');
        uint64_t id = 0;
        if (tab == line.npos || std::count(line.begin(),line.end(),'\t') < 4 || !Id(line.substr(0,tab),id)) return false;
        if (!seen.insert(id).second) return false;
        if (current.Mount(id)) items.insert(id);
        rows.remove_prefix(nl+1);
    }
    out = std::move(items);
    return true;
}
#ifdef _WIN32
inline std::wstring LoadoutPath(const std::wstring& root, uint32_t app) {
    return root + L"NexiaWorkshopLoadouts_" + std::to_wstring(app) + L".cfg";
}
inline bool ReadLoadouts(const std::wstring& root, uint32_t app, Loadouts& out) {
    if (!app) return false;
    const auto path = LoadoutPath(root,app);
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;
        out = {}; return true;
    }
    LARGE_INTEGER size{};
    std::string data;
    bool ok = GetFileSizeEx(f,&size) && size.QuadPart > 0 && size.QuadPart <= static_cast<long long>(MaxLoadoutBytes);
    if (ok) {
        data.resize(static_cast<size_t>(size.QuadPart));
        DWORD n = 0;
        ok = ReadFile(f,data.data(),static_cast<DWORD>(data.size()),&n,nullptr) && n == data.size();
    }
    CloseHandle(f);
    return ok && ParseLoadouts(data,out);
}
#endif
}
