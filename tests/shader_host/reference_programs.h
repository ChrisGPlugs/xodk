// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Reference programs for tests/shader_host: NV_vertex_program 1.1 text and the microcode Mesa's NV_vertex_program encoder
// (vp20compiler, the encoder the samples used before the run-time assembler) made of it. The text of the first four is what
// NVIDIA's cgc 3.1 (-profile vp20) wrote for the triangle and mesh samples' former Cg shaders and two of Voxel9's
// xbox-xgu-examples (CC0); the last covers every NV_vertex_program 1.1 instruction vp20compiler encoded.

#pragma once

#include <cstdint>

struct ReferenceProgram {
    const char *name;
    const char *text;
    const uint32_t *words;
    uint32_t slots;
};

constexpr const char TRIANGLE_TEXT[] = R"(!!VP1.1
#vendor NVIDIA Corporation
#version 3.1.0.13
#profile vp20
#program main
#semantic main.m_viewport
#var float4 I.color : $vin.DIFFUSE : ATTR3 : 0 : 1
#var float4 I.position : $vin.POSITION : ATTR0 : 0 : 1
#var float4x4 m_viewport :  : c[0], 4 : 1 : 1
#var float4 main.col : $vout.COLOR : COL0 : -1 : 1
#var float4 main.pos : $vout.POSITION : HPOS : -1 : 1
MUL   R0, v[0].y, c[1];
MAD   R0, v[0].x, c[0], R0;
MAD   R0, v[0].z, c[2], R0;
ADD   R0, R0, c[3];
RCP   R1.x, R0.w;
MUL   o[HPOS].xyz, R0, R1.x;
MOV   o[COL0], v[3];
MOV   o[HPOS].w, R0;
END
# 8 instructions, 0 R-regs
)";

constexpr uint32_t TRIANGLE_WORDS[] = {
    0x00000000, 0x004c2055, 0x0836186c, 0x2f0007f8,
    0x00000000, 0x008c0000, 0x0836186c, 0x1f0007f8,
    0x00000000, 0x008c40aa, 0x0836186c, 0x1f0007f8,
    0x00000000, 0x006c601b, 0x0436106c, 0x3f0007f8,
    0x00000000, 0x0400001b, 0x08361300, 0x101807f8,
    0x00000000, 0x0040001b, 0x0400286c, 0x2070e800,
    0x00000000, 0x0020061b, 0x0836106c, 0x2070f818,
    0x00000000, 0x0020001b, 0x0436106c, 0x20701801,
};

