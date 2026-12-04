// Stable IDs index the public API names in this build's signed Windows SDK catalog.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ghcollect {
class SdkImports {
    std::vector<std::string> names;
public:
    static constexpr size_t MaxBytes = 2 * 1024 * 1024;

    static SdkImports Parse(std::string_view body)
    {
        SdkImports result;
        constexpr std::string_view header = "NexiaSdkImports/1\n";
        if (body.size() > MaxBytes || !body.starts_with(header)) return {};
        body.remove_prefix(header.size());
        while (!body.empty()) {
            const auto newline = body.find('\n');
            if (newline == body.npos || newline > 256 || result.names.size() == UINT16_MAX) return {};
            const auto name = body.substr(0, newline);
            const auto separator = name.find(".dll!");
            if (!separator || separator == name.npos || separator + 5 == name.size() ||
                name.substr(separator + 5).size() > 128 ||
                !((name[separator+5] >= 'a' && name[separator+5] <= 'z') ||
                  (name[separator+5] >= 'A' && name[separator+5] <= 'Z')) ||
                name.substr(0, separator).find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != name.npos ||
                name.substr(separator + 5).find_first_not_of(
                    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != name.npos ||
                (!result.names.empty() && name <= result.names.back())) return {};
            result.names.emplace_back(name);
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
        const auto match = std::lower_bound(names.begin(), names.end(), key);
        return match != names.end() && *match == key ? uint16_t(match - names.begin() + 1) : 0;
    }
};
}
