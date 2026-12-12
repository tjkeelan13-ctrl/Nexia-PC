// A console-local shelf. Its file can change ordering, never supply a launch
// path, ownership, or a command. Every entry is rejoined to the live catalog.
#pragma once
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ghhome {
inline constexpr int CardsPerPage = 5;
inline constexpr int PageStart(int selected) { return selected / CardsPerPage * CardsPerPage; }
constexpr size_t MaxPins = 25, MaxRecent = 20;
struct Stamp { std::string key; uint64_t time; };
struct Entry { std::string key; int row; uint64_t played; };
struct Shelf {
    std::vector<std::string> pins;
    std::vector<Stamp> history;
    bool Pinned(const std::string& key) const {
        return std::find(pins.begin(),pins.end(),key) != pins.end();
    }
    bool Toggle(const std::string& key) {
        const auto it = std::find(pins.begin(),pins.end(),key);
        if (it != pins.end()) pins.erase(it);
        else if (pins.size() >= MaxPins || !Valid(key)) return false;
        else pins.push_back(key);
        return true;
    }
    void Played(const std::string& key, uint64_t when) {
        if (!Valid(key) || !when) return;
        std::erase_if(history,[&](const Stamp& e) { return e.key == key; });
        history.insert(history.begin(),{key,when});
        if (history.size() > MaxRecent) history.pop_back();
    }
    uint64_t Last(const std::string& key, uint64_t steam) const {
        for (const auto& e : history) if (e.key == key) return (std::max)(e.time,steam);
        return steam;
    }
    static bool Valid(std::string_view key) {
        return key.size() > 1 && key.size() <= 72 &&
            key.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == key.npos;
    }
    std::string Save() const {
        std::string result = "NXS1\n";
        for (const auto& key : pins) result += "p " + key + "\n";
        for (const auto& e : history) result += std::to_string(e.time) + " " + e.key + "\n";
        return result;
    }
    bool Load(std::string_view data) {
        if (!data.starts_with("NXS1\n")) return false;
        data.remove_prefix(5);
        Shelf next;
        while (!data.empty()) {
            const auto end = data.find('\n');
            if (end == data.npos) return false;
            const auto line = data.substr(0,end);
            data.remove_prefix(end+1);
            const auto space = line.find(' ');
            if (space == line.npos || !Valid(line.substr(space+1))) return false;
            const std::string key(line.substr(space+1));
            if (line.substr(0,space) == "p") {
                if (next.Pinned(key) || !next.Toggle(key)) return false;
            } else {
                uint64_t stamp{};
                const auto result = std::from_chars(line.data(),line.data()+space,stamp);
                if (result.ec != std::errc{} || result.ptr != line.data()+space || !stamp ||
                    next.history.size() >= MaxRecent || next.Last(key,0)) return false;
                next.history.push_back({key,stamp});
            }
        }
        *this = std::move(next);
        return true;
    }
};
inline std::vector<int> Recent(std::vector<Entry> candidates) {
    std::stable_sort(candidates.begin(),candidates.end(),[](const Entry& a,const Entry& b){ return a.played>b.played; });
    std::vector<int> rows;
    std::vector<std::string> keys;
    for (const auto& e : candidates) {
        if (e.played && !e.key.empty() && std::find(keys.begin(),keys.end(),e.key) == keys.end()) {
            rows.push_back(e.row);
            keys.push_back(e.key);
            if (rows.size() == CardsPerPage) break;
        }
    }
    return rows;
}
template<class Cards>
int Find(const Cards& cards, const std::string& key) {
    for (int i=0; i<int(cards.size()); ++i) if (cards[i].key==key) return i;
    return -1;
}
struct Fade {
    uint32_t previous{}, current{};
    uint64_t start{};
    float Step(uint32_t app, uint64_t now) {
        // Rapid navigation retains the more visible of the two old images.
        if (app != current) {
            if (!previous || now-start >= 140) previous = current;
            current = app;
            start = now;
        }
        const float progress = (std::min)(1.f,float(now-start)/280.f);
        if (progress >= 1.f) previous = 0;
        return progress*progress*(3.f-2.f*progress);
    }
};
}
