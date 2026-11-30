// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Vertex programs (ARB_vertex_program, NV_vertex_program and NV_vertex_program1_1):
// program objects (one namespace for both extensions), loading text with the error position and string, the
// environment parameters (NV_vertex_program's program parameters are the same), local parameters, NV_vertex_program's
// tracked matrices, the program matrices' matrix modes, the enables, glGetProgramivARB and the other queries, and XODK's
// glProgramMicrocodeXODK for programs assembled offline (tools/vertex_program_assembler). The generic attributes are in
// vertex_program_attributes.cpp.

#include "engines/opengl/api/api.h"

#include "engines/opengl/emit/emit_vertex_program.h"
#include "engines/opengl/state/display_lists.h"
#include <algorithm>
#include <cstring>

namespace xodk::graphics::gl {

namespace {

using Kind = StateValue::Kind;

// The context for a command outside glBegin/glEnd, or null.
Context *ContextForCommand()
{
    Context *context = CurrentContext();
    if (context == nullptr || IsInsideBeginEnd(*context))
        return nullptr;
    return context;
}

// The context, when target is GL_VERTEX_PROGRAM_ARB (GL_VERTEX_PROGRAM_NV); GL_INVALID_ENUM for another target.
Context *ContextForTarget(GLenum target)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return nullptr;
    if (target != GL_VERTEX_PROGRAM_ARB) {
        RecordError(*context, GL_INVALID_ENUM);
        return nullptr;
    }
    return context;
}

// --- Loading programs

// The byte offset of line and column in text (GL_PROGRAM_ERROR_POSITION_ARB); the text's length when the error has no
// place (a limit the whole program exceeds).
GLint OffsetOf(std::string_view text, uint32_t line, uint32_t column)
{
    if (line == 0)
        return static_cast<GLint>(text.size());
    uint32_t currentLine = 1;
    size_t offset = 0;
    while (offset < text.size() && currentLine < line) {
        if (text[offset] == '\n')
            currentLine++;
        offset++;
    }
    return static_cast<GLint>(std::min(text.size(), offset + column - 1));
}

void FailLoad(Context &context, GLint position, const char *message)
{
    VertexProgramState &state = context.vertexProgram;
    state.errorPosition = position;
    state.errorString = message;
    RecordError(context, GL_INVALID_OPERATION);
}

// Loads text into object, if it starts with one of versions; a failure leaves the object's program as it was.
void LoadText(Context &context, VertexProgramObject &object, std::string_view text, std::initializer_list<std::string_view> versions)
{
    bool versioned = std::any_of(versions.begin(), versions.end(), [text](std::string_view version) {
        return text.starts_with(version);
    });
    if (!versioned) {
        bool stateProgram = text.starts_with("!!VSP1.0");
        FailLoad(context, 0, stateProgram ? "vertex state programs (!!VSP1.0) are not supported" : "the program's first line is not its version");
        return;
    }
    shader::Diagnostic diagnostic;
    std::shared_ptr<const CompiledVertexProgram> compiled = CompileVertexProgram(text, diagnostic);
    if (!compiled) {
        FailLoad(context, OffsetOf(text, diagnostic.line, diagnostic.column), diagnostic.message);
        return;
    }
    object.target = GL_VERTEX_PROGRAM_ARB;
    object.text = std::string(text);
    object.compiled = std::move(compiled);
    context.vertexProgram.errorPosition = -1;
    context.vertexProgram.errorString.clear();
    VertexProgramModeChanged(context);
}

// Binds name to target's binding, making its object on first use; GL_INVALID_OPERATION for an object of another target.
void BindProgram(GLenum target, GLuint name)
{
    Context *context = ContextForTarget(target);
    if (context == nullptr)
        return;
    VertexProgramState &state = context->vertexProgram;
    VertexProgramObject *object = FindVertexProgram(state, name, true);
    if (object->target != 0 && object->target != target) {
        RecordError(*context, GL_INVALID_OPERATION);
        return;
    }
    // Binding the bound program again changes nothing a draw sends.
    if (state.bound == name && object->target == target)
        return;
    object->target = target;
    state.bound = name;
    state.boundObject = name != 0 ? object : nullptr;
    VertexProgramModeChanged(*context);
}

void GenerateNames(GLsizei count, GLuint *names)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (count < 0) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    VertexProgramState &state = context->vertexProgram;
    for (GLsizei index = 0; index < count; index++) {
        while (state.objects.contains(state.nextName))
            state.nextName++;
        names[index] = state.nextName;
        state.objects[state.nextName] = nullptr;
        state.nextName++;
    }
}

