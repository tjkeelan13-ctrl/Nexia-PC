// SPDX-License-Identifier: MIT
// Classify a complete TGSI fragment program once at bind time. Use the
// existing interpolants and sampler. Unsupported programs stay on TGSI.
static bool
nexia_direct(const struct tgsi_src_register *s)
{
   return !s->Indirect && !s->Dimension && !s->Absolute && !s->Negate && s->Index >= 0;
}

static bool
nexia_identity(const struct tgsi_src_register *s)
{
   return nexia_direct(s) && s->SwizzleX == TGSI_SWIZZLE_X && s->SwizzleY == TGSI_SWIZZLE_Y &&
          s->SwizzleZ == TGSI_SWIZZLE_Z && s->SwizzleW == TGSI_SWIZZLE_W;
}

static void
nexia_classify(struct tgsi_exec_machine *m)
{
   unsigned n = m->NumInstructions;
   const struct tgsi_full_instruction *ins = m->Instructions;
   if (m->ShaderType != PIPE_SHADER_FRAGMENT || m->NumOutputs != 1 || n < 2 || n > 4 ||
       ins[n - 1].Instruction.Opcode != TGSI_OPCODE_END)
      return;
   --n;
   for (unsigned i = 0; i < n; ++i) {
      const struct tgsi_instruction *op = &ins[i].Instruction;
      const struct tgsi_dst_register *dst = &ins[i].Dst[0].Register;
      if (op->Saturate || op->Label || op->Memory || op->NumDstRegs != 1 ||
          dst->Indirect || dst->Dimension || dst->WriteMask != TGSI_WRITEMASK_XYZW || dst->Index < 0)
         return;
      if (i == n - 1) {
         if (dst->File != TGSI_FILE_OUTPUT || dst->Index != 0) return;
      } else if (dst->File != TGSI_FILE_TEMPORARY) return;
   }
   // Some compilers emit a final temporary-to-output move.
   if (n > 1 && ins[n - 1].Instruction.Opcode == TGSI_OPCODE_MOV) {
      const struct tgsi_src_register *s = &ins[n - 1].Src[0].Register;
      if (ins[n - 1].Instruction.NumSrcRegs != 1 || !nexia_identity(s) ||
          s->File != TGSI_FILE_TEMPORARY || s->Index != ins[n - 2].Dst[0].Register.Index)
         return;
      --n;
   }
   const struct tgsi_src_register *uv = &ins[0].Src[0].Register;
   if (!nexia_direct(uv) || uv->File != TGSI_FILE_INPUT || uv->Index >= PIPE_MAX_SHADER_INPUTS)
      return;
   if (n == 1 && ins[0].Instruction.Opcode == TGSI_OPCODE_MOV &&
       ins[0].Instruction.NumSrcRegs == 1 && nexia_identity(uv)) {
      m->nexia_color = uv->Index;
      m->nexia_sprite = 1;
      return;
   }
   const struct tgsi_src_register *sampler = &ins[0].Src[1].Register;
   if (n > 2 || ins[0].Instruction.Opcode != TGSI_OPCODE_TEX ||
       ins[0].Instruction.NumSrcRegs != 2 || !ins[0].Instruction.Texture ||
       ins[0].Texture.Texture != TGSI_TEXTURE_2D || ins[0].Texture.NumOffsets ||
       uv->SwizzleX != TGSI_SWIZZLE_X || uv->SwizzleY != TGSI_SWIZZLE_Y ||
       !m->Sampler || !nexia_direct(sampler) || sampler->File != TGSI_FILE_SAMPLER ||
       sampler->Index >= PIPE_MAX_SAMPLERS || sampler->Index >= PIPE_MAX_SHADER_SAMPLER_VIEWS)
      return;
   if (n == 2) {
      if (ins[1].Instruction.Opcode != TGSI_OPCODE_MUL || ins[1].Instruction.NumSrcRegs != 2)
         return;
      const unsigned t = ins[1].Src[0].Register.File == TGSI_FILE_TEMPORARY ? 0 : 1;
      const struct tgsi_src_register *tex = &ins[1].Src[t].Register;
      const struct tgsi_src_register *color = &ins[1].Src[1-t].Register;
      if (tex->File != TGSI_FILE_TEMPORARY || tex->Index != ins[0].Dst[0].Register.Index ||
          !nexia_identity(tex) || color->File != TGSI_FILE_INPUT ||
          !nexia_identity(color) || color->Index >= PIPE_MAX_SHADER_INPUTS)
         return;
      m->nexia_color = color->Index;
   }
   m->nexia_uv = uv->Index;
   m->nexia_sampler = sampler->Index;
   m->nexia_sprite = n == 1 ? 2 : 3;
}

static inline void
nexia_shade(struct tgsi_exec_machine *m)
{
   if (m->nexia_sprite == 1) {
      m->Outputs[0] = m->Inputs[m->nexia_color];
      return;
   }
   const struct tgsi_exec_vector *uv = &m->Inputs[m->nexia_uv];
   const int8_t offsets[3] = {0};
   float rgba[4][4];
   m->Sampler->get_samples(m->Sampler, m->nexia_sampler, m->nexia_sampler,
                           uv->xyzw[0].f, uv->xyzw[1].f, ZeroVec.f, ZeroVec.f, ZeroVec.f,
                           NULL, offsets, TGSI_SAMPLER_LOD_NONE, rgba);
   if (m->nexia_sprite == 3) {
      const struct tgsi_exec_vector *color = &m->Inputs[m->nexia_color];
      for (unsigned c = 0; c < 4; ++c)
         for (unsigned p = 0; p < 4; ++p)
            rgba[c][p] *= color->xyzw[c].f[p];
   }
   memcpy(&m->Outputs[0], rgba, sizeof(rgba));
}
