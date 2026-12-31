// SPDX-License-Identifier: MIT
// Rasterize only the clipped rows of an affine RGBA8 sprite. The packed
// source stays immutable until the last worker returns to the draw thread.
#pragma once
#include <emmintrin.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

enum nx_blend { NX_COPY, NX_PREMULTIPLIED, NX_ALPHA, NX_ADD, NX_ALPHA_ADD };

struct nx_plane { float origin, dx, dy; };
struct nx_row { uint16_t x0, x1, y; };
struct nx_sprite {
   uint8_t *output;
   const uint8_t *texture;
   unsigned output_stride, pitch, width, height;
   struct nx_plane u, v;
   float tint[4], dx[4], dy[4];
   enum nx_blend blend;
   bool linear, repeat_s, repeat_t, bgra;
};

struct nx_axis { int first, next; float weight; };

static inline struct nx_axis
nx_axis_sample(float v, int size, bool repeat, bool linear)
{
   // Coefficients and their output range are checked before rasterizing.
   if (repeat) v -= floorf(v);
   float t = v * (float)size;
   if (linear) t -= .5f;
   if (!repeat && t <= 0.f) return (struct nx_axis){0,0,0.f};
   if (!repeat && t >= (float)(size-1)) return (struct nx_axis){size-1,size-1,0.f};
   int i = (int)t;
   if (t < 0.f) --i;
   const float weight = t - (float)i;
   if (i < 0) i = size - 1;
   if (i >= size) i = 0;
   return (struct nx_axis){i, i+1 < size ? i+1 : 0, weight};
}

static inline __m128
nx_unpack(const uint8_t *pixel)
{
   int v;
   memcpy(&v,pixel,4);
   const __m128i lo = _mm_unpacklo_epi8(_mm_cvtsi32_si128(v),_mm_setzero_si128());
   return _mm_cvtepi32_ps(_mm_unpacklo_epi16(lo,_mm_setzero_si128()));
}

static inline __m128
nx_mix(__m128 a, __m128 b, float weight)
{
   return _mm_add_ps(a,_mm_mul_ps(_mm_sub_ps(b,a),_mm_set1_ps(weight)));
}

static inline __m128
nx_fetch(const struct nx_sprite *s, struct nx_axis x, struct nx_axis y)
{
   const uint8_t *a = s->texture + y.first*s->pitch;
   __m128 texel = nx_unpack(a + 4*x.first);
   if (s->linear) {
      const uint8_t *b = s->texture + y.next*s->pitch;
      texel = nx_mix(nx_mix(texel,nx_unpack(a+4*x.next),x.weight),
                     nx_mix(nx_unpack(b+4*x.first),nx_unpack(b+4*x.next),x.weight),y.weight);
   }
   if (s->bgra) texel = _mm_shuffle_ps(texel,texel,_MM_SHUFFLE(3,0,1,2));
   return texel;
}

static inline void
nx_store(uint8_t *out, __m128 src, enum nx_blend blend)
{
   const __m128 zero = _mm_setzero_ps();
   const __m128 full = _mm_set1_ps(255.f);
   src = _mm_min_ps(full,_mm_max_ps(zero,src));
   if (blend != NX_COPY) {
      __m128 dest = nx_unpack(out);
      const __m128 a = _mm_mul_ps(_mm_shuffle_ps(src,src,_MM_SHUFFLE(3,3,3,3)),_mm_set1_ps(1.f/255.f));
      if (blend == NX_ALPHA || blend == NX_ALPHA_ADD) src = _mm_mul_ps(src,a);
      if (blend == NX_ALPHA || blend == NX_PREMULTIPLIED)
         dest = _mm_mul_ps(dest,_mm_sub_ps(_mm_set1_ps(1.f),a));
      src = _mm_add_ps(src,dest);
   }
   // Round explicitly, independent of the calling thread's rounding mode.
   const __m128i packed = _mm_cvttps_epi32(_mm_add_ps(src,_mm_set1_ps(.5f)));
   const __m128i half = _mm_packs_epi32(packed,packed);
   const int word = _mm_cvtsi128_si32(_mm_packus_epi16(half,half));
   memcpy(out,&word,4);
}

static inline void
nx_render_row(const struct nx_sprite *s, const struct nx_row row)
{
   const float y = (float)row.y;
   uint8_t *out = s->output + row.y*s->output_stride + row.x0*4;
   const __m128 tint = _mm_add_ps(_mm_loadu_ps(s->tint),_mm_mul_ps(_mm_set1_ps(y),_mm_loadu_ps(s->dy)));
   const __m128 dx = _mm_loadu_ps(s->dx);
   const float u0 = s->u.origin + y*s->u.dy;
   const float v0 = s->v.origin + y*s->v.dy;
   const bool horizontal = s->v.dx == 0.f;
   struct nx_axis b = {0};
   if (s->texture && horizontal)
      b = nx_axis_sample(v0,s->height,s->repeat_t,s->linear);
   for (unsigned x=row.x0;x<row.x1;++x,out+=4) {
      __m128 color = _mm_add_ps(tint,_mm_mul_ps(dx,_mm_set1_ps((float)x)));
      if (s->texture) {
         struct nx_axis a = nx_axis_sample(u0 + (float)x*s->u.dx,s->width,s->repeat_s,s->linear);
         if (!horizontal) b = nx_axis_sample(v0 + (float)x*s->v.dx,s->height,s->repeat_t,s->linear);
         color = _mm_mul_ps(color,nx_fetch(s,a,b));
      } else {
         color = _mm_mul_ps(color,_mm_set1_ps(255.f));
      }
      nx_store(out,color,s->blend);
   }
}