constexpr const char MESH_TEXT[] = R"(!!VP1.1
#vendor NVIDIA Corporation
#version 3.1.0.13
#profile vp20
#program main
#semantic main.m_model
#semantic main.m_view
#semantic main.m_proj
#semantic main.camera_pos
#semantic main.light_pos
#semantic main.light_color
#semantic main.light_ambient
#var float4 I.tex : $vin.TEXCOORD : TEXCOORD0 : 0 : 1
#var float4 I.norm : $vin.NORMAL : ATTR2 : 0 : 1
#var float4 I.pos : $vin.POSITION : ATTR0 : 0 : 1
#var float4x4 m_model :  : c[0], 4 : 1 : 1
#var float4x4 m_view :  : c[4], 4 : 2 : 1
#var float4x4 m_proj :  : c[8], 4 : 3 : 1
#var float4 camera_pos :  : c[12] : 4 : 1
#var float4 light_pos :  : c[13] : 5 : 1
#var float4 light_color :  : c[14] : 6 : 1
#var float light_ambient :  : c[15] : 7 : 1
#var float4 main.pos : $vout.POSITION : HPOS : -1 : 1
#var float4 main.col : $vout.COLOR : COL0 : -1 : 1
#var float4 main.tex0 : $vout.TEXCOORD0 : TEX0 : -1 : 1
#const c[16] = 0 2 64 1
MUL   R0, v[0].y, c[1];
MAD   R0, v[0].x, c[0], R0;
MAD   R0, v[0].z, c[2], R0;
ADD   R1, R0, c[3];
MUL   R0, R1.y, c[5];
MAD   R0, R1.x, c[4], R0;
MAD   R0, R1.z, c[6], R0;
MAD   R2, R1.w, c[7], R0;
MUL   R0, R2.y, c[9];
MAD   R0, R2.x, c[8], R0;
MAD   R0, R2.z, c[10], R0;
MUL   R3.xyz, v[2].y, c[1];
MAD   R2.xyz, v[2].x, c[0], R3;
ADD   R3.xyz, -R1, c[13];
DP3   R1.w, R3, R3;
RSQ   R3.w, R1.w;
MAD   R2.xyz, v[2].z, c[2], R2;
ADD   R2.xyz, R2, c[16].x;
DP3   R1.w, R2, R2;
RSQ   R1.w, R1.w;
MUL   R3.xyz, R3.w, R3;
MUL   R2.xyz, R1.w, R2;
DP3   R1.w, R2, R3;
ADD   R1.xyz, -R1, c[12];
DP3   R3.w, R1, R1;
MUL   R2.xyz, -R1.w, R2;
RSQ   R3.w, R3.w;
MAD   R2.xyz, -R2, c[16].y, -R3;
MUL   R1.xyz, R3.w, R1;
DP3   R1.x, R1, R2;
MAD   R2, R2.w, c[11], R0;
MAX   R0.xy, R1.x, c[16].x;
MOV   R0.z, c[16];
LIT   R0.z, R0.xyzz;
MAX   R0.w, R1, c[16].x;
ADD   R0.x, R0.w, c[15];
ADD   R0.y, R0.x, R0.z;
RCP   R0.x, R2.w;
MIN   R0.y, R0, c[16].w;
MUL   o[HPOS].xyz, R2, R0.x;
MAX   R0.x, R0.y, c[16];
MOV   o[HPOS].w, R2;
MUL   o[COL0], R0.x, c[14];
MOV   o[TEX0], v[8];
END
# 44 instructions, 0 R-regs
)";