// Deleting the bound program binds 0 again.
void DeleteNames(GLsizei count, const GLuint *names)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    if (count < 0) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    VertexProgramState &state = context->vertexProgram;
    for (GLsizei index = 0; index < count; index++) {
        if (names[index] == 0)
            continue;
        if (state.bound == names[index]) {
            state.bound = 0;
            state.boundObject = nullptr;
            VertexProgramModeChanged(*context);
        }
        state.objects.erase(names[index]);
    }
}

GLboolean IsProgram(GLuint name)
{
    Context *context = ContextForCommand();
    if (context == nullptr || name == 0)
        return GL_FALSE;
    return FindVertexProgram(context->vertexProgram, name, false) != nullptr ? GL_TRUE : GL_FALSE;
}

// --- Parameters

// Sets count vectors of the environment from index on (target checked); GL_INVALID_VALUE past the last one.
template <typename Value>
void SetEnvironment(GLenum target, GLuint index, GLsizei count, const Value *values)
{
    Context *context = ContextForTarget(target);
    if (context == nullptr)
        return;
    if (count < 0 || index >= PROGRAM_ENVIRONMENT_PARAMETERS || count > PROGRAM_ENVIRONMENT_PARAMETERS - static_cast<GLsizei>(index)) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    // Values the environment holds already change nothing a draw sends.
    bool changed = false;
    for (GLsizei vector = 0; vector < count * 4; vector++) {
        GLfloat &component = context->vertexProgram.environment[index + static_cast<GLuint>(vector / 4)][vector % 4];
        auto value = static_cast<GLfloat>(values[vector]);
        changed = changed || component != value;
        component = value;
    }
    if (changed)
        context->MarkDirty(Dirty::PROGRAM_CONSTANTS);
}

template <typename Value>
void SetLocal(GLenum target, GLuint index, const Value *values)
{
    Context *context = ContextForTarget(target);
    if (context == nullptr)
        return;
    if (index >= PROGRAM_LOCAL_PARAMETERS) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    GLfloat *local = BoundVertexProgram(context->vertexProgram).local[index];
    for (int component = 0; component < 4; component++)
        local[component] = static_cast<GLfloat>(values[component]);
    context->MarkDirty(Dirty::PROGRAM_CONSTANTS);
}

// The environment parameter index (tracked matrices written into it first), or local parameter index of the bound
// program.
template <typename Value>
void GetParameter(GLenum target, GLuint index, bool local, Value *values)
{
    Context *context = ContextForTarget(target);
    if (context == nullptr)
        return;
    if (index >= (local ? PROGRAM_LOCAL_PARAMETERS : PROGRAM_ENVIRONMENT_PARAMETERS)) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    UpdateTrackedMatrices(*context);
    VertexProgramState &state = context->vertexProgram;
    const GLfloat *vector = local ? BoundVertexProgram(state).local[index] : state.environment[index];
    for (int component = 0; component < 4; component++)
        values[component] = static_cast<Value>(vector[component]);
}

// --- glGetProgramivARB

