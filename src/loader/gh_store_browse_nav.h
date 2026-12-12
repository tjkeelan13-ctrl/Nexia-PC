// Directional navigation for the five visible Store tiles.
#pragma once
#include <algorithm>

namespace ghstorebrowse {
inline constexpr int Categories = 6;
inline constexpr int Tiles = 5;
enum class Direction { Left, Right, Up, Down };

struct Focus {
    int category = 1, selected = 0;
    bool rail = true;

    void Category(int index) {
        category = std::clamp(index,0,Categories-1);
        selected = 0;
        rail = true;
    }
    void Clamp(int count) {
        selected = std::clamp(selected,0,(std::max)(0,count-1));
        if (!count) rail = true;
    }
    void Move(Direction direction, int count) {
        using enum Direction;
        Clamp(count);
        if (rail) {
            if (direction==Up && category>0) Category(category-1);
            if (direction==Down && category+1<Categories) Category(category+1);
            if (direction==Right && count>0) rail=false;
            return;
        }
        const int base = selected/Tiles*Tiles, slot=selected-base;
        const int last = (std::min)(Tiles-1,count-1-base);
        // On a partial last page, place the remaining tiles in the same
        // positions. Missing neighbours never trap focus on another page.
        constexpr int down[]{3,2,4,5,6}, up[]{-2,-1,1,0,2}, left[]{-1,0,0,-1,3}, right[]{1,5,5,4,5};
        int target=0;
        switch (direction) {
        case Left:
            target=left[slot];
            if (target<0) { rail=true; return; }
            break;
        case Right:
            target=right[slot]; break;
        case Up:
            target=up[slot];
            if (target<0 && !base) return;
            break;
        case Down:
            target=down[slot]; break;
        }
        if (target>=Tiles && base+Tiles>=count) return;
        if (target>last && target<Tiles) target=last;
        selected=std::clamp(base+target,0,count-1);
    }
};
}