constexpr uint32_t MESH_WORDS[] = {
    0x00000000, 0x004c2055, 0x0836186c, 0x2f0007f8,
    0x00000000, 0x008c0000, 0x0836186c, 0x1f0007f8,
    0x00000000, 0x008c40aa, 0x0836186c, 0x1f0007f8,
    0x00000000, 0x006c601b, 0x0436106c, 0x3f1007f8,
    0x00000000, 0x004ca055, 0x1436186c, 0x2f0007f8,
    0x00000000, 0x008c8000, 0x1436186c, 0x1f0007f8,
    0x00000000, 0x008cc0aa, 0x1436186c, 0x1f0007f8,
    0x00000000, 0x008ce0ff, 0x1436186c, 0x1f2007f8,
    0x00000000, 0x004d2055, 0x2436186c, 0x2f0007f8,
    0x00000000, 0x008d0000, 0x2436186c, 0x1f0007f8,
    0x00000000, 0x008d40aa, 0x2436186c, 0x1f0007f8,
    0x00000000, 0x004c2455, 0x0836186c, 0x2e3007f8,
    0x00000000, 0x008c0400, 0x0836186c, 0xde2007f8,
    0x00000000, 0x006da11b, 0x1436106c, 0x3e3007f8,
    0x00000000, 0x00a0001b, 0x3436686c, 0x211007f8,
    0x00000000, 0x0800001b, 0x08361300, 0x503107f8,
    0x00000000, 0x008c44aa, 0x0836186c, 0x9e2007f8,
    0x00000000, 0x006e001b, 0x24361000, 0x3e2007f8,
    0x00000000, 0x00a0001b, 0x2436486c, 0x211007f8,
    0x00000000, 0x0800001b, 0x08361300, 0x501107f8,
    0x00000000, 0x004000ff, 0x3436686c, 0x2e3007f8,
    0x00000000, 0x004000ff, 0x1436486c, 0x2e2007f8,
    0x00000000, 0x00a0001b, 0x2436686c, 0x211007f8,
    0x00000000, 0x006d811b, 0x1436106c, 0x3e1007f8,
    0x00000000, 0x00a0001b, 0x1436286c, 0x213007f8,
    0x00000000, 0x004001ff, 0x1436486c, 0x2e2007f8,
    0x00000000, 0x0800001b, 0x08361300, 0xd03107f8,
    0x00000000, 0x008e011b, 0x24aa1c6c, 0xde2007f8,
    0x00000000, 0x004000ff, 0x3436286c, 0x2e1007f8,
    0x00000000, 0x00a0001b, 0x1436486c, 0x281007f8,
    0x00000000, 0x008d60ff, 0x2436186c, 0x1f2007f8,
    0x00000000, 0x014e0000, 0x1400186c, 0x2c0007f8,
    0x00000000, 0x002e001b, 0x0c36106c, 0x220007f8,
    0x00000000, 0x0e00001b, 0x08361068, 0x100207f8,
    0x00000000, 0x014e001b, 0x1400186c, 0x210007f8,
    0x00000000, 0x006de0ff, 0x0436106c, 0x380007f8,
    0x00000000, 0x00600000, 0x043612a8, 0x140007f8,
    0x00000000, 0x0400001b, 0x08361300, 0x900807f8,
    0x00000000, 0x012e001b, 0x05fe186c, 0x240007f8,
    0x00000000, 0x0040001b, 0x2400086c, 0x2070e800,
    0x00000000, 0x014e0055, 0x0436186c, 0x280007f8,
    0x00000000, 0x0020001b, 0x2436106c, 0x20701800,
    0x00000000, 0x004dc000, 0x0436186c, 0x2070f818,
    0x00000000, 0x0020121b, 0x0836106c, 0x2070f849,
};

constexpr const char VP_LIGHTING_TEXT[] = R"(!!VP1.1
#vendor NVIDIA Corporation
#version 3.1.0.13
#profile vp20
#program main
#semantic main.m_model
#semantic main.m_view
#semantic main.m_proj
#semantic main.camera_pos
#semantic main.light_dir
#var float3 I.norm : $vin.NORMAL : ATTR2 : 0 : 1
#var float2 I.tex : $vin.TEXCOORD : TEXCOORD0 : 0 : 1
#var float3 I.pos : $vin.POSITION : ATTR0 : 0 : 1
#var float4x4 m_model :  : c[0], 4 : 1 : 1
#var float4x4 m_view :  : c[4], 4 : 2 : 1
#var float4x4 m_proj :  : c[8], 4 : 3 : 1
#var float4 camera_pos :  :  : 4 : 0
#var float4 light_dir :  : c[12] : 5 : 1
#var float4 main.pos : $vout.POSITION : HPOS : -1 : 1
#var float4 main.col : $vout.COLOR : COL0 : -1 : 1
#var float2 main.tex0 : $vout.TEXCOORD0 : TEX0 : -1 : 1
#const c[13] = 0
MUL   R0, v[0].y, c[1];
MAD   R0, v[0].x, c[0], R0;
MAD   R0, v[0].z, c[2], R0;
ADD   R0, R0, c[3];
MUL   R1, R0.y, c[5];
MAD   R1, R0.x, c[4], R1;
MAD   R1, R0.z, c[6], R1;
MAD   R1, R0.w, c[7], R1;
MUL   R0, R1.y, c[9];
MAD   R0, R1.x, c[8], R0;
MAD   R0, R1.z, c[10], R0;
MAD   R0, R1.w, c[11], R0;
RCP   R1.w, R0.w;
MUL   R1.xyz, v[2].y, c[1];
MAD   R1.xyz, v[2].x, c[0], R1;
MAD   R1.xyz, v[2].z, c[2], R1;
MUL   o[HPOS].xyz, R0, R1.w;
ADD   R0.xyz, R1, c[13].x;
DP3   R1.x, R0, R0;
RSQ   R1.w, R1.x;
DP3   R1.y, c[12], c[12];
RSQ   R1.y, R1.y;
MUL   R1.xyz, R1.y, c[12];
MUL   R0.xyz, R1.w, R0;
DP3   R0.x, R0, R1;
MOV   o[HPOS].w, R0;
MAX   o[COL0], R0.x, c[13].x;
MOV   o[TEX0].xy, v[8];
END
# 28 instructions, 0 R-regs
)";

