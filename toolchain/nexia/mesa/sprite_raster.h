// SPDX-License-Identifier: MIT
// Included from sp_setup.c after the primitive setup structures. Preserve
// softpipe's vertex shaders, clipping, culling and exact span boundaries.
// This path handles just simple, single-target affine 2D triangles.
// Only two activity flags are exposed. No texture, primitive or guest data.
static unsigned nx_activity;
__declspec(dllexport) unsigned NexiaTakeSpriteFlags(void)
{
   return __atomic_exchange_n(&nx_activity,0u,__ATOMIC_RELAXED);
}

static bool
nx_affine(const struct setup_context *setup, unsigned slot, float *divisor)
{
   if (slot >= setup->softpipe->fs_variant->info.num_inputs) return false;
   const unsigned type = setup->softpipe->setup_info.attrib[slot].interp;
   if (type == SP_INTERP_CONSTANT || type == SP_INTERP_LINEAR) {
      *divisor = 1.f;
      return true;
   }
   if (type != SP_INTERP_PERSPECTIVE || setup->posCoef.dadx[3] != 0.f ||
       setup->posCoef.dady[3] != 0.f || !(setup->posCoef.a0[3] > 0.f))
      return false;
   *divisor = setup->posCoef.a0[3];
   return true;
}

static bool
nx_coordinates(const struct tgsi_interp_coef *coef, unsigned c, float w, struct nx_plane *p)
{
   p->origin = coef->a0[c]/w;
   p->dx = coef->dadx[c]/w;
   p->dy = coef->dady[c]/w;
   return fabsf(p->origin) + 4096.f*(fabsf(p->dx)+fabsf(p->dy)) < 65536.f;
}

static bool
nx_prepare_sprite(struct setup_context *setup)
{
   struct softpipe_context *sp = setup->softpipe;
   const struct tgsi_exec_machine *m = sp->fs_machine;
   const struct pipe_depth_stencil_alpha_state *d = sp->depth_stencil;
   if (!m || !m->nexia_sprite || !d || d->depth_enabled || d->depth_bounds_test ||
       d->alpha_enabled || d->stencil[0].enabled || d->stencil[1].enabled ||
       sp->active_query_count || sp->active_statistics_queries ||
       sp->framebuffer.nr_cbufs != 1 || sp->framebuffer.viewmask ||
       sp->framebuffer.width > 4096 || sp->framebuffer.height > 4096 ||
       sp->viewport_index_slot > 0 || sp->layer_slot > 0 ||
       sp->fs_variant->info.output_semantic_name[0] != TGSI_SEMANTIC_COLOR ||
       sp->fs_variant->info.output_semantic_index[0] != 0)
      return false;
   struct pipe_surface *surface = sp->framebuffer.cbufs[0];
   struct softpipe_tile_cache *tc = sp->cbuf_cache[0];
   if (!surface || !tc || tc->surface != surface || tc->num_maps != 1 ||
       !tc->transfer[0] || !tc->transfer_map[0] || surface->nr_samples > 1 ||
       surface->texture->nr_samples > 1 || surface->format != PIPE_FORMAT_R8G8B8A8_UNORM ||
       surface->width < sp->framebuffer.width || surface->height < sp->framebuffer.height ||
       tc->transfer[0]->stride < 4u * surface->width)
      return false;
   const struct pipe_blend_state *blend = sp->blend;
   if (!blend || blend->logicop_enable || blend->alpha_to_coverage || blend->alpha_to_one ||
       blend->advanced_blend_func || blend->rt[0].colormask != 15)
      return false;
   const struct pipe_rt_blend_state *b = &blend->rt[0];
   struct nx_sprite *s = &setup->nx_sprite;
   s->blend = NX_COPY;
   if (b->blend_enable) {
      if (b->rgb_func != PIPE_BLEND_ADD || b->alpha_func != PIPE_BLEND_ADD ||
          b->rgb_src_factor != b->alpha_src_factor || b->rgb_dst_factor != b->alpha_dst_factor ||
          (b->rgb_src_factor != PIPE_BLENDFACTOR_ONE && b->rgb_src_factor != PIPE_BLENDFACTOR_SRC_ALPHA))
         return false;
      const bool alpha = b->rgb_src_factor == PIPE_BLENDFACTOR_SRC_ALPHA;
      if (b->rgb_dst_factor == PIPE_BLENDFACTOR_INV_SRC_ALPHA)
         s->blend = alpha ? NX_ALPHA : NX_PREMULTIPLIED;
      else if (b->rgb_dst_factor == PIPE_BLENDFACTOR_ONE)
         s->blend = alpha ? NX_ALPHA_ADD : NX_ADD;
      else if (b->rgb_dst_factor != PIPE_BLENDFACTOR_ZERO || alpha) return false;
   }

   if (m->nexia_sprite == 2) {
      for (unsigned i=0;i<4;++i) { s->tint[i]=1.f; s->dx[i]=s->dy[i]=0.f; }
   } else {
      const unsigned slot = m->nexia_color;
      float w;
      if (!nx_affine(setup,slot,&w)) return false;
      const struct tgsi_interp_coef *p = &setup->coef[slot];
      for (unsigned i=0;i<4;++i) {
         s->tint[i] = p->a0[i]/w;
         s->dx[i] = p->dadx[i]/w;
         s->dy[i] = p->dady[i]/w;
      }
   }
   s->texture = NULL;
   if (m->nexia_sprite != 1) {
      const unsigned slot = m->nexia_uv;
      float w;
      if (!nx_affine(setup,slot,&w) || !nx_coordinates(&setup->coef[slot],0,w,&s->u) ||
          !nx_coordinates(&setup->coef[slot],1,w,&s->v)) return false;
      const unsigned unit = m->nexia_sampler;
      const struct pipe_sampler_view *view = sp->sampler_views[PIPE_SHADER_FRAGMENT][unit];
      const struct pipe_sampler_state *sampler = sp->samplers[PIPE_SHADER_FRAGMENT][unit];
      if (!view || !sampler || view->target != PIPE_TEXTURE_2D || !view->texture ||
          view->texture == surface->texture || view->texture->target != PIPE_TEXTURE_2D ||
          view->texture->nr_samples > 1 || view->is_tex2d_from_buf ||
          view->u.tex.first_layer || view->u.tex.first_level ||
          (view->format != PIPE_FORMAT_R8G8B8A8_UNORM && view->format != PIPE_FORMAT_B8G8R8A8_UNORM) ||
          view->swizzle_r != PIPE_SWIZZLE_X || view->swizzle_g != PIPE_SWIZZLE_Y ||
          view->swizzle_b != PIPE_SWIZZLE_Z || view->swizzle_a != PIPE_SWIZZLE_W ||
          sampler->unnormalized_coords || sampler->compare_mode != PIPE_TEX_COMPARE_NONE ||
          sampler->max_anisotropy > 1 || sampler->min_img_filter != sampler->mag_img_filter ||
          (sampler->min_mip_filter != PIPE_TEX_MIPFILTER_NONE && view->u.tex.last_level) ||
          (sampler->min_img_filter != PIPE_TEX_FILTER_NEAREST && sampler->min_img_filter != PIPE_TEX_FILTER_LINEAR) ||
          (sampler->wrap_s != PIPE_TEX_WRAP_CLAMP_TO_EDGE && sampler->wrap_s != PIPE_TEX_WRAP_REPEAT) ||
          (sampler->wrap_t != PIPE_TEX_WRAP_CLAMP_TO_EDGE && sampler->wrap_t != PIPE_TEX_WRAP_REPEAT))
         return false;
      struct softpipe_resource *r = softpipe_resource(view->texture);
      if (r->dt || !r->data || r->userBuffer || r->level_offset[0] ||
          !r->base.width0 || !r->base.height0 || r->base.width0 > 16384 || r->base.height0 > 16384 ||
          r->stride[0] < 4*r->base.width0 || (uint64_t)r->stride[0]*r->base.height0 > r->img_stride[0])
         return false;
      s->texture = (const uint8_t *)r->data;
      s->width = r->base.width0;
      s->height = r->base.height0;
      s->pitch = r->stride[0];
      s->bgra = view->format == PIPE_FORMAT_B8G8R8A8_UNORM;
      s->linear = sampler->min_img_filter == PIPE_TEX_FILTER_LINEAR;
      s->repeat_s = sampler->wrap_s == PIPE_TEX_WRAP_REPEAT;
      s->repeat_t = sampler->wrap_t == PIPE_TEX_WRAP_REPEAT;
   }
   s->output = (uint8_t *)tc->transfer_map[0];
   s->output_stride = tc->transfer[0]->stride;
   setup->nx_count = setup->nx_pixels = 0;
   return true;
}

