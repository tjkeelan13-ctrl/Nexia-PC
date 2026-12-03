// Opaque runs in the software cursor. Leave both the centre and the surrounding
// transparent pixels in the guest frame intact without changing its draw state.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
namespace ghcursor {
constexpr int Radius = 8, Size = 2*Radius+1;
constexpr int Distance(int x, int y) { return (x-Radius)*(x-Radius)+(y-Radius)*(y-Radius); }
constexpr bool Covered(int x, int y) { const int d=Distance(x,y); return d>=20 && d<=64; }
constexpr uint32_t Pixel(int x, int y) {
    const int d=Distance(x,y);
    return d<30 || d>51 ? 0xff202020u : 0xfffafafau;
}
struct Rect { int l,t,r,b; };
struct Runs {
    std::array<Rect,Size*2> rects{};
    int count{};
    constexpr Runs() {
        for (int y=0;y<Size;++y) for (int x=0;x<Size;) {
            if (!Covered(x,y)) { ++x; continue; }
            const int left=x;
            while (x<Size && Covered(x,y)) ++x;
            int i=0;
            for (;i<count;++i) {
                auto& run=rects[i];
                if (run.l==left && run.r==x && run.b==y) { ++run.b; break; }
            }
            if (i==count) rects[count++]={left,y,x,y+1};
        }
    }
};
inline constexpr Runs Mask;
inline bool Clip(Rect& source, int originX, int originY, int w, int h) {
    source.l=(std::max)(source.l,-originX);
    source.t=(std::max)(source.t,-originY);
    source.r=(std::min)(source.r,w-originX);
    source.b=(std::min)(source.b,h-originY);
    return source.l<source.r && source.t<source.b;
}
}