bool ProgramValue(const VertexProgramState &state, const VertexProgramObject &object, GLenum name, GLint *value)
{
    const CompiledVertexProgram *program = object.compiled.get();
    const shader::ProgramInformation information = program != nullptr ? program->information : shader::ProgramInformation{};
    switch (name) {
    case GL_PROGRAM_LENGTH_ARB:
        *value = static_cast<GLint>(object.text.size());
        return true;
    case GL_PROGRAM_FORMAT_ARB:
        *value = GL_PROGRAM_FORMAT_ASCII_ARB;
        return true;
    case GL_PROGRAM_BINDING_ARB:
        *value = static_cast<GLint>(state.bound);
        return true;
    case GL_PROGRAM_INSTRUCTIONS_ARB:
        *value = information.instructions;
        return true;
    case GL_PROGRAM_NATIVE_INSTRUCTIONS_ARB:
        *value = program != nullptr ? static_cast<GLint>(program->slotCount) : 0;
        return true;
    case GL_PROGRAM_TEMPORARIES_ARB:
        *value = information.temporaries;
        return true;
    case GL_PROGRAM_NATIVE_TEMPORARIES_ARB:
        *value = information.nativeTemporaries;
        return true;
    case GL_PROGRAM_PARAMETERS_ARB:
    case GL_PROGRAM_NATIVE_PARAMETERS_ARB:
        *value = program == nullptr ? 0 : program->readsEnvironment ? PROGRAM_CONSTANT_REGISTERS : static_cast<GLint>(program->parameters.count);
        return true;
    case GL_PROGRAM_ATTRIBS_ARB:
    case GL_PROGRAM_NATIVE_ATTRIBS_ARB:
        *value = information.attributes;
        return true;
    case GL_PROGRAM_ADDRESS_REGISTERS_ARB:
    case GL_PROGRAM_NATIVE_ADDRESS_REGISTERS_ARB:
        *value = information.addressRegisters;
        return true;
    case GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB:
        // A program over the NV2A's limits does not load.
        *value = GL_TRUE;
        return true;
    case GL_MAX_PROGRAM_INSTRUCTIONS_ARB:
        *value = MAX_PROGRAM_INSTRUCTIONS;
        return true;
    case GL_MAX_PROGRAM_NATIVE_INSTRUCTIONS_ARB:
        *value = MAX_PROGRAM_NATIVE_INSTRUCTIONS;
        return true;
    case GL_MAX_PROGRAM_TEMPORARIES_ARB:
    case GL_MAX_PROGRAM_NATIVE_TEMPORARIES_ARB:
        *value = MAX_PROGRAM_TEMPORARIES;
        return true;
    case GL_MAX_PROGRAM_PARAMETERS_ARB:
    case GL_MAX_PROGRAM_NATIVE_PARAMETERS_ARB:
        *value = MAX_PROGRAM_PARAMETERS;
        return true;
    case GL_MAX_PROGRAM_ATTRIBS_ARB:
    case GL_MAX_PROGRAM_NATIVE_ATTRIBS_ARB:
        *value = MAX_PROGRAM_ATTRIBUTES;
        return true;
    case GL_MAX_PROGRAM_ADDRESS_REGISTERS_ARB:
    case GL_MAX_PROGRAM_NATIVE_ADDRESS_REGISTERS_ARB:
        *value = MAX_PROGRAM_ADDRESS_REGISTERS;
        return true;
    case GL_MAX_PROGRAM_LOCAL_PARAMETERS_ARB:
        *value = PROGRAM_LOCAL_PARAMETERS;
        return true;
    case GL_MAX_PROGRAM_ENV_PARAMETERS_ARB:
        *value = PROGRAM_ENVIRONMENT_PARAMETERS;
        return true;
    default:
        return false;
    }
}

// --- The current matrix of the matrix mode (GL_CURRENT_MATRIX_ARB, GL_CURRENT_MATRIX_STACK_DEPTH_ARB)