constexpr uint32_t VP_LIGHTING_WORDS[] = {
    0x00000000, 0x004c2055, 0x0836186c, 0x2f0007f8,
    0x00000000, 0x008c0000, 0x0836186c, 0x1f0007f8,
    0x00000000, 0x008c40aa, 0x0836186c, 0x1f0007f8,
    0x00000000, 0x006c601b, 0x0436106c, 0x3f0007f8,
    0x00000000, 0x004ca055, 0x0436186c, 0x2f1007f8,
    0x00000000, 0x008c8000, 0x0436186c, 0x5f1007f8,
    0x00000000, 0x008cc0aa, 0x0436186c, 0x5f1007f8,
    0x00000000, 0x008ce0ff, 0x0436186c, 0x5f1007f8,
    0x00000000, 0x004d2055, 0x1436186c, 0x2f0007f8,
    0x00000000, 0x008d0000, 0x1436186c, 0x1f0007f8,
    0x00000000, 0x008d40aa, 0x1436186c, 0x1f0007f8,
    0x00000000, 0x008d60ff, 0x1436186c, 0x1f0007f8,
    0x00000000, 0x0400001b, 0x08361300, 0x101107f8,
    0x00000000, 0x004c2455, 0x0836186c, 0x2e1007f8,
    0x00000000, 0x008c0400, 0x0836186c, 0x5e1007f8,
    0x00000000, 0x008c44aa, 0x0836186c, 0x5e1007f8,
    0x00000000, 0x0040001b, 0x05fe286c, 0x2070e800,
    0x00000000, 0x006da01b, 0x14361000, 0x3e0007f8,
    0x00000000, 0x00a0001b, 0x0436086c, 0x281007f8,
    0x00000000, 0x0800001b, 0x08361000, 0x501107f8,
    0x00000000, 0x00ad801b, 0x0c36186c, 0x241007f8,
    0x00000000, 0x0800001b, 0x08361100, 0x501407f8,
    0x00000000, 0x004d8055, 0x1436186c, 0x2e1007f8,
    0x00000000, 0x004000ff, 0x1436086c, 0x2e0007f8,
    0x00000000, 0x00a0001b, 0x0436286c, 0x280007f8,
    0x00000000, 0x0020001b, 0x0436106c, 0x20701800,
    0x00000000, 0x014da000, 0x0400186c, 0x2070f818,
    0x00000000, 0x0020121b, 0x0836106c, 0x2070c849,
};