struct nx_batch { const struct setup_context *setup; unsigned start, step; };

static void
nx_rows(void *arg, void *data, int index)
{
   const struct nx_batch *batch = arg;
   const struct setup_context *setup = batch->setup;
   (void)data;
   (void)index;
   // Interleaved lines distribute even long, tapering triangles uniformly.
   for (unsigned i=batch->start; i<setup->nx_count; i+=batch->step)
      nx_render_row(&setup->nx_sprite,setup->nx_rows[i]);
}

static void
nx_finish_sprite(struct setup_context *setup)
{
   if (!setup->nx_count) return;
   struct softpipe_tile_cache *tc = setup->softpipe->cbuf_cache[0];
   // Make pending clears and regular GL draws visible. Fetching any tile,
   // clearing or rebinding the target invalidates this coherence flag.
   if (!tc->nx_direct) {
      sp_flush_tile_cache(tc);
      tc->nx_direct = true;
   }
   if (setup->nx_pixels >= 65536 && !setup->nx_tried) {
      setup->nx_tried = true;
      setup->nx_parallel = util_queue_init(&setup->nx_queue,"sprite",3,3,0,NULL);
   }
   const unsigned n = setup->nx_parallel && setup->nx_pixels >= 65536 ? 4 : 1;
   const unsigned activity = n > 1 ? 3u : 1u;
   if ((__atomic_load_n(&nx_activity,__ATOMIC_RELAXED) & activity) != activity)
      __atomic_fetch_or(&nx_activity,activity,__ATOMIC_RELAXED);
   struct nx_batch batch[4];
   struct util_queue_fence fence[3];
   for (unsigned i=0;i<n;++i) {
      batch[i] = (struct nx_batch){setup,i,n};
      if (i+1<n) {
         util_queue_fence_init(&fence[i]);
         util_queue_add_job(&setup->nx_queue,&batch[i],&fence[i],nx_rows,NULL,0);
      } else nx_rows(&batch[i],NULL,0);
   }
   // Complete this primitive before GL can change state, reuse either
   // resource, or blend another primitive over these pixels.
   for (unsigned i=0;i+1<n;++i) {
      util_queue_fence_wait(&fence[i]);
      util_queue_fence_destroy(&fence[i]);
   }
}