template <int DEPTH>
void StackValue(const MatrixStack<DEPTH> &stack, bool depth, StateValue &value)
{
    if (depth)
        value.Set(Kind::INTEGER, {static_cast<double>(stack.depth)});
    else
        value.SetMatrix(stack.Top());
}

void CurrentMatrixValue(const Context &context, bool depth, StateValue &value)
{
    const TransformState &transform = context.state.transform;
    if (int program = ProgramMatrixIndex(transform.matrixMode); program >= 0)
        StackValue(transform.program[program], depth, value);
    else if (transform.matrixMode == GL_PROJECTION)
        StackValue(transform.projection, depth, value);
    else if (transform.matrixMode == GL_TEXTURE)
        StackValue(transform.texture[transform.activeTextureUnit], depth, value);
    else
        StackValue(transform.modelView, depth, value);
}

}  // namespace

// --- What the other api files use

int ProgramMatrixIndex(GLenum mode)
{
    if (mode >= GL_MATRIX0_ARB && mode < GL_MATRIX0_ARB + PROGRAM_MATRICES)
        return static_cast<int>(mode - GL_MATRIX0_ARB);
    if (mode >= GL_MATRIX0_NV && mode < GL_MATRIX0_NV + PROGRAM_MATRICES)
        return static_cast<int>(mode - GL_MATRIX0_NV);
    return -1;
}

bool SetVertexProgramCapability(Context &context, GLenum capability, bool enabled)
{
    VertexProgramState &state = context.vertexProgram;
    switch (capability) {
    case GL_VERTEX_PROGRAM_ARB:
        state.enabled = enabled;
        VertexProgramModeChanged(context);
        return true;
    case GL_VERTEX_PROGRAM_TWO_SIDE_ARB:
        state.twoSide = enabled;
        context.MarkDirty(Dirty::VERTEX_PROGRAM);
        return true;
    case GL_VERTEX_PROGRAM_POINT_SIZE_ARB:
        state.pointSize = enabled;
        return true;
    default:
        return false;
    }
}

bool IsVertexProgramCapabilityEnabled(const Context &context, GLenum capability, bool *enabled)
{
    const VertexProgramState &state = context.vertexProgram;
    switch (capability) {
    case GL_VERTEX_PROGRAM_ARB:
        *enabled = state.enabled;
        return true;
    case GL_VERTEX_PROGRAM_TWO_SIDE_ARB:
        *enabled = state.twoSide;
        return true;
    case GL_VERTEX_PROGRAM_POINT_SIZE_ARB:
        *enabled = state.pointSize;
        return true;
    default:
        return false;
    }
}

bool QueryVertexProgramState(Context &context, GLenum name, StateValue &value)
{
    const VertexProgramState &state = context.vertexProgram;
    switch (name) {
    case GL_PROGRAM_ERROR_POSITION_ARB:
        value.Set(Kind::INTEGER, {static_cast<double>(state.errorPosition)});
        return true;
    case GL_VERTEX_PROGRAM_BINDING_NV:
        value.Set(Kind::INTEGER, {static_cast<double>(state.bound)});
        return true;
    case GL_CURRENT_MATRIX_ARB:
        CurrentMatrixValue(context, false, value);
        return true;
    case GL_TRANSPOSE_CURRENT_MATRIX_ARB: {
        CurrentMatrixValue(context, false, value);
        StateValue transposed = value;
        for (int row = 0; row < 4; row++) {
            for (int column = 0; column < 4; column++)
                value.values[row * 4 + column] = transposed.values[column * 4 + row];
        }
        return true;
    }
    case GL_CURRENT_MATRIX_STACK_DEPTH_ARB:
        CurrentMatrixValue(context, true, value);
        return true;
    // NV_vertex_program's GL_MAX_TRACK_MATRICES_NV and GL_MAX_TRACK_MATRIX_STACK_DEPTH_NV are the same values.
    case GL_MAX_PROGRAM_MATRICES_ARB:
        value.Set(Kind::INTEGER, {static_cast<double>(PROGRAM_MATRICES)});
        return true;
    case GL_MAX_PROGRAM_MATRIX_STACK_DEPTH_ARB:
        value.Set(Kind::INTEGER, {static_cast<double>(PROGRAM_MATRIX_STACK_DEPTH)});
        return true;
    case GL_MAX_VERTEX_ATTRIBS_ARB:
        value.Set(Kind::INTEGER, {static_cast<double>(GENERIC_ATTRIBUTES)});
        return true;
    default:
        return false;
    }
}

