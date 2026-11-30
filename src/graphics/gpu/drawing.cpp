// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2020 Lucas Eriksson
// SPDX-FileCopyrightText: 2020-2025 Ryan Wendland
// SPDX-FileCopyrightText: 2026 XODK contributors

// Drawing and loading in blocks of their own: draws and loads longer than one method takes are split over several
// push buffer blocks (a block holds at most 128 words), the primitive's Begin and End around them.

#include "graphics/gpu/driver.h"

#include <algorithm>

namespace xodk::graphics::gpu {

namespace {

// The most vertices one DrawArrays method draws, and the most index words one block holds.
constexpr uint32_t ARRAY_VERTICES_PER_BLOCK = 256;
constexpr uint32_t INDEX_WORDS_PER_BLOCK = 120;

// The constant index the user's constant 0 is at.
constexpr uint32_t FIRST_USER_CONSTANT = 96;

}  // namespace

void DrawArrays(Primitive primitive, uint32_t start, uint32_t count)
{
    PushBuffer push = BeginPush();
    push.Begin(primitive);
    while (count > 0) {
        EndPush(push);
        push = BeginPush();
        uint32_t batch = std::min(count, ARRAY_VERTICES_PER_BLOCK);
        push.DrawArrays(start, batch);
        start += batch;
        count -= batch;
    }
    push.End();
    EndPush(push);
}

// Indices go two to a word; an odd last index goes as a 32-bit one.
void DrawElements16(Primitive primitive, const uint16_t *indices, uint32_t count)
{
    PushBuffer push = BeginPush();
    push.Begin(primitive);
    uint32_t pairs = count / 2;
    for (uint32_t pair = 0; pair < pairs;) {
        if (pair > 0) {
            EndPush(push);
            push = BeginPush();
        }
        uint32_t batch = std::min(pairs - pair, INDEX_WORDS_PER_BLOCK);
        push.Elements16(&indices[pair * 2], batch * 2);
        pair += batch;
    }
    if (count % 2 != 0) {
        uint32_t last = indices[count - 1];
        push.Elements32(&last, 1);
    }
    push.End();
    EndPush(push);
}

void DrawElements32(Primitive primitive, const uint32_t *indices, uint32_t count)
{
    PushBuffer push = BeginPush();
    push.Begin(primitive);
    while (count > 0) {
        EndPush(push);
        push = BeginPush();
        uint32_t batch = std::min(count, INDEX_WORDS_PER_BLOCK);
        push.Elements32(indices, batch);
        indices += batch;
        count -= batch;
    }
    push.End();
    EndPush(push);
}

void SetClearRectangle(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    PushBuffer push = BeginPush();
    push.SetClearRectangleHorizontal(x, x + width).SetClearRectangleVertical(y, y + height);
    EndPush(push);
}

// Texture perspective and stencil writes on, depth clamping on, Z compression on for Z24S8 (the only format the driver
// compresses), then the clip range.
void SetDepthRange(float zNear, float zFar)
{
    uint32_t compress = driver.depthFormat == NV097_SET_SURFACE_FORMAT_ZETA_Z24S8 ? 1 : 0;
    PushBuffer push = BeginPush();
    push.Method(NV097_SET_CONTROL0, NV097_SET_CONTROL0_TEXTUREPERSPECTIVE | NV097_SET_CONTROL0_STENCIL_WRITE_ENABLE)
        .Method(NV097_SET_ZMIN_MAX_CONTROL, 1)
        .Method(NV097_SET_COMPRESS_ZBUFFER_EN, compress)
        .SetClipMin(zNear)
        .SetClipMax(zFar);
    EndPush(push);
}

void SetVertexAttributePointer(VertexAttribute attribute, VertexFormat format, uint32_t size, uint32_t stride, const void *data)
{
    uint32_t physicalAddress = PhysicalAddressOf(data);
    PushBuffer push = BeginPush();
    push.SetVertexArrayFormat(attribute, format, size, stride).SetVertexArrayOffset(attribute, physicalAddress);
    EndPush(push);
}

void LoadProgram(uint32_t address, const ProgramInstruction *instructions, uint32_t count)
{
    PushBuffer push = BeginPush();
    push.SetProgramLoadAddress(address);
    while (count > 0) {
        EndPush(push);
        push = BeginPush();
        uint32_t batch = std::min(count, PROGRAM_WORDS_PER_METHOD);
        push.LoadProgram(instructions, batch);
        instructions += batch;
        count -= batch;
    }
    EndPush(push);
}

void SetProgramConstants(uint32_t location, const float *vectors, uint32_t count)
{
    PushBuffer push = BeginPush();
    push.SetConstantLoadAddress(FIRST_USER_CONSTANT + location);
    while (count > 0) {
        EndPush(push);
        push = BeginPush();
        uint32_t batch = std::min(count, PROGRAM_WORDS_PER_METHOD);
        push.LoadConstants(vectors, batch);
        vectors += batch * 4;
        count -= batch;
    }
    EndPush(push);
}

void SetProgramConstantMatrices(uint32_t location, const float *matrices, uint32_t count, bool transpose)
{
    for (uint32_t index = 0; index < count; index++) {
        const float *matrix = &matrices[index * 16];
        if (!transpose) {
            SetProgramConstants(location + index * 4, matrix, 4);
            continue;
        }
        float transposed[16];
        for (int row = 0; row < 4; row++) {
            for (int column = 0; column < 4; column++)
                transposed[row * 4 + column] = matrix[column * 4 + row];
        }
        SetProgramConstants(location + index * 4, transposed, 4);
    }
}

}  // namespace xodk::graphics::gpu
