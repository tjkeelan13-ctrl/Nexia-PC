// SPDX-License-Identifier: MIT
// Host fixture for the TGSI sprite classifier and its four-pixel executor.
// Model the fields they consume so the check runs without building Mesa.
#include <assert.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum pipe_shader_type { PIPE_SHADER_VERTEX, PIPE_SHADER_FRAGMENT };
enum tgsi_sampler_control { TGSI_SAMPLER_LOD_NONE };
enum {
   TGSI_FILE_CONSTANT = 1, TGSI_FILE_INPUT, TGSI_FILE_OUTPUT, TGSI_FILE_TEMPORARY, TGSI_FILE_SAMPLER,
   TGSI_OPCODE_MOV = 1, TGSI_OPCODE_MUL = 7, TGSI_OPCODE_ADD = 8, TGSI_OPCODE_KILL = 39,
   TGSI_OPCODE_TEX = 52, TGSI_OPCODE_TXP = 54, TGSI_OPCODE_END = 117, TGSI_OPCODE_STORE = 162,
   TGSI_TEXTURE_2D = 2, TGSI_TEXTURE_SHADOW2D = 7,
   TGSI_SWIZZLE_X = 0, TGSI_SWIZZLE_Y, TGSI_SWIZZLE_Z, TGSI_SWIZZLE_W,
   TGSI_WRITEMASK_XYZW = 15,
   PIPE_MAX_SHADER_INPUTS = 32, PIPE_MAX_SAMPLERS = 32, PIPE_MAX_SHADER_SAMPLER_VIEWS = 128
};
struct tgsi_src_register {
   unsigned File:4, Indirect:1, Dimension:1;
   int Index:16;
   unsigned SwizzleX:2, SwizzleY:2, SwizzleZ:2, SwizzleW:2, Absolute:1, Negate:1;
};
struct tgsi_dst_register {
   unsigned File:4, WriteMask:4, Indirect:1, Dimension:1;
   int Index:16;
};
struct tgsi_instruction {
   unsigned Opcode:8, Saturate:1, NumDstRegs:2, NumSrcRegs:4, Label:1, Texture:1, Memory:1;
};
struct tgsi_full_instruction {
   struct tgsi_instruction Instruction;
   struct { unsigned Texture:8, NumOffsets:4; } Texture;
   struct { struct tgsi_dst_register Register; } Dst[2];
   struct { struct tgsi_src_register Register; } Src[5];
};
union tgsi_exec_channel { alignas(16) float f[4]; int32_t i[4]; uint32_t u[4]; };
struct tgsi_exec_vector { union tgsi_exec_channel xyzw[4]; };
static const union tgsi_exec_channel ZeroVec = {0};
struct tgsi_sampler {
   void (*get_samples)(struct tgsi_sampler *, unsigned, unsigned, const float[4],
                       const float[4], const float[4], const float[4], const float[4],
                       float[3][2][4], const int8_t[3], enum tgsi_sampler_control, float[4][4]);
};
struct tgsi_exec_machine {
   struct tgsi_exec_vector *Inputs, *Outputs;
   struct tgsi_sampler *Sampler;
   enum pipe_shader_type ShaderType;
   unsigned NumOutputs;
   struct tgsi_full_instruction *Instructions;
   unsigned NumInstructions, nexia_sprite, nexia_sampler, nexia_uv, nexia_color;
};

#include "sprite_exec.h"

enum { COLOR = 1, TEXTURE, MODULATED, UV_REG = 2, COLOR_REG = 4, UNIT = 5, TEMP = 7 };
static unsigned samples;

static float texel(unsigned c, float u, float v)
{
   return (c + 1) * 0.125f + u * 0.25f - v * 0.5f;
}

static void sample_quad(struct tgsi_sampler *sampler, unsigned view, unsigned unit,
                        const float s[4], const float t[4], const float r[4],
                        const float c0[4], const float c1[4], float derivs[3][2][4],
                        const int8_t offset[3], enum tgsi_sampler_control control, float rgba[4][4])
{
   ++samples;
   assert(sampler && view == UNIT && unit == UNIT && control == TGSI_SAMPLER_LOD_NONE);
   assert(!derivs && !offset[0] && !offset[1] && !offset[2]);
   for (unsigned p = 0; p < 4; ++p) {
      assert(!r[p] && !c0[p] && !c1[p]);
      for (unsigned c = 0; c < 4; ++c)
         rgba[c][p] = texel(c, s[p], t[p]);
   }
}