// --- ARB_vertex_program's program objects

extern "C" void APIENTRY glProgramStringARB(GLenum target, GLenum format, GLsizei length, const void *string)
{
    GuardAllocations([&] {
        Context *context = ContextForTarget(target);
        if (context == nullptr)
            return;
        if (format != GL_PROGRAM_FORMAT_ASCII_ARB) {
            RecordError(*context, GL_INVALID_ENUM);
            return;
        }
        if (length < 0 || string == nullptr) {
            RecordError(*context, GL_INVALID_VALUE);
            return;
        }
        std::string_view text(static_cast<const char *>(string), static_cast<size_t>(length));
        LoadText(*context, BoundVertexProgram(context->vertexProgram), text, {"!!ARBvp1.0"});
    });
}

extern "C" void APIENTRY glBindProgramARB(GLenum target, GLuint program)
{
    GuardAllocations([&] {
        if (RecordInList([=] { glBindProgramARB(target, program); }))
            return;
        BindProgram(target, program);
    });
}

extern "C" void APIENTRY glGenProgramsARB(GLsizei count, GLuint *programs)
{
    GuardAllocations([&] {
        GenerateNames(count, programs);
    });
}

extern "C" void APIENTRY glDeleteProgramsARB(GLsizei count, const GLuint *programs)
{
    DeleteNames(count, programs);
}

extern "C" GLboolean APIENTRY glIsProgramARB(GLuint program)
{
    return IsProgram(program);
}

extern "C" void APIENTRY glProgramEnvParameter4fARB(GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    if (RecordInList([=] { glProgramEnvParameter4fARB(target, index, x, y, z, w); }))
        return;
    const GLfloat values[4] = {x, y, z, w};
    SetEnvironment(target, index, 1, values);
}

extern "C" void APIENTRY glProgramEnvParameter4dARB(GLenum target, GLuint index, GLdouble x, GLdouble y, GLdouble z, GLdouble w)
{
    glProgramEnvParameter4fARB(target, index, static_cast<GLfloat>(x), static_cast<GLfloat>(y), static_cast<GLfloat>(z), static_cast<GLfloat>(w));
}

extern "C" void APIENTRY glProgramEnvParameter4fvARB(GLenum target, GLuint index, const GLfloat *parameters)
{
    glProgramEnvParameter4fARB(target, index, parameters[0], parameters[1], parameters[2], parameters[3]);
}

extern "C" void APIENTRY glProgramEnvParameter4dvARB(GLenum target, GLuint index, const GLdouble *parameters)
{
    glProgramEnvParameter4dARB(target, index, parameters[0], parameters[1], parameters[2], parameters[3]);
}

extern "C" void APIENTRY glProgramLocalParameter4fARB(GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    if (RecordInList([=] { glProgramLocalParameter4fARB(target, index, x, y, z, w); }))
        return;
    const GLfloat values[4] = {x, y, z, w};
    SetLocal(target, index, values);
}

extern "C" void APIENTRY glProgramLocalParameter4dARB(GLenum target, GLuint index, GLdouble x, GLdouble y, GLdouble z, GLdouble w)
{
    glProgramLocalParameter4fARB(target, index, static_cast<GLfloat>(x), static_cast<GLfloat>(y), static_cast<GLfloat>(z), static_cast<GLfloat>(w));
}

