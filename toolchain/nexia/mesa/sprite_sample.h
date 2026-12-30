// SPDX-License-Identifier: MIT
// A normalized, edge-clamped 2D sprite with no mip levels and identical
// min/mag filtering needs neither LOD calculation nor border setup.
// Preserve the existing texture cache, formats, interpolation and tile seams.
static inline bool
nexia_sample(const struct sp_sampler_view *v, const struct sp_sampler *s,
             const float u[4], const float t[4], const int8_t offset[3],
             enum tgsi_sampler_control control, float rgba[4][4])
{
   if (control != TGSI_SAMPLER_LOD_NONE || !v->base.texture ||
       v->base.target != PIPE_TEXTURE_2D || v->need_swizzle ||
       s->base.unnormalized_coords || s->base.min_mip_filter != PIPE_TEX_MIPFILTER_NONE ||
       s->base.compare_mode != PIPE_TEX_COMPARE_NONE || s->base.max_anisotropy > 1 ||
       s->base.wrap_s != PIPE_TEX_WRAP_CLAMP_TO_EDGE || s->base.wrap_t != PIPE_TEX_WRAP_CLAMP_TO_EDGE ||
       s->base.min_img_filter != s->base.mag_img_filter || !offset ||
       offset[0] || offset[1] || offset[2])
      return false;

   union tex_tile_address a;
   a.value = 0;
   a.bits.level = v->base.u.tex.first_level;
   a.bits.z = v->base.u.tex.first_layer;
   const int w = u_minify(v->base.texture->width0, a.bits.level);
   const int h = u_minify(v->base.texture->height0, a.bits.level);
   for (unsigned p=0; p<4; ++p) {
      if (!(u[p] >= -65536.0f && u[p] <= 65536.0f && t[p] >= -65536.0f && t[p] <= 65536.0f))
         return false;
      int x, y;
      if (s->base.min_img_filter == PIPE_TEX_FILTER_NEAREST) {
         wrap_nearest_clamp_to_edge(u[p], w, 0, &x);
         wrap_nearest_clamp_to_edge(t[p], h, 0, &y);
         const float *pixel = get_texel_2d_no_border(v,a,x,y);
         for (unsigned c=0; c<4; ++c) rgba[c][p]=pixel[c];
      } else if (s->base.min_img_filter == PIPE_TEX_FILTER_LINEAR) {
         int r, b;
         float dx, dy;
         wrap_linear_clamp_to_edge(u[p], w, 0, &x, &r, &dx);
         wrap_linear_clamp_to_edge(t[p], h, 0, &y, &b, &dy);
         const float *texels[4];
         if (r==x+1 && b==y+1 && (x+1)%TEX_TILE_SIZE && (y+1)%TEX_TILE_SIZE)
            get_texel_quad_2d_no_border_single_tile(v,a,x,y,texels);
         else
            get_texel_quad_2d_no_border(v,a,x,y,r,b,texels);
         for (unsigned c=0; c<4; ++c)
            rgba[c][p]=lerp_2d(dx,dy,texels[0][c],texels[1][c],texels[2][c],texels[3][c]);
      } else return false;
   }
   return true;
}
