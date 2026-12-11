#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace ghlibrary {
inline std::wstring ExeBase(const std::wstring& path)
{
    size_t s = path.find_last_of(L"\\/");
    std::wstring name = (s == std::wstring::npos) ? path : path.substr(s + 1);
    size_t d = name.find_last_of(L'.');
    return (d == std::wstring::npos) ? name : name.substr(0, d);
}

// Folder name of a guest path ("20XX\\20XX.exe" -> "20XX"). Used for display
// and for de-duping the owned library against an install.
inline std::wstring FolderOf(const std::wstring& guest)
{
    size_t s = guest.find_last_of(L"\\/");
    return (s == std::wstring::npos) ? std::wstring() : guest.substr(0, s);
}

// Acquisition rows always carry a positive Steam ID. Distinct identified
// rows therefore never match by name. Only unidentified installs need aliases.
class MergeIndex {
    struct NameLess {
        bool operator()(const std::wstring& a, const std::wstring& b) const {
#ifdef _WIN32
            return _wcsicmp(a.c_str(), b.c_str()) < 0;
#else
            return wcscasecmp(a.c_str(), b.c_str()) < 0;
#endif
        }
    };
    struct Candidates {
        std::vector<size_t> rows;
        size_t next = 0;
    };
    std::map<std::wstring, Candidates, NameLess> byName;
    std::unordered_map<uint32_t, size_t> byApp;
    size_t indexed = 0;

    void RememberApp(uint32_t app, size_t i) {
        auto [it, added] = byApp.try_emplace(app, i);
        if (!added && i < it->second) it->second = i;
    }
    void AddAlias(const std::wstring& alias, size_t i) {
        if (alias.empty()) return;
        auto& rows = byName[alias].rows;
        if (rows.empty() || rows.back() != i) rows.push_back(i);
    }
public:
    // Each add-on appends to the same vector as it emits. Index row numbers
    // lazily so reallocation is harmless and launch-only sources need no index.
    template<class Rows>
    size_t Claim(Rows& rows, uint32_t app, const std::wstring& display) {
        if (!app) return rows.size();
        for (; indexed < rows.size(); ++indexed) {
            const auto& row = rows[indexed];
            if (!std::strcmp(row.source, "custom")) continue;
            if (row.app) RememberApp(row.app, indexed);
            else {
                AddAlias(row.display, indexed);
                AddAlias(FolderOf(row.guest), indexed);
                AddAlias(ExeBase(row.guest), indexed);
            }
        }

        const auto known = byApp.find(app);
        size_t first = known == byApp.end() ? rows.size() : known->second;
        if (auto match = byName.find(display); match != byName.end()) {
            auto& candidates = match->second;
            // Claiming a row through a different alias also invalidates it here.
            while (candidates.next < candidates.rows.size() && rows[candidates.rows[candidates.next]].app)
                ++candidates.next;
            if (candidates.next < candidates.rows.size())
                first = (std::min)(first, candidates.rows[candidates.next]);
        }
        if (first < rows.size() && !rows[first].app) {
            rows[first].app = app;
            RememberApp(app, first);
        }
        return first;
    }
};
} // namespace ghlibrary
