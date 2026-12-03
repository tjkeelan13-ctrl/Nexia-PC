// Navigation-only handoff. A session may restart the UWP process before or
// after running the guest. This record can select a row, never launch it.
#pragma once
#include "gh_library_focus.h"
#include "gh_ui_dashboard.h"
#include <charconv>
#include <climits>
#include <optional>
#include <utility>

namespace ghlibrary {
struct GameReturn {
    PageOrigin page;
    GhDashboardAction tile = GhDashboardAction::Library;
    static constexpr size_t MaxBytes = 192u * 1024;

    template<class Narrow> std::string Save(Narrow toUtf8) const {
        std::string bytes = "NGR1\n" + std::to_string(page.home) + "\n" +
            std::to_string(static_cast<unsigned>(tile)) + "\n" +
            std::to_string(page.drawer) + "\n" + std::to_string(page.game.app) + "\n" +
            std::to_string(page.game.index) + "\n";
        // NUL cannot occur in a Windows executable path. The search text can
        // include spaces, quotes, and newlines.
        const auto query = toUtf8(page.query);
        bytes += std::to_string(query.size()) + "\n";
        bytes += toUtf8(page.game.guest);
        bytes += '\0';
        bytes += query;
        return bytes.size() <= MaxBytes ? bytes : std::string{};
    }

    template<class Widen> static std::optional<GameReturn> Load(std::string_view data, Widen toWide) {
        if (data.size() > MaxBytes || !data.starts_with("NGR1\n")) return {};
        data.remove_prefix(5);
        auto number = [&](uint32_t& value) {
            const auto end = data.find('\n');
            if (end == std::string_view::npos) return false;
            const auto result = std::from_chars(data.data(), data.data() + end, value);
            if (result.ec != std::errc{} || result.ptr != data.data() + end) return false;
            data.remove_prefix(end + 1);
            return true;
        };
        uint32_t home, tile, drawer, app, index, queryBytes;
        if (!number(home) || home > 1 || !number(tile) || tile > static_cast<unsigned>(GhDashboardAction::Diagnostics) ||
            !number(drawer) || drawer > 2 || !number(app) || !number(index) || index > INT_MAX ||
            !number(queryBytes)) return {};
        const auto split = data.find('\0');
        if (split == std::string_view::npos || data.size() - split - 1 != queryBytes ||
            data.find('\0',split+1) != std::string_view::npos) return {};
        return GameReturn{{{app, toWide(std::string(data.substr(0,split))), int(index)}, int(drawer),
                            toWide(std::string(data.substr(split+1))), home != 0}, static_cast<GhDashboardAction>(tile)};
    }
};
}

#ifdef _WIN32
#include "gh_repo.h"

namespace ghlibrary {
// UI-thread owned. Keep an in-process copy if storage is full. Only the
// picker consumes the file, so a Steam/title restart can bypass it and run
// the selected game without losing the navigation handoff.
class ReturnHandoff {
    std::optional<GameReturn> pending;
public:
    void Remember(const std::wstring& path, GameReturn origin) {
        pending = std::move(origin);
        const auto bytes = pending->Save(ghrepo::Narrow);
        if (bytes.empty() || !ghrepo::WriteFileAtomic(path, bytes))
            DeleteFileW(path.c_str());
    }

    std::optional<GameReturn> Take(const std::wstring& path) {
        auto origin = std::exchange(pending, std::nullopt);
        const auto consumed = path + L".take";
        if (MoveFileExW(path.c_str(), consumed.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            if (!origin) {
                std::vector<uint8_t> bytes;
                if (ghrepo::ReadFileAll(consumed, bytes, GameReturn::MaxBytes) && !bytes.empty())
                    origin = GameReturn::Load({reinterpret_cast<const char*>(bytes.data()), bytes.size()}, ghrepo::Widen);
            }
            DeleteFileW(consumed.c_str());
        }
        return origin;
    }
};
}
#endif