static struct tgsi_src_register src(unsigned file, int index)
{
   return (struct tgsi_src_register){.File = file, .Index = index,
      .SwizzleX = TGSI_SWIZZLE_X, .SwizzleY = TGSI_SWIZZLE_Y,
      .SwizzleZ = TGSI_SWIZZLE_Z, .SwizzleW = TGSI_SWIZZLE_W};
}

static struct tgsi_exec_machine program(struct tgsi_full_instruction ins[5],
                                        unsigned mode, bool copy, bool reverse)
{
   static struct tgsi_sampler sampler = {sample_quad};
   const unsigned last = (mode == MODULATED) + copy;
   memset(ins, 0, 5 * sizeof(*ins));
   for (unsigned i = 0; i <= last; ++i) {
      ins[i].Instruction = (struct tgsi_instruction){.Opcode = TGSI_OPCODE_MOV,
                                                     .NumDstRegs = 1, .NumSrcRegs = 1};
      ins[i].Dst[0].Register = (struct tgsi_dst_register){
         .File = i == last ? TGSI_FILE_OUTPUT : TGSI_FILE_TEMPORARY,
         .Index = i == last ? 0 : TEMP + i, .WriteMask = TGSI_WRITEMASK_XYZW};
   }
   ins[0].Src[0].Register = src(TGSI_FILE_INPUT, mode == COLOR ? COLOR_REG : UV_REG);
   if (mode != COLOR) {
      ins[0].Instruction.Opcode = TGSI_OPCODE_TEX;
      ins[0].Instruction.NumSrcRegs = 2;
      ins[0].Instruction.Texture = 1;
      ins[0].Texture.Texture = TGSI_TEXTURE_2D;
      ins[0].Src[1].Register = src(TGSI_FILE_SAMPLER, UNIT);
   }
   if (mode == MODULATED) {
      ins[1].Instruction.Opcode = TGSI_OPCODE_MUL;
      ins[1].Instruction.NumSrcRegs = 2;
      ins[1].Src[reverse].Register = src(TGSI_FILE_TEMPORARY, TEMP);
      ins[1].Src[!reverse].Register = src(TGSI_FILE_INPUT, COLOR_REG);
   }
   if (copy)
      ins[last].Src[0].Register = src(TGSI_FILE_TEMPORARY, TEMP + last - 1);
   ins[last + 1].Instruction.Opcode = TGSI_OPCODE_END;
   return (struct tgsi_exec_machine){.ShaderType = PIPE_SHADER_FRAGMENT, .NumOutputs = 1,
      .Instructions = ins, .NumInstructions = last + 2, .Sampler = mode == COLOR ? NULL : &sampler};
}

static void check_quad(unsigned mode, bool copy, bool reverse)
{
   struct tgsi_full_instruction ins[5];
   struct tgsi_exec_machine m = program(ins, mode, copy, reverse);
   struct tgsi_exec_vector inputs[COLOR_REG + 1] = {0}, outputs[2] = {0};
   m.Inputs = inputs;
   m.Outputs = outputs;
   nexia_classify(&m);
   assert(m.nexia_sprite == mode);
   if (mode != TEXTURE) assert(m.nexia_color == COLOR_REG);
   if (mode != COLOR) assert(m.nexia_uv == UV_REG && m.nexia_sampler == UNIT);

   // Change the interpolated inputs without rebinding. Every lane and channel
   // differs, including alpha and values outside the saturation interval.
   for (int q = 0; q < 2; ++q) {
      struct tgsi_exec_vector expected = {0};
      for (int p = 0; p < 4; ++p) {
         float u = (p + q) * 0.25f, v = (3 - p + q) * 0.125f;
         inputs[UV_REG].xyzw[0].f[p] = u;
         inputs[UV_REG].xyzw[1].f[p] = v;
         for (int c = 0; c < 4; ++c) {
            float color = (4*c + p - 3 + q) * 0.125f;
            inputs[COLOR_REG].xyzw[c].f[p] = color;
            float value = mode == COLOR ? color : texel(c, u, v);
            if (mode == MODULATED) value *= color;
            expected.xyzw[c].f[p] = value;
         }
      }
      struct tgsi_exec_vector before[COLOR_REG + 1];
      memcpy(before, inputs, sizeof(inputs));
      struct tgsi_exec_vector guard;
      memset(&guard, 0xa5, sizeof(guard));
      outputs[1] = guard;
      samples = 0;
      nexia_shade(&m);
      assert(samples == (mode != COLOR));
      assert(!memcmp(inputs, before, sizeof(inputs)));
      assert(!memcmp(outputs, &expected, sizeof(expected)));
      assert(!memcmp(outputs + 1, &guard, sizeof(guard)));
   }
}