extern "C" void APIENTRY glProgramLocalParameter4fvARB(GLenum target, GLuint index, const GLfloat *parameters)
{
    glProgramLocalParameter4fARB(target, index, parameters[0], parameters[1], parameters[2], parameters[3]);
}

extern "C" void APIENTRY glProgramLocalParameter4dvARB(GLenum target, GLuint index, const GLdouble *parameters)
{
    glProgramLocalParameter4dARB(target, index, parameters[0], parameters[1], parameters[2], parameters[3]);
}

extern "C" void APIENTRY glGetProgramEnvParameterfvARB(GLenum target, GLuint index, GLfloat *parameters)
{
    GetParameter(target, index, false, parameters);
}

extern "C" void APIENTRY glGetProgramEnvParameterdvARB(GLenum target, GLuint index, GLdouble *parameters)
{
    GetParameter(target, index, false, parameters);
}

extern "C" void APIENTRY glGetProgramLocalParameterfvARB(GLenum target, GLuint index, GLfloat *parameters)
{
    GetParameter(target, index, true, parameters);
}

extern "C" void APIENTRY glGetProgramLocalParameterdvARB(GLenum target, GLuint index, GLdouble *parameters)
{
    GetParameter(target, index, true, parameters);
}

extern "C" void APIENTRY glGetProgramivARB(GLenum target, GLenum name, GLint *values)
{
    Context *context = ContextForTarget(target);
    if (context == nullptr)
        return;
    VertexProgramState &state = context->vertexProgram;
    if (!ProgramValue(state, BoundVertexProgram(state), name, values))
        RecordError(*context, GL_INVALID_ENUM);
}

extern "C" void APIENTRY glGetProgramStringARB(GLenum target, GLenum name, void *string)
{
    Context *context = ContextForTarget(target);
    if (context == nullptr)
        return;
    if (name != GL_PROGRAM_STRING_ARB) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    const std::string &text = BoundVertexProgram(context->vertexProgram).text;
    std::memcpy(string, text.data(), text.size());
}

// --- NV_vertex_program's program objects

extern "C" void APIENTRY glLoadProgramNV(GLenum target, GLuint id, GLsizei length, const GLubyte *program)
{
    GuardAllocations([&] {
        Context *context = ContextForCommand();
        if (context == nullptr)
            return;
        if (target != GL_VERTEX_PROGRAM_NV && target != GL_VERTEX_STATE_PROGRAM_NV) {
            RecordError(*context, GL_INVALID_ENUM);
            return;
        }
        if (id == 0 || length < 0 || program == nullptr) {
            RecordError(*context, GL_INVALID_VALUE);
            return;
        }
        std::string_view text(reinterpret_cast<const char *>(program), static_cast<size_t>(length));
        if (target == GL_VERTEX_STATE_PROGRAM_NV) {
            FailLoad(*context, 0, "vertex state programs (!!VSP1.0) are not supported");
            return;
        }
        VertexProgramObject *object = FindVertexProgram(context->vertexProgram, id, true);
        LoadText(*context, *object, text, {"!!VP1.0", "!!VP1.1"});
    });
}

extern "C" void APIENTRY glBindProgramNV(GLenum target, GLuint id)
{
    glBindProgramARB(target, id);
}

extern "C" void APIENTRY glGenProgramsNV(GLsizei count, GLuint *programs)
{
    GuardAllocations([&] {
        GenerateNames(count, programs);
    });
}

extern "C" void APIENTRY glDeleteProgramsNV(GLsizei count, const GLuint *programs)
{
    DeleteNames(count, programs);
}

extern "C" GLboolean APIENTRY glIsProgramNV(GLuint id)
{
    return IsProgram(id);
}

