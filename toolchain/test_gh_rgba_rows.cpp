// Check the full display image against a scalar pixel-center sampler before
// any overlay or mouse cursor can hide an otherwise black frame.
#include "gl/presentation/rgba_rows.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

using PixelByte = unsigned char;

static void Compare(unsigned sw, unsigned sh, unsigned width, unsigned height, unsigned padding)
{
    // Use exactly the input length permitted by the uploader. Padding on
    // intermediate rows is deliberately distinct and the final row has none.
    const unsigned stride = sw*4 + padding;
    std::vector<PixelByte> src((sh-1)*stride + 4*sw, 0xe9);
    for (unsigned y=0; y<sh; ++y) {
        for (unsigned x=0; x<sw; ++x) {
            PixelByte* p = src.data()+stride*y+4*x;
            p[0] = PixelByte(3*x+11*y+19);
            p[1] = PixelByte(x+5*y+33);
            p[2] = PixelByte(13*x+y+71);
            p[3] = PixelByte(7*x+3*y+2);
        }
    }
    const auto original = src;
    const unsigned w = std::min(width,height*sw/sh), h = std::min(height,width*sh/sw);
    const unsigned left = (width-w)/2, top = (height-h)/2;
    constexpr unsigned guard = 17;
    for (bool flip : {false,true}) {
        // Sentinel bytes on both sides catch writes to the wrong pitch.
        std::vector<PixelByte> out(width*height*4+guard*2,0xc7);
        auto expected = out;
        const bool ok = nexiagl::ExpandRows(out.data()+guard,width,height,src.data(),sw,sh,stride,flip);
        assert(ok == bool(w && h));
        assert(src == original);
        if (ok) {
            for (unsigned y=0; y<height; ++y) {
                for (unsigned x=0; x<width; ++x) {
                    PixelByte* pixel = expected.data()+guard+4*(width*y+x);
                    if (x<left || x>=left+w || y<top || y>=top+h) {
                        pixel[0]=pixel[1]=pixel[2]=0;
                        pixel[3]=255;
                        continue;
                    }
                    const unsigned sx=unsigned((x-left+0.5)*sw/w);
                    const unsigned sy=unsigned((y-top+0.5)*sh/h);
                    const unsigned from=(flip ? sh-1-sy : sy)*stride+4*sx;
                    for (unsigned c=0; c<4; ++c) pixel[c]=src[from+c];
                }
            }
        }
        assert(out == expected);
    }
}

static void CheckLight()
{
    constexpr unsigned w=480,h=270,stride=w*4+13;
    std::vector<PixelByte> image(stride*h,255);
    for (unsigned y=0;y<h;++y)
        for (unsigned x=0;x<w;++x)
            std::fill_n(image.data()+y*stride+x*4,3,0);
    auto lit = [&]{return nexiagl::HasLitSample(image.data(),w,h,stride);};
    assert(!lit()); // Ignore opaque alpha and bright padding.
    for (unsigned y=0;y<h;++y)
        for (unsigned x=0;x<w;++x)
            std::fill_n(image.data()+y*stride+x*4,3,15);
    assert(!lit());
    // Place a small lit rectangle away from the first row and column.
    // Test each channel independently, including a completely clear alpha.
    for (unsigned channel=0; channel<3; ++channel) {
        for (unsigned y=h-16;y<h;++y) for (unsigned x=w-16;x<w;++x) {
            PixelByte* p=image.data()+y*stride+x*4;
            std::fill_n(p,4,0);
            p[channel]=16;
        }
        assert(lit());
    }
    const PixelByte clear[] = {0,0,0,255}, white[] = {255,255,255,0};
    assert(!nexiagl::HasLitSample(clear,1,1,4));
    assert(nexiagl::HasLitSample(white,1,1,4));
}

int main()
{
    Compare(480,270,1920,1080,0);
    Compare(480,270,1920,1080,7);
    Compare(384,216,1920,1080,3);
    Compare(640,360,1920,1080,5);
    Compare(960,540,1920,1080,0);
    Compare(480,270,1920,1201,1); // asymmetric horizontal bars
    Compare(4,3,19,12,5);         // 4x width plus odd side bars
    Compare(13,7,13,7,3);
    Compare(11,19,11,32,1);
    Compare(7,5,17,23,0);
    Compare(159,83,12,7,9);
    Compare(1,1,7,1,0);
    Compare(nexiagl::maxEdge,1,1,1,0); // collapsed height must fail cleanly
    Compare(1,nexiagl::maxEdge,1,1,0);
    Compare(257,3,nexiagl::maxEdge,51,7);
    Compare(3,257,51,nexiagl::maxEdge,2);
    std::mt19937 sample(0x7a73);
    for (int i=0;i<240;++i) {
        const unsigned sw=sample()%103+1, sh=sample()%89+1;
        const unsigned w=sample()%171+1, h=sample()%137+1;
        Compare(sw,sh,w,h,sample()%16);
    }
    CheckLight();
    std::puts("GL RGBA output, pixel sampling, row bounds, letterbox and black-frame checks passed");
}