static void check_fallback(void)
{
   struct tgsi_full_instruction ins[5];
   // Like bind_shader, reset the classifier for each new program.
#define REJECT(mode, change) do {                                           \
      struct tgsi_exec_machine m = program(ins, mode, true, false);          \
      change;                                                               \
      nexia_classify(&m);                                                   \
      assert(!m.nexia_sprite && #change);                                   \
   } while (0)
   REJECT(COLOR, m.ShaderType = PIPE_SHADER_VERTEX);
   REJECT(COLOR, m.NumOutputs = 2);
   REJECT(COLOR, m.NumInstructions = 1);
   REJECT(COLOR, ins[0].Src[0].Register.SwizzleW = TGSI_SWIZZLE_X);
   REJECT(COLOR, ins[0].Instruction.NumSrcRegs = 2);
   REJECT(TEXTURE, m.Sampler = NULL);
   REJECT(TEXTURE, ins[0].Instruction.Texture = 0);
   REJECT(TEXTURE, ins[0].Instruction.Opcode = TGSI_OPCODE_TXP);
   REJECT(TEXTURE, ins[0].Texture.Texture = TGSI_TEXTURE_SHADOW2D);
   REJECT(TEXTURE, ins[0].Texture.NumOffsets = 1);
   REJECT(TEXTURE, ins[0].Src[0].Register.SwizzleX = TGSI_SWIZZLE_Y);
   REJECT(TEXTURE, ins[0].Src[0].Register.SwizzleY = TGSI_SWIZZLE_X);
   REJECT(TEXTURE, ins[0].Src[0].Register.Index = PIPE_MAX_SHADER_INPUTS);
   REJECT(TEXTURE, ins[0].Src[1].Register.Index = PIPE_MAX_SAMPLERS);
   REJECT(TEXTURE, ins[0].Src[1].Register.Index = -1);
   REJECT(TEXTURE, ins[0].Src[1].Register.File = TGSI_FILE_CONSTANT);
   REJECT(MODULATED, m.NumInstructions = 5);
   REJECT(MODULATED, ins[3].Instruction.Opcode = TGSI_OPCODE_KILL);
   REJECT(MODULATED, ins[2].Instruction.Opcode = TGSI_OPCODE_STORE);
   REJECT(MODULATED, ins[1].Instruction.Opcode = TGSI_OPCODE_ADD);
   REJECT(MODULATED, ins[0].Dst[0].Register.File = TGSI_FILE_OUTPUT);
   REJECT(MODULATED, ins[2].Dst[0].Register.Index = 1);
   REJECT(MODULATED, ins[1].Src[0].Register.Index = TEMP + 1);
   REJECT(MODULATED, ins[1].Src[1].Register.Index = PIPE_MAX_SHADER_INPUTS);
   REJECT(MODULATED, ins[1].Src[1].Register.File = TGSI_FILE_CONSTANT);
   REJECT(MODULATED, ins[2].Src[0].Register.Index = TEMP);
   for (unsigned i = 0; i < 3; ++i) {
      REJECT(MODULATED, ins[i].Instruction.Saturate = 1);
      REJECT(MODULATED, ins[i].Instruction.Memory = 1);
      REJECT(MODULATED, ins[i].Instruction.Label = 1);
      REJECT(MODULATED, ins[i].Instruction.NumDstRegs = 2);
      REJECT(MODULATED, ins[i].Instruction.NumSrcRegs = 0);
      REJECT(MODULATED, ins[i].Dst[0].Register.Indirect = 1);
      REJECT(MODULATED, ins[i].Dst[0].Register.Dimension = 1);
      REJECT(MODULATED, ins[i].Dst[0].Register.WriteMask = 7);
      for (unsigned j = 0; j < (i == 2 ? 1u : 2u); ++j) {
         REJECT(MODULATED, ins[i].Src[j].Register.Indirect = 1);
         REJECT(MODULATED, ins[i].Src[j].Register.Dimension = 1);
         REJECT(MODULATED, ins[i].Src[j].Register.Absolute = 1);
         REJECT(MODULATED, ins[i].Src[j].Register.Negate = 1);
         if (i > 0) REJECT(MODULATED, ins[i].Src[j].Register.SwizzleZ = TGSI_SWIZZLE_W);
      }
   }
#undef REJECT
}

int main(void)
{
   for (int copy = 0; copy < 2; ++copy) {
      check_quad(COLOR, copy, false);
      check_quad(TEXTURE, copy, false);
      check_quad(MODULATED, copy, false);
      check_quad(MODULATED, copy, true);
   }
   check_fallback();
   puts("TGSI sprite execution and fallback checks passed");
   return 0;
}
