#pragma once
#include "gh_memory_experiment.h"
#include "gh_universal_input.h"

namespace ghmemexp {
struct TestMenu {
    uint64_t target = QuickBytes;

    uint64_t Input(uint16_t pressed, int tabStep) {
        if (tabStep) target = target == QuickBytes ? FullBytes : QuickBytes;
        else if (pressed & ghinput::DpadLeft) target = QuickBytes;
        else if (pressed & ghinput::DpadRight) target = FullBytes;
        if (pressed & ghinput::A) return target;
        if (pressed & ghinput::X) return FullBytes; // Legacy full-test shortcut.
        return 0;
    }
};
}