constexpr const char BUMPENV_RIPPLE_TEXT[] = R"(!!VP1.1
#vendor NVIDIA Corporation
#version 3.1.0.13
#profile vp20
#program main
#semantic main.m_model
#semantic main.m_view
#semantic main.m_proj
#semantic main.m_ripple
#var float3 I.norm : $vin.NORMAL :  : 0 : 0
#var float2 I.tex : $vin.TEXCOORD : TEXCOORD0 : 0 : 1
#var float3 I.pos : $vin.POSITION : ATTR0 : 0 : 1
#var float4x4 m_model :  : c[0], 4 : 1 : 1
#var float4x4 m_view :  : c[4], 4 : 2 : 1
#var float4x4 m_proj :  : c[8], 4 : 3 : 1
#var float4 m_ripple :  : c[12] : 4 : 1
#var float4 main.pos : $vout.POSITION : HPOS : -1 : 1
#var float2 main.tex0 : $vout.TEXCOORD0 : TEX0 : -1 : 1
#var float2 main.tex1 : $vout.TEXCOORD1 : TEX1 : -1 : 1
MUL   R0, v[0].y, c[1];
MAD   R0, v[0].x, c[0], R0;
MAD   R0, v[0].z, c[2], R0;
ADD   R0, R0, c[3];
MUL   R1, R0.y, c[5];
MAD   R1, R0.x, c[4], R1;
MAD   R1, R0.z, c[6], R1;
MAD   R0, R0.w, c[7], R1;
MUL   R1, R0.y, c[9];
MAD   R1, R0.x, c[8], R1;
MAD   R1, R0.z, c[10], R1;
MAD   R0, R0.w, c[11], R1;
RCP   R1.x, R0.w;
MUL   o[HPOS].xyz, R0, R1.x;
MOV   o[HPOS].w, R0;
MOV   o[TEX1].xy, v[8];
ADD   o[TEX0].y, v[8], c[12].x;
MOV   o[TEX0].x, v[8];
END
# 18 instructions, 0 R-regs
)";

constexpr uint32_t BUMPENV_RIPPLE_WORDS[] = {
    0x00000000, 0x004c2055, 0x0836186c, 0x2f0007f8,
    0x00000000, 0x008c0000, 0x0836186c, 0x1f0007f8,
    0x00000000, 0x008c40aa, 0x0836186c, 0x1f0007f8,
    0x00000000, 0x006c601b, 0x0436106c, 0x3f0007f8,
    0x00000000, 0x004ca055, 0x0436186c, 0x2f1007f8,
    0x00000000, 0x008c8000, 0x0436186c, 0x5f1007f8,
    0x00000000, 0x008cc0aa, 0x0436186c, 0x5f1007f8,
    0x00000000, 0x008ce0ff, 0x0436186c, 0x5f0007f8,
    0x00000000, 0x004d2055, 0x0436186c, 0x2f1007f8,
    0x00000000, 0x008d0000, 0x0436186c, 0x5f1007f8,
    0x00000000, 0x008d40aa, 0x0436186c, 0x5f1007f8,
    0x00000000, 0x008d60ff, 0x0436186c, 0x5f0007f8,
    0x00000000, 0x0400001b, 0x08361300, 0x101807f8,
    0x00000000, 0x0040001b, 0x0400286c, 0x2070e800,
    0x00000000, 0x0020001b, 0x0436106c, 0x20701800,
    0x00000000, 0x0020121b, 0x0836106c, 0x2070c850,
    0x00000000, 0x006d921b, 0x08361000, 0x30704848,
    0x00000000, 0x0020121b, 0x0836106c, 0x20708849,
};

constexpr const char ALLOPS_TEXT[] = R"(!!VP1.1
ARL A0.x, v[1].x;
MOV R0, v[0];
MUL R1.xy, R0.yxzw, c[5];
ADD R2, -R1, c[A0.x + 3];
MAD R3.w, v[2].z, c[A0.x - 2], R2;
RCP R4.x, R3.w;
RSQ R4.y, -c[7].z;
DP3 R5.x, R0, v[0];
DP4 R5.y, R0, c[95];
DST R6, R0, R1;
LIT R7, R6;
MIN R8.z, R7, c[0];
MAX R9, R8, -v[3];
SLT R10, R9, R0.wzyx;
SGE R11, R10, c[1].xxyy;
EXP R0, v[4].x;
LOG R1, R0.y;
DPH R2.x, R1, c[2];
RCC R3, R2.x;
MOV o[COL0], R3;
MOV o[COL1].xz, R2;
MOV o[BFC0], R1;
MOV o[BFC1], R1;
MOV o[FOGC].x, R1.w;
MOV o[PSIZ].x, R1;
MOV o[TEX0], v[8];
MOV o[TEX1], v[9];
MOV o[TEX2], v[10];
MOV o[TEX3], v[11];
RCP o[TEX3].w, R1.x;
MOV o[HPOS], R0;
END
)";

