// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What sends shaders to the GPU (src/graphics/shader/shader.hpp): a vertex program's microcode into the transform
// engine's program memory, its start and its constants, the fixed-function pipeline again, and a pixel setup's methods,
// each in one push buffer block. Every one says the 3D engine's state changed (gpu::InvalidateState), so the GPU's
// other clients (SDL's renderer, OpenGL ES) send theirs again.

#include "graphics/shader/shader_private.h"

#include <algorithm>
#include <xodk/graphics/gpu.hpp>

namespace xodk::graphics::shader {

namespace {

// Constant register c0 is the transform engine's constant slot 96.
constexpr int CONSTANT_SLOT_OFFSET = 96;

// Words for a block of count instructions or constant vectors (four words each) after a load-address method.
size_t LoadWords(uint32_t count)
{
    return 2 + count * 4 + (count + gpu::PROGRAM_WORDS_PER_METHOD - 1) / gpu::PROGRAM_WORDS_PER_METHOD;
}

void WriteConstants(gpu::PushBuffer &push, int registerNumber, const float *vectors, uint32_t count)
{
    push.SetConstantLoadAddress(static_cast<uint32_t>(registerNumber + CONSTANT_SLOT_OFFSET));
    for (uint32_t done = 0; done < count; done += gpu::PROGRAM_WORDS_PER_METHOD)
        push.LoadConstants(vectors + done * 4, std::min(count - done, gpu::PROGRAM_WORDS_PER_METHOD));
}

bool InConstantRange(int registerNumber, uint32_t count)
{
    return registerNumber >= FIRST_CONSTANT_REGISTER && count > 0 && registerNumber + static_cast<int>(count) - 1 <= LAST_CONSTANT_REGISTER;
}

// A matrix of 16 floats in xodk::math's order (column after column) as four rows.
void RowsOf(const float matrix[16], float rows[16])
{
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++)
            rows[row * 4 + column] = matrix[column * 4 + row];
    }
}

const NamedConstant *FindNamed(const ConstantSymbols &symbols, std::string_view name)
{
    for (uint32_t index = 0; index < symbols.nameCount; index++) {
        if (std::string_view(symbols.names[index].name) == name)
            return &symbols.names[index];
    }
    return nullptr;
}

}  // namespace

// --- Vertex programs

bool VertexProgram::Load(uint32_t address)
{
    if (slotCount == 0 || address + slotCount > PROGRAM_SLOTS)
        return false;
    loadAddress = address;
    gpu::PushBuffer push = gpu::Reserve(LoadWords(slotCount));
    push.SetProgramLoadAddress(address);
    for (uint32_t done = 0; done < slotCount; done += gpu::PROGRAM_WORDS_PER_METHOD)
        push.LoadProgram(&instructions[done], std::min(slotCount - done, gpu::PROGRAM_WORDS_PER_METHOD));
    gpu::EndPush(push);
    gpu::InvalidateState();
    return true;
}

void VertexProgram::Bind() const
{
    gpu::PushBuffer push = gpu::Reserve(6 + (symbols.definedCount + parameters.count) * LoadWords(1));
    push.SetProgramStartAddress(loadAddress)
        .SetTransformMode(gpu::TransformMode::PROGRAM, gpu::TransformRange::PRIVATE)
        .SetProgramConstantWriteEnabled(false);
    for (uint32_t index = 0; index < symbols.definedCount; index++)
        WriteConstants(push, symbols.defined[index].registerNumber, symbols.defined[index].value, 1);
    for (uint32_t index = 0; index < parameters.count; index++) {
        const ProgramParameter &parameter = parameters.entries[index];
        if (parameter.source == ParameterSource::LITERAL)
            WriteConstants(push, parameter.registerNumber, parameter.value, 1);
    }
    gpu::EndPush(push);
    gpu::InvalidateState();
}

bool VertexProgram::SetConstant(std::string_view name, const float *vectors, uint32_t count) const
{
    const NamedConstant *named = FindNamed(symbols, name);
    if (named == nullptr || count == 0 || count > named->count)
        return false;
    SetConstants(named->registerNumber, vectors, count);
    return true;
}

bool VertexProgram::SetConstantMatrix(std::string_view name, const float matrix[16]) const
{
    const NamedConstant *named = FindNamed(symbols, name);
    if (named == nullptr || named->count < 4)
        return false;
    shader::SetConstantMatrix(named->registerNumber, matrix);
    return true;
}

void SetConstants(int registerNumber, const float *vectors, uint32_t count)
{
    if (!InConstantRange(registerNumber, count))
        return;
    gpu::PushBuffer push = gpu::Reserve(LoadWords(count));
    WriteConstants(push, registerNumber, vectors, count);
    gpu::EndPush(push);
    gpu::InvalidateState();
}

void SetConstantMatrix(int registerNumber, const float matrix[16])
{
    float rows[16];
    RowsOf(matrix, rows);
    SetConstants(registerNumber, rows, 4);
}

void UseFixedFunction()
{
    gpu::PushBuffer push = gpu::Reserve(2);
    push.SetTransformMode(gpu::TransformMode::FIXED, gpu::TransformRange::PRIVATE);
    gpu::EndPush(push);
    gpu::InvalidateState();
}

// --- Pixel setups

void PixelSetup::Bind() const
{
    gpu::PushBuffer push = gpu::Reserve(BIND_WORDS);
    Write(push);
    gpu::EndPush(push);
    gpu::InvalidateState();
}

}  // namespace xodk::graphics::shader
