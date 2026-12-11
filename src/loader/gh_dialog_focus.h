// Controller focus for short rows or columns of buttons in a Nexia modal.
#pragma once
#include "gh_universal_input.h"
#include <algorithm>

namespace ghdialog {
enum class Command { None, Select, Back };

class Focus {
public:
    int Row() const { return row; }

    Command Apply(uint8_t keys, int choices) {
        if (keys & ghinput::Back) return Command::Back;
        if (choices <= 0 || row >= choices) {
            // A choice can disappear between samples, e.g. after receipt confirmation.
            // Display the new focus before accepting A for its replacement.
            row = 0;
            return Command::None;
        }
        const bool prev = keys & (ghinput::Left | ghinput::Up);
        const bool next = keys & (ghinput::Right | ghinput::Down);
        if (prev || next) {
            row = std::clamp(row + int(next) - int(prev), 0, choices - 1);
            return Command::None;
        }
        return keys & ghinput::Open ? Command::Select : Command::None;
    }

private:
    int row = 0;
};
} // namespace ghdialog