constexpr uint32_t ALLOPS_WORDS[] = {
    0x00000000, 0x01a00200, 0x0836106c, 0x207007f8,
    0x00000000, 0x0020001b, 0x0836106c, 0x2f0007f8,
    0x00000000, 0x004ca04b, 0x0436186c, 0x2c1007f8,
    0x00000000, 0x006c611b, 0x1436106c, 0x3f2007fa,
    0x00000000, 0x008bc4aa, 0x0836186c, 0x913007fa,
    0x00000000, 0x0400001b, 0x08361300, 0xd04807f8,
    0x00000000, 0x080ce01b, 0x08361600, 0x304407f8,
    0x00000000, 0x00a0001b, 0x0436106c, 0x285007f8,
    0x00000000, 0x00f7e01b, 0x0436186c, 0x245007f8,
    0x00000000, 0x0100001b, 0x0436286c, 0x2f6007f8,
    0x00000000, 0x0e00001b, 0x0836106d, 0x907f07f8,
    0x00000000, 0x012c001b, 0x7436186c, 0x228007f8,
    0x00000000, 0x0140061b, 0x8636106c, 0x2f9007f8,
    0x00000000, 0x0160001b, 0x95c8086c, 0x2fa007f8,
    0x00000000, 0x018c201b, 0xa40a186c, 0x2fb007f8,
    0x00000000, 0x0a00081b, 0x08361000, 0x200f07f8,
    0x00000000, 0x0c00001b, 0x08361100, 0x101f07f8,
    0x00000000, 0x00cc401b, 0x1436186c, 0x282007f8,
    0x00000000, 0x0600001b, 0x08361000, 0x903f07f8,
    0x00000000, 0x0020001b, 0x3436106c, 0x2070f818,
    0x00000000, 0x0020001b, 0x2436106c, 0x2070a820,
    0x00000000, 0x0020001b, 0x1436106c, 0x2070f838,
    0x00000000, 0x0020001b, 0x1436106c, 0x2070f840,
    0x00000000, 0x002000ff, 0x1436106c, 0x20708828,
    0x00000000, 0x0020001b, 0x1436106c, 0x20708830,
    0x00000000, 0x0020121b, 0x0836106c, 0x2070f848,
    0x00000000, 0x0020141b, 0x0836106c, 0x2070f850,
    0x00000000, 0x0020161b, 0x0836106c, 0x2070f858,
    0x00000000, 0x0020181b, 0x0836106c, 0x2070f860,
    0x00000000, 0x0400001b, 0x08361000, 0x50701864,
    0x00000000, 0x0020001b, 0x0436106c, 0x2070f801,
};

constexpr ReferenceProgram REFERENCE_PROGRAMS[] = {
    {"triangle", TRIANGLE_TEXT, TRIANGLE_WORDS, sizeof(TRIANGLE_WORDS) / 16},
    {"mesh", MESH_TEXT, MESH_WORDS, sizeof(MESH_WORDS) / 16},
    {"vp_lighting", VP_LIGHTING_TEXT, VP_LIGHTING_WORDS, sizeof(VP_LIGHTING_WORDS) / 16},
    {"bumpenv_ripple", BUMPENV_RIPPLE_TEXT, BUMPENV_RIPPLE_WORDS, sizeof(BUMPENV_RIPPLE_WORDS) / 16},
    {"allops", ALLOPS_TEXT, ALLOPS_WORDS, sizeof(ALLOPS_WORDS) / 16},
};