// Vertex state programs are not supported, so there is none to run.
extern "C" void APIENTRY glExecuteProgramNV(GLenum target, GLuint id, const GLfloat *parameters)
{
    GuardAllocations([&] {
        static_cast<void>(id);
        static_cast<void>(parameters);
        Context *context = ContextForCommand();
        if (context == nullptr)
            return;
        RecordError(*context, target == GL_VERTEX_STATE_PROGRAM_NV ? GL_INVALID_OPERATION : GL_INVALID_ENUM);
    });
}

// Every loaded program is resident: one runs at a time, loaded when it is bound.
extern "C" GLboolean APIENTRY glAreProgramsResidentNV(GLsizei count, const GLuint *programs, GLboolean *residences)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return GL_FALSE;
    for (GLsizei index = 0; index < count; index++) {
        VertexProgramObject *object = FindVertexProgram(context->vertexProgram, programs[index], false);
        if (programs[index] == 0 || object == nullptr || !object->compiled) {
            RecordError(*context, GL_INVALID_VALUE);
            return GL_FALSE;
        }
    }
    static_cast<void>(residences);
    return GL_TRUE;
}

extern "C" void APIENTRY glRequestResidentProgramsNV(GLsizei count, const GLuint *programs)
{
    static_cast<void>(count);
    static_cast<void>(programs);
    // Nothing to do: the bound program is loaded when it draws.
}

extern "C" void APIENTRY glProgramParameter4fNV(GLenum target, GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    glProgramEnvParameter4fARB(target, index, x, y, z, w);
}

extern "C" void APIENTRY glProgramParameter4dNV(GLenum target, GLuint index, GLdouble x, GLdouble y, GLdouble z, GLdouble w)
{
    glProgramEnvParameter4dARB(target, index, x, y, z, w);
}

extern "C" void APIENTRY glProgramParameter4fvNV(GLenum target, GLuint index, const GLfloat *values)
{
    glProgramEnvParameter4fvARB(target, index, values);
}

extern "C" void APIENTRY glProgramParameter4dvNV(GLenum target, GLuint index, const GLdouble *values)
{
    glProgramEnvParameter4dvARB(target, index, values);
}

extern "C" void APIENTRY glProgramParameters4fvNV(GLenum target, GLuint index, GLsizei count, const GLfloat *values)
{
    GuardAllocations([&] {
        if (RecordInList([target, index, copied = std::vector<GLfloat>(values, values + std::max(count, 0) * 4), count] {
                glProgramParameters4fvNV(target, index, count, copied.data());
            })) {
            return;
        }
        SetEnvironment(target, index, count, values);
    });
}

extern "C" void APIENTRY glProgramParameters4dvNV(GLenum target, GLuint index, GLsizei count, const GLdouble *values)
{
    GuardAllocations([&] {
        std::vector<GLfloat> floats(values, values + std::max(count, 0) * 4);
        glProgramParameters4fvNV(target, index, count, floats.data());
    });
}

