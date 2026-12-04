// Stable IDs index the public API names in this build's signed Windows SDK catalog.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ghcollect {
class SdkImports {
    std::string rows;
    std::vector<uint32_t> starts;

    std::string_view NameAt(size_t index) const
    {
        const size_t start = starts[index];
        const size_t end = index + 1 < starts.size() ? starts[index+1] : rows.size();
        return std::string_view(rows).substr(start, end - start - 1);
    }
public:
    static constexpr size_t MaxBytes = 2 * 1024 * 1024;

    static SdkImports Parse(std::string_view body)
    {
        SdkImports result;
        constexpr std::string_view header = "NexiaSdkImports/1\n";
        if (body.size() > MaxBytes || !body.starts_with(header)) return {};
        body.remove_prefix(header.size());
        result.rows.assign(body);
        std::string_view previous;
        while (!body.empty()) {
            const auto newline = body.find('\n');
            if (newline == body.npos || newline > 256 || result.starts.size() == UINT16_MAX) return {};
            const auto name = body.substr(0, newline);
            const auto separator = name.find(".dll!");
            if (!separator || separator == name.npos || separator + 5 == name.size() ||
                name.substr(separator + 5).size() > 128 ||
                !((name[separator+5] >= 'a' && name[separator+5] <= 'z') ||
                  (name[separator+5] >= 'A' && name[separator+5] <= 'Z')) ||
                name.substr(0, separator).find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != name.npos ||
                name.substr(separator + 5).find_first_not_of(
                    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != name.npos ||
                (!previous.empty() && name <= previous)) return {};
            result.starts.push_back(static_cast<uint32_t>(result.rows.size() - body.size()));
            previous = name;
            body.remove_prefix(newline + 1);
        }
        return result;
    }

    uint16_t Find(std::string_view label) const
    {
        const auto sep = label.find('!');
        if (sep == label.npos || label.size() > 256) return 0;
        std::string key(label);
        for (size_t i = 0; i < sep; ++i)
            if (key[i] >= 'A' && key[i] <= 'Z') key[i] += 'a' - 'A';
        const auto it = std::lower_bound(starts.begin(), starts.end(), key,
            [&](uint32_t offset, std::string_view wanted) {
                const auto newline = rows.find('\n', offset);
                return std::string_view(rows).substr(offset, newline-offset) < wanted;
            });
        if (it == starts.end()) return 0;
        const size_t index = static_cast<size_t>(it - starts.begin());
        return NameAt(index) == key ? static_cast<uint16_t>(index + 1) : 0;
    }
};
}
