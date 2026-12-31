// SPDX-License-Identifier: MIT
// Independent RGBA8 reference. Use double precision, integer addressing of
// each tap and a scalar weighted sum, without the SIMD sampler or blender.
#include "sprite_rows.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static size_t tested;

static int address(int index, int extent, bool repeat)
{
   if (repeat) return ((index % extent) + extent) % extent;
   return index < 0 ? 0 : index >= extent ? extent - 1 : index;
}

static void reference(const struct nx_sprite *s, unsigned x, unsigned y, uint8_t dst[4])
{
   double tex[4] = {255,255,255,255};
   if (s->texture) {
      const double u = s->u.origin + (double)x*s->u.dx + (double)y*s->u.dy;
      const double v = s->v.origin + (double)x*s->v.dx + (double)y*s->v.dy;
      const double px = u*s->width - (s->linear ? .5 : 0);
      const double py = v*s->height - (s->linear ? .5 : 0);
      const int left = (int)floor(px), top = (int)floor(py);
      const int taps = s->linear ? 2 : 1;
      const double fx = s->linear ? px-left : 0, fy = s->linear ? py-top : 0;
      for (int c=0;c<4;c++) tex[c]=0;
      for (int j=0;j<taps;j++) for (int i=0;i<taps;i++) {
         const int a = address(left+i,s->width,s->repeat_s);
         const int b = address(top+j,s->height,s->repeat_t);
         const uint8_t *pixel = s->texture + b*s->pitch + 4*a;
         const double weight = (i ? fx : 1-fx) * (j ? fy : 1-fy);
         for (int c=0;c<4;c++)
            tex[c] += weight*pixel[s->bgra && !(c&1) ? 2-c : c];
      }
   }
   double src[4];
   for (int c=0;c<4;c++) {
      const double t = s->tint[c] + (double)x*s->dx[c] + (double)y*s->dy[c];
      src[c] = fmin(255,fmax(0,tex[c]*t));
   }
   const double alpha = src[3]/255;
   for (int c=0;c<4;c++) {
      double value=src[c];
      switch (s->blend) {
      case NX_COPY: break;
      case NX_PREMULTIPLIED: value += dst[c]*(1-alpha); break;
      case NX_ALPHA: value = src[c]*alpha + dst[c]*(1-alpha); break;
      case NX_ADD: value += dst[c]; break;
      case NX_ALPHA_ADD: value = src[c]*alpha + dst[c]; break;
      }
      dst[c]=(uint8_t)floor(fmin(255,value)+.5);
   }
}

static void pattern(uint8_t *p, size_t size, unsigned state)
{
   for (size_t i=0;i<size;i++) {
      state = state*1664525u + 1013904223u;
      p[i]=(uint8_t)(state>>24);
   }
}

static void verify(struct nx_sprite s, unsigned w, unsigned h, bool clipped)
{
   // Sentinel bytes on both sides, unaligned starts and padding after every row.
   const unsigned guard=19;
   s.output_stride=4*w+11;
   const size_t bytes=guard*2+s.output_stride*h;
   uint8_t *actual=malloc(bytes), *expected=malloc(bytes);
   assert(actual && expected);
   pattern(expected,bytes,31);
   memcpy(actual,expected,bytes);
   s.output=actual+guard;
   // Four interleaved row groups use the same shared texture and disjoint destinations.
   for (unsigned lane=0;lane<4;lane++) for (unsigned y=lane;y<h;y+=4) {
      const unsigned x0=clipped ? (5*y)%w : 0;
      const unsigned x1=clipped && y%4 ? x0 + (y*7)%(w-x0+1) : w;
      struct nx_row row = {(uint16_t)x0,(uint16_t)x1,(uint16_t)y};
      nx_render_row(&s,row);
      uint8_t *dst=expected+guard+y*s.output_stride;
      for (unsigned x=x0;x<x1;x++) {
         reference(&s,x,y,dst+4*x);
         ++tested;
      }
      const uint8_t *got=s.output+y*s.output_stride;
      // No rounding tolerance for out-of-span pixels or padding.
      assert(!memcmp(dst,got,4*x0));
      assert(!memcmp(dst+4*x1,got+4*x1,s.output_stride-4*x1));
      for (unsigned i=4*x0;i<4*x1;i++) {
         // Float blending may land on either side of a half-integer.
         const int tolerance = s.blend==NX_COPY && !s.linear ? 0 : 1;
         if (abs(got[i]-dst[i])>tolerance) {
            fprintf(stderr,"Blend %d at (%u,%u) channel %u got %u expected %u\n",
                    s.blend,i/4,y,i%4,got[i],dst[i]);
            abort();
         }
      }
   }
   assert(!memcmp(actual,expected,guard));
   assert(!memcmp(actual+bytes-guard,expected+bytes-guard,guard));
   free(actual);
   free(expected);
}

int main(void)
{
   static const unsigned sizes[][2]={{1,1},{1,7},{9,1},{3,5},{8,4},{17,33},{65,67}};
   // Exact fractions cover texel centers, ties, negative repeats and seams.
   static const struct nx_plane uv[][2]={
      {{0,1.f/8,0},{0,0,1.f/4}},
      {{1.f/16,1.f/8,0},{1.f/8,0,1.f/4}},
      {{2,-1.f/16,0},{1,0,-1.f/8}},
      {{-1,0,1.f/8},{2,-1.f/8,0}},
      {{-.25f,3.f/32,-1.f/16},{.75f,1.f/16,3.f/32}}
   };
   const struct nx_sprite color={
      .tint={-.125f,.75f,1.25f,.25f},
      .dx={1.f/16,-1.f/64,-1.f/32,1.f/32},
      .dy={1.f/64,1.f/32,1.f/64,-1.f/32}
   };
   for (int blend=NX_COPY;blend<=NX_ALPHA_ADD;blend++) {
      struct nx_sprite flat=color;
      flat.blend=(enum nx_blend)blend;
      verify(flat,29,17,true);
   }
   for (unsigned k=0;k<sizeof(sizes)/sizeof(*sizes);k++) {
      const unsigned w=sizes[k][0], h=sizes[k][1], pitch=4*w+7;
      uint8_t *pixels=malloc(3+pitch*h);
      assert(pixels);
      pattern(pixels,3+pitch*h,83+k);
      for (unsigned p=0;p<sizeof(uv)/sizeof(*uv);p++) for (unsigned flags=0;flags<16;flags++) {
         struct nx_sprite s=p ? color : (struct nx_sprite){.tint={1,1,1,1}};
         s.texture=pixels+3;
         s.pitch=pitch; s.width=w; s.height=h;
         s.linear=flags&1; s.repeat_s=flags&2; s.repeat_t=flags&4; s.bgra=flags&8;
         s.u=uv[p][0]; s.v=uv[p][1];
         for (int blend=NX_COPY;blend<=NX_ALPHA_ADD;blend++) {
            s.blend=(enum nx_blend)blend;
            verify(s,29,17,true);
         }
      }
      free(pixels);
   }
   // Check every channel of every pixel in a native-size frame.
   uint8_t texture[19*9];
   pattern(texture,sizeof(texture),457);
   struct nx_sprite native={
      .texture=texture,.pitch=19,.width=4,.height=9,
      .u={-.125f,1.f/1024,0},.v={-.25f,0,1.f/512},
      .tint={1,.75f,.5f,.875f},.blend=NX_PREMULTIPLIED,
      .repeat_s=true,.repeat_t=true,.linear=true
   };
   verify(native,1920,1080,false);
   printf("Sprite rows: %zu pixels passed scalar reference, all blend modes, clipped spans and native output.\n",tested);
}