extern "C" void APIENTRY glGetProgramParameterfvNV(GLenum target, GLuint index, GLenum name, GLfloat *values)
{
    if (name != GL_PROGRAM_PARAMETER_NV) {
        if (Context *context = ContextForCommand())
            RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    GetParameter(target, index, false, values);
}

extern "C" void APIENTRY glGetProgramParameterdvNV(GLenum target, GLuint index, GLenum name, GLdouble *values)
{
    if (name != GL_PROGRAM_PARAMETER_NV) {
        if (Context *context = ContextForCommand())
            RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    GetParameter(target, index, false, values);
}

extern "C" void APIENTRY glGetProgramivNV(GLuint id, GLenum name, GLint *values)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    VertexProgramObject *object = FindVertexProgram(context->vertexProgram, id, false);
    if (id == 0 || object == nullptr) {
        RecordError(*context, GL_INVALID_OPERATION);
        return;
    }
    switch (name) {
    case GL_PROGRAM_TARGET_NV:
        *values = static_cast<GLint>(object->target);
        return;
    case GL_PROGRAM_LENGTH_NV:
        *values = static_cast<GLint>(object->text.size());
        return;
    case GL_PROGRAM_RESIDENT_NV:
        *values = object->compiled ? GL_TRUE : GL_FALSE;
        return;
    default:
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
}

extern "C" void APIENTRY glGetProgramStringNV(GLuint id, GLenum name, GLubyte *program)
{
    Context *context = ContextForCommand();
    if (context == nullptr)
        return;
    VertexProgramObject *object = FindVertexProgram(context->vertexProgram, id, false);
    if (id == 0 || object == nullptr) {
        RecordError(*context, GL_INVALID_OPERATION);
        return;
    }
    if (name != GL_PROGRAM_STRING_NV) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    std::memcpy(program, object->text.data(), object->text.size());
}

// --- NV_vertex_program's tracked matrices

extern "C" void APIENTRY glTrackMatrixNV(GLenum target, GLuint address, GLenum matrix, GLenum transform)
{
    if (RecordInList([=] { glTrackMatrixNV(target, address, matrix, transform); }))
        return;
    Context *context = ContextForTarget(target);
    if (context == nullptr)
        return;
    bool knownMatrix = matrix == GL_NONE || matrix == GL_MODELVIEW || matrix == GL_PROJECTION || matrix == GL_TEXTURE || matrix == GL_MODELVIEW_PROJECTION_NV
                       || (matrix >= GL_TEXTURE0 && matrix < GL_TEXTURE0 + TEXTURE_UNITS)
                       || (matrix >= GL_MATRIX0_NV && matrix < GL_MATRIX0_NV + PROGRAM_MATRICES);
    bool knownTransform = transform == GL_IDENTITY_NV || transform == GL_INVERSE_NV || transform == GL_TRANSPOSE_NV || transform == GL_INVERSE_TRANSPOSE_NV;
    if (!knownMatrix || !knownTransform) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    if (address % 4 != 0 || address >= PROGRAM_ENVIRONMENT_PARAMETERS) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    TrackedMatrix &tracked = context->vertexProgram.tracked[address / 4];
    tracked.matrix = matrix;
    tracked.transform = transform;
    tracked.unit = context->state.transform.activeTextureUnit;
    context->MarkDirty(Dirty::PROGRAM_CONSTANTS);
}

extern "C" void APIENTRY glGetTrackMatrixivNV(GLenum target, GLuint address, GLenum name, GLint *values)
{
    Context *context = ContextForTarget(target);
    if (context == nullptr)
        return;
    if (address % 4 != 0 || address >= PROGRAM_ENVIRONMENT_PARAMETERS) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    const TrackedMatrix &tracked = context->vertexProgram.tracked[address / 4];
    if (name == GL_TRACK_MATRIX_NV)
        *values = static_cast<GLint>(tracked.matrix);
    else if (name == GL_TRACK_MATRIX_TRANSFORM_NV)
        *values = static_cast<GLint>(tracked.transform);
    else
        RecordError(*context, GL_INVALID_ENUM);
}

// --- XODK: microcode assembled offline

extern "C" void APIENTRY glProgramMicrocodeXODK(GLenum target, GLuint id, const GLuint *words, GLsizei count)
{
    GuardAllocations([&] {
        Context *context = ContextForTarget(target);
        if (context == nullptr)
            return;
        std::shared_ptr<const CompiledVertexProgram> compiled = ProgramFromMicrocode(words, count < 0 ? 0 : static_cast<size_t>(count));
        if (!compiled) {
            RecordError(*context, GL_INVALID_VALUE);
            return;
        }
        VertexProgramObject *object = FindVertexProgram(context->vertexProgram, id, true);
        object->target = GL_VERTEX_PROGRAM_ARB;
        object->text.clear();
        object->compiled = std::move(compiled);
        VertexProgramModeChanged(*context);
    });
}

}  // namespace xodk::graphics::gl
