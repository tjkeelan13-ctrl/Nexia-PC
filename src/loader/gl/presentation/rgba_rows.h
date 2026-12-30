// Expand the validated GL surface before the normal texture upload. Keep the
// D3D11On12 render target out of a deferred command list on the console path.
#pragma once
#include <cstdint>
#include <cstring>

namespace nexiagl {
constexpr unsigned maxEdge = 4096;

inline void FillBlack(unsigned char* p, unsigned count) {
    const unsigned char black[] = {0,0,0,255};
    for (unsigned x=0; x<count; ++x) std::memcpy(p+4*x,black,4);
}

// All extents are nonzero, bounded by maxEdge and checked by Uploader.
inline bool ExpandRows(unsigned char* dst, unsigned width, unsigned height,
                       const unsigned char* src, unsigned sw, unsigned sh,
                       unsigned stride, bool flip) {
    unsigned w=width,h=height;
    if (w*sh > h*sw) w=h*sw/sh;
    else h=w*sh/sw;
    if (!w || !h) return false;
    const unsigned left=(width-w)/2, top=(height-h)/2, pitch=4*width;
    uint16_t index[maxEdge];
    if (w!=sw && w!=4*sw)
        for (unsigned x=0;x<w;++x) index[x]=uint16_t((2*x+1)*sw/(2*w));
    FillBlack(dst, top*width);
    unsigned prev=sh;
    for (unsigned y=0;y<h;++y) {
        auto row=dst+(y+top)*pitch;
        unsigned sy=(2*y+1)*sh/(2*h);
        if (flip) sy=sh-1-sy;
        // The first row of a run is already in display order. Duplicate it
        // with one bulk copy instead of repeating the horizontal conversion.
        if (sy==prev) {
            std::memcpy(row,row-pitch,pitch);
            continue;
        }
        prev=sy;
        const auto from=src+size_t(sy)*stride;
        FillBlack(row,left);
        auto to=row+left*4;
        if (w==sw) std::memcpy(to,from,sw*4);
        else if (w==4*sw) {
            for (unsigned x=0;x<sw;++x) {
                uint32_t p;
                std::memcpy(&p,from+4*x,4);
                const uint32_t block[4]={p,p,p,p};
                std::memcpy(to+16*x,block,16);
            }
        } else {
            for (unsigned x=0;x<w;++x) std::memcpy(to+4*x,from+4*index[x],4);
        }
        FillBlack(to+4*w,width-left-w);
    }
    FillBlack(dst+pitch*(top+h),(height-top-h)*width);
    return true;
}

// Only a yes/no answer leaves this call. Inspect before adding the overlay
// or pointer. Ignore alpha and nearly black values, including dark clears.
inline bool HasLitSample(const unsigned char* data, unsigned w, unsigned h, unsigned stride) {
    const unsigned stepY=h/36+1, stepX=w/64+1;
    for (unsigned y=stepY/2;y<h;y+=stepY)
        for (unsigned x=stepX/2;x<w;x+=stepX) {
            auto p=data+size_t(y)*stride+4*x;
            if ((p[0]|p[1]|p[2])>=16) return true;
        }
    return false;
}
}
