// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The generic vertex attributes of vertex programs (ARB_vertex_program §2.7, NV_vertex_program §2.14.1.1): their
// current values (glVertexAttrib*ARB, glVertexAttrib*NV, glVertexAttribs*NV), their arrays (glVertexAttribPointerARB and
// NV, glEnableVertexAttribArrayARB, NV_vertex_program's GL_VERTEX_ATTRIB_ARRAYn_NV client states in capabilities.cpp)
// and their queries. Generic attributes alias the conventional ones as NV_vertex_program sets them out (0 the position,
// 2 the normal, 3 and 4 the colours, 5 the fog coordinate, 8-11 the texture coordinates): setting one sets the other.
// Attribute 0 is the vertex: inside glBegin/glEnd it adds one. The rest (1, 6, 7, 12-15) have values of their own.

#include "engines/opengl/api/api.h"

#include "engines/opengl/geometry/geometry.h"
#include "engines/opengl/state/display_lists.h"
#include <algorithm>
#include <initializer_list>

namespace xodk::graphics::gl {

namespace {

// --- Conversions (GL 1.5 table 2.9 for the normalised ones)

float Normalized(GLbyte value)
{
    return (2.0f * value + 1.0f) / 255.0f;
}

float Normalized(GLubyte value)
{
    return static_cast<float>(value) / 255.0f;
}

float Normalized(GLshort value)
{
    return (2.0f * value + 1.0f) / 65535.0f;
}

float Normalized(GLushort value)
{
    return static_cast<float>(value) / 65535.0f;
}

float Normalized(GLint value)
{
    return static_cast<float>((2.0 * value + 1.0) / 4294967295.0);
}

float Normalized(GLuint value)
{
    return static_cast<float>(value / 4294967295.0);
}

// --- Current values

// Sets generic attribute index to (x, y, z, w): the vertex for 0 (inside a pair), the conventional attribute it aliases,
// or its own value. Outside a pair the command goes into a list being compiled; inside one the attribute varies per
// vertex.
void SetAttribute(GLuint index, float x, float y, float z, float w)
{
    Context *context = CurrentContext();
    if (context == nullptr)
        return;
    if (index >= GENERIC_ATTRIBUTES) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    bool inside = context->immediate.inside;
    if (index == 0) {
        if (inside)
            AddVertex(*context, x, y, z, w);
        return;
    }
    Attribute attribute = GenericAttribute(index);
    auto change = [=](CurrentValues &current) {
        const float value[4] = {x, y, z, w};
        switch (attribute) {
        case Attribute::NORMAL:
            std::copy(value, value + 3, current.normal);
            break;
        case Attribute::COLOR:
            std::copy(value, value + 4, current.color);
            break;
        case Attribute::SECONDARY_COLOR:
            std::copy(value, value + 4, current.secondaryColor);
            break;
        case Attribute::FOG_COORDINATE:
            current.fogCoordinate = x;
            break;
        case Attribute::TEXTURE0:
        case Attribute::TEXTURE1:
        case Attribute::TEXTURE2:
        case Attribute::TEXTURE3:
            std::copy(value, value + 4, current.textureCoordinates[static_cast<int>(attribute) - static_cast<int>(Attribute::TEXTURE0)]);
            break;
        default:
            std::copy(value, value + 4, current.genericAttributes[index]);
            break;
        }
    };
    if (IsRecording(*context) && !inside) {
        RecordCommand(*context, [change] {
            if (Context *current = CurrentContext())
                change(current->state.current);
        });
    }
    ImmediateBatch &batch = context->immediate;
    bool firstInPair = inside && (batch.changed & MaskOf(attribute)) == 0;
    if (firstInPair && (MaskOf(attribute) & PROGRAM_ONLY_ATTRIBUTES) != 0) {
        // The batch's vertices so far do not carry a generic attribute of its own until the pair first sets it: they
        // take the value it had.
        float before[4];
        CurrentValueOf(VertexValues(*context), attribute, before);
        for (uint32_t vertex = 0; vertex < batch.count; vertex++)
            std::copy(before, before + 4, batch.vertices[vertex] + OffsetOf(attribute));
        std::copy(before, before + 4, batch.firstVertex + OffsetOf(attribute));
    }
    change(VertexValues(*context));
    if (inside)
        batch.changed |= MaskOf(attribute);
}

// The first count components of values (the others 0, 0, 1), each converted by convert.
template <typename Value, typename Convert>
void SetAttributeFrom(GLuint index, const Value *values, int count, Convert convert)
{
    float vector[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    for (int component = 0; component < count; component++)
        vector[component] = convert(values[component]);
    SetAttribute(index, vector[0], vector[1], vector[2], vector[3]);
}

template <typename Value>
void SetPlain(GLuint index, const Value *values, int count)
{
    SetAttributeFrom(index, values, count, [](Value value) {
        return static_cast<float>(value);
    });
}

template <typename Value>
void SetNormalized(GLuint index, const Value *values)
{
    SetAttributeFrom(index, values, 4, [](Value value) {
        return Normalized(value);
    });
}

// glVertexAttribs*NV: count attributes from index on, the last first (attribute 0, the vertex, last); NORMALIZED for
// unsigned bytes.
template <bool NORMALIZED, typename Value>
void SetAttributes(GLuint index, GLsizei count, const Value *values, int size)
{
    for (GLsizei offset = count - 1; offset >= 0; offset--) {
        const Value *vector = values + offset * size;
        if constexpr (NORMALIZED)
            SetNormalized(index + static_cast<GLuint>(offset), vector);
        else
            SetPlain(index + static_cast<GLuint>(offset), vector, size);
    }
}

// --- Arrays

// The context and generic array index for a command outside glBegin/glEnd; GL_INVALID_VALUE for an index past 15.
ClientArray *GenericArray(GLuint index, Context **found)
{
    Context *context = CurrentContext();
    *found = context;
    if (context == nullptr || IsInsideBeginEnd(*context))
        return nullptr;
    if (index >= GENERIC_ATTRIBUTES) {
        RecordError(*context, GL_INVALID_VALUE);
        return nullptr;
    }
    return &context->state.arrays.generic[index];
}

void SetGenericArray(GLuint index, GLint size, GLenum type, bool normalized, GLsizei stride, const void *pointer, std::initializer_list<GLenum> types)
{
    Context *context = nullptr;
    ClientArray *array = GenericArray(index, &context);
    if (array == nullptr)
        return;
    if (size < 1 || size > 4 || stride < 0) {
        RecordError(*context, GL_INVALID_VALUE);
        return;
    }
    if (std::find(types.begin(), types.end(), type) == types.end()) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    array->size = size;
    array->type = type;
    array->stride = stride;
    array->pointer = pointer;
    array->buffer = context->state.buffers.array;
    array->normalized = normalized;
}

void SetGenericArrayEnabled(GLuint index, bool enabled)
{
    Context *context = nullptr;
    if (ClientArray *array = GenericArray(index, &context))
        array->enabled = enabled;
}

// --- Queries

// The current value of generic attribute index (1-15).
void CurrentAttribute(const Context &context, GLuint index, float (&value)[4])
{
    Attribute attribute = GenericAttribute(index);
    if ((MaskOf(attribute) & PROGRAM_ONLY_ATTRIBUTES) != 0) {
        std::copy(context.state.current.genericAttributes[index], context.state.current.genericAttributes[index] + 4, value);
        return;
    }
    CurrentValueOf(context.state.current, attribute, value);
    if (attribute == Attribute::NORMAL)
        value[3] = 1.0f;
}

// A generic attribute's array state or current value as glGetVertexAttrib*ARB and *NV ask; GL_INVALID_ENUM for another
// name, GL_INVALID_OPERATION for attribute 0's current value (it has none).
template <typename Value>
void GetAttribute(GLuint index, GLenum name, Value *values)
{
    Context *context = nullptr;
    ClientArray *array = GenericArray(index, &context);
    if (array == nullptr)
        return;
    switch (name) {
    case GL_VERTEX_ATTRIB_ARRAY_ENABLED_ARB:
        values[0] = static_cast<Value>(array->enabled ? 1 : 0);
        return;
    case GL_VERTEX_ATTRIB_ARRAY_SIZE_ARB:
        values[0] = static_cast<Value>(array->size);
        return;
    case GL_VERTEX_ATTRIB_ARRAY_STRIDE_ARB:
        values[0] = static_cast<Value>(array->stride);
        return;
    case GL_VERTEX_ATTRIB_ARRAY_TYPE_ARB:
        values[0] = static_cast<Value>(array->type);
        return;
    case GL_VERTEX_ATTRIB_ARRAY_NORMALIZED_ARB:
        values[0] = static_cast<Value>(array->normalized ? 1 : 0);
        return;
    case GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING_ARB:
        values[0] = static_cast<Value>(array->buffer);
        return;
    case GL_CURRENT_VERTEX_ATTRIB_ARB: {
        if (index == 0) {
            RecordError(*context, GL_INVALID_OPERATION);
            return;
        }
        float value[4];
        CurrentAttribute(*context, index, value);
        for (int component = 0; component < 4; component++)
            values[component] = static_cast<Value>(value[component]);
        return;
    }
    default:
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
}

void GetAttributePointer(GLuint index, GLenum name, void **pointer)
{
    Context *context = nullptr;
    ClientArray *array = GenericArray(index, &context);
    if (array == nullptr)
        return;
    if (name != GL_VERTEX_ATTRIB_ARRAY_POINTER_ARB) {
        RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    *pointer = const_cast<void *>(array->pointer);
}

}  // namespace

// --- ARB_vertex_program: current values

extern "C" void APIENTRY glVertexAttrib1sARB(GLuint index, GLshort x)
{
    SetAttribute(index, x, 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertexAttrib1fARB(GLuint index, GLfloat x)
{
    SetAttribute(index, x, 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertexAttrib1dARB(GLuint index, GLdouble x)
{
    SetAttribute(index, static_cast<float>(x), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertexAttrib2sARB(GLuint index, GLshort x, GLshort y)
{
    SetAttribute(index, x, y, 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertexAttrib2fARB(GLuint index, GLfloat x, GLfloat y)
{
    SetAttribute(index, x, y, 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertexAttrib2dARB(GLuint index, GLdouble x, GLdouble y)
{
    SetAttribute(index, static_cast<float>(x), static_cast<float>(y), 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertexAttrib3sARB(GLuint index, GLshort x, GLshort y, GLshort z)
{
    SetAttribute(index, x, y, z, 1.0f);
}

extern "C" void APIENTRY glVertexAttrib3fARB(GLuint index, GLfloat x, GLfloat y, GLfloat z)
{
    SetAttribute(index, x, y, z, 1.0f);
}

extern "C" void APIENTRY glVertexAttrib3dARB(GLuint index, GLdouble x, GLdouble y, GLdouble z)
{
    SetAttribute(index, static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), 1.0f);
}

extern "C" void APIENTRY glVertexAttrib4sARB(GLuint index, GLshort x, GLshort y, GLshort z, GLshort w)
{
    SetAttribute(index, x, y, z, w);
}

extern "C" void APIENTRY glVertexAttrib4fARB(GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    SetAttribute(index, x, y, z, w);
}

extern "C" void APIENTRY glVertexAttrib4dARB(GLuint index, GLdouble x, GLdouble y, GLdouble z, GLdouble w)
{
    SetAttribute(index, static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), static_cast<float>(w));
}

extern "C" void APIENTRY glVertexAttrib4NubARB(GLuint index, GLubyte x, GLubyte y, GLubyte z, GLubyte w)
{
    SetAttribute(index, Normalized(x), Normalized(y), Normalized(z), Normalized(w));
}

extern "C" void APIENTRY glVertexAttrib1svARB(GLuint index, const GLshort *values)
{
    SetPlain(index, values, 1);
}

extern "C" void APIENTRY glVertexAttrib1fvARB(GLuint index, const GLfloat *values)
{
    SetPlain(index, values, 1);
}

extern "C" void APIENTRY glVertexAttrib1dvARB(GLuint index, const GLdouble *values)
{
    SetPlain(index, values, 1);
}

extern "C" void APIENTRY glVertexAttrib2svARB(GLuint index, const GLshort *values)
{
    SetPlain(index, values, 2);
}

extern "C" void APIENTRY glVertexAttrib2fvARB(GLuint index, const GLfloat *values)
{
    SetPlain(index, values, 2);
}

extern "C" void APIENTRY glVertexAttrib2dvARB(GLuint index, const GLdouble *values)
{
    SetPlain(index, values, 2);
}

extern "C" void APIENTRY glVertexAttrib3svARB(GLuint index, const GLshort *values)
{
    SetPlain(index, values, 3);
}

extern "C" void APIENTRY glVertexAttrib3fvARB(GLuint index, const GLfloat *values)
{
    SetPlain(index, values, 3);
}

extern "C" void APIENTRY glVertexAttrib3dvARB(GLuint index, const GLdouble *values)
{
    SetPlain(index, values, 3);
}

extern "C" void APIENTRY glVertexAttrib4bvARB(GLuint index, const GLbyte *values)
{
    SetPlain(index, values, 4);
}

extern "C" void APIENTRY glVertexAttrib4svARB(GLuint index, const GLshort *values)
{
    SetPlain(index, values, 4);
}

extern "C" void APIENTRY glVertexAttrib4ivARB(GLuint index, const GLint *values)
{
    SetPlain(index, values, 4);
}

extern "C" void APIENTRY glVertexAttrib4ubvARB(GLuint index, const GLubyte *values)
{
    SetPlain(index, values, 4);
}

extern "C" void APIENTRY glVertexAttrib4usvARB(GLuint index, const GLushort *values)
{
    SetPlain(index, values, 4);
}

extern "C" void APIENTRY glVertexAttrib4uivARB(GLuint index, const GLuint *values)
{
    SetPlain(index, values, 4);
}

extern "C" void APIENTRY glVertexAttrib4fvARB(GLuint index, const GLfloat *values)
{
    SetPlain(index, values, 4);
}

extern "C" void APIENTRY glVertexAttrib4dvARB(GLuint index, const GLdouble *values)
{
    SetPlain(index, values, 4);
}

extern "C" void APIENTRY glVertexAttrib4NbvARB(GLuint index, const GLbyte *values)
{
    SetNormalized(index, values);
}

extern "C" void APIENTRY glVertexAttrib4NsvARB(GLuint index, const GLshort *values)
{
    SetNormalized(index, values);
}

extern "C" void APIENTRY glVertexAttrib4NivARB(GLuint index, const GLint *values)
{
    SetNormalized(index, values);
}

extern "C" void APIENTRY glVertexAttrib4NubvARB(GLuint index, const GLubyte *values)
{
    SetNormalized(index, values);
}

extern "C" void APIENTRY glVertexAttrib4NusvARB(GLuint index, const GLushort *values)
{
    SetNormalized(index, values);
}

extern "C" void APIENTRY glVertexAttrib4NuivARB(GLuint index, const GLuint *values)
{
    SetNormalized(index, values);
}

// --- ARB_vertex_program: arrays and queries

extern "C" void APIENTRY glVertexAttribPointerARB(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer)
{
    SetGenericArray(index, size, type, normalized != GL_FALSE, stride, pointer,
                    {GL_BYTE, GL_UNSIGNED_BYTE, GL_SHORT, GL_UNSIGNED_SHORT, GL_INT, GL_UNSIGNED_INT, GL_FLOAT, GL_DOUBLE});
}

extern "C" void APIENTRY glEnableVertexAttribArrayARB(GLuint index)
{
    SetGenericArrayEnabled(index, true);
}

extern "C" void APIENTRY glDisableVertexAttribArrayARB(GLuint index)
{
    SetGenericArrayEnabled(index, false);
}

extern "C" void APIENTRY glGetVertexAttribfvARB(GLuint index, GLenum name, GLfloat *values)
{
    GetAttribute(index, name, values);
}

extern "C" void APIENTRY glGetVertexAttribdvARB(GLuint index, GLenum name, GLdouble *values)
{
    GetAttribute(index, name, values);
}

extern "C" void APIENTRY glGetVertexAttribivARB(GLuint index, GLenum name, GLint *values)
{
    GetAttribute(index, name, values);
}

extern "C" void APIENTRY glGetVertexAttribPointervARB(GLuint index, GLenum name, void **pointer)
{
    GetAttributePointer(index, name, pointer);
}

// --- NV_vertex_program: current values (unsigned bytes normalised, the rest as they are)

extern "C" void APIENTRY glVertexAttrib1sNV(GLuint index, GLshort x)
{
    glVertexAttrib1sARB(index, x);
}

extern "C" void APIENTRY glVertexAttrib1fNV(GLuint index, GLfloat x)
{
    glVertexAttrib1fARB(index, x);
}

extern "C" void APIENTRY glVertexAttrib1dNV(GLuint index, GLdouble x)
{
    glVertexAttrib1dARB(index, x);
}

extern "C" void APIENTRY glVertexAttrib2sNV(GLuint index, GLshort x, GLshort y)
{
    glVertexAttrib2sARB(index, x, y);
}

extern "C" void APIENTRY glVertexAttrib2fNV(GLuint index, GLfloat x, GLfloat y)
{
    glVertexAttrib2fARB(index, x, y);
}

extern "C" void APIENTRY glVertexAttrib2dNV(GLuint index, GLdouble x, GLdouble y)
{
    glVertexAttrib2dARB(index, x, y);
}

extern "C" void APIENTRY glVertexAttrib3sNV(GLuint index, GLshort x, GLshort y, GLshort z)
{
    glVertexAttrib3sARB(index, x, y, z);
}

extern "C" void APIENTRY glVertexAttrib3fNV(GLuint index, GLfloat x, GLfloat y, GLfloat z)
{
    glVertexAttrib3fARB(index, x, y, z);
}

extern "C" void APIENTRY glVertexAttrib3dNV(GLuint index, GLdouble x, GLdouble y, GLdouble z)
{
    glVertexAttrib3dARB(index, x, y, z);
}

extern "C" void APIENTRY glVertexAttrib4sNV(GLuint index, GLshort x, GLshort y, GLshort z, GLshort w)
{
    glVertexAttrib4sARB(index, x, y, z, w);
}

extern "C" void APIENTRY glVertexAttrib4fNV(GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    glVertexAttrib4fARB(index, x, y, z, w);
}

extern "C" void APIENTRY glVertexAttrib4dNV(GLuint index, GLdouble x, GLdouble y, GLdouble z, GLdouble w)
{
    glVertexAttrib4dARB(index, x, y, z, w);
}

extern "C" void APIENTRY glVertexAttrib4ubNV(GLuint index, GLubyte x, GLubyte y, GLubyte z, GLubyte w)
{
    glVertexAttrib4NubARB(index, x, y, z, w);
}

extern "C" void APIENTRY glVertexAttrib1svNV(GLuint index, const GLshort *values)
{
    SetPlain(index, values, 1);
}

extern "C" void APIENTRY glVertexAttrib1fvNV(GLuint index, const GLfloat *values)
{
    SetPlain(index, values, 1);
}

extern "C" void APIENTRY glVertexAttrib1dvNV(GLuint index, const GLdouble *values)
{
    SetPlain(index, values, 1);
}

extern "C" void APIENTRY glVertexAttrib2svNV(GLuint index, const GLshort *values)
{
    SetPlain(index, values, 2);
}

extern "C" void APIENTRY glVertexAttrib2fvNV(GLuint index, const GLfloat *values)
{
    SetPlain(index, values, 2);
}

extern "C" void APIENTRY glVertexAttrib2dvNV(GLuint index, const GLdouble *values)
{
    SetPlain(index, values, 2);
}

extern "C" void APIENTRY glVertexAttrib3svNV(GLuint index, const GLshort *values)
{
    SetPlain(index, values, 3);
}

extern "C" void APIENTRY glVertexAttrib3fvNV(GLuint index, const GLfloat *values)
{
    SetPlain(index, values, 3);
}

extern "C" void APIENTRY glVertexAttrib3dvNV(GLuint index, const GLdouble *values)
{
    SetPlain(index, values, 3);
}

extern "C" void APIENTRY glVertexAttrib4svNV(GLuint index, const GLshort *values)
{
    SetPlain(index, values, 4);
}

extern "C" void APIENTRY glVertexAttrib4fvNV(GLuint index, const GLfloat *values)
{
    SetPlain(index, values, 4);
}

extern "C" void APIENTRY glVertexAttrib4dvNV(GLuint index, const GLdouble *values)
{
    SetPlain(index, values, 4);
}

extern "C" void APIENTRY glVertexAttrib4ubvNV(GLuint index, const GLubyte *values)
{
    SetNormalized(index, values);
}

extern "C" void APIENTRY glVertexAttribs1svNV(GLuint index, GLsizei count, const GLshort *values)
{
    SetAttributes<false>(index, count, values, 1);
}

extern "C" void APIENTRY glVertexAttribs1fvNV(GLuint index, GLsizei count, const GLfloat *values)
{
    SetAttributes<false>(index, count, values, 1);
}

extern "C" void APIENTRY glVertexAttribs1dvNV(GLuint index, GLsizei count, const GLdouble *values)
{
    SetAttributes<false>(index, count, values, 1);
}

extern "C" void APIENTRY glVertexAttribs2svNV(GLuint index, GLsizei count, const GLshort *values)
{
    SetAttributes<false>(index, count, values, 2);
}

extern "C" void APIENTRY glVertexAttribs2fvNV(GLuint index, GLsizei count, const GLfloat *values)
{
    SetAttributes<false>(index, count, values, 2);
}

extern "C" void APIENTRY glVertexAttribs2dvNV(GLuint index, GLsizei count, const GLdouble *values)
{
    SetAttributes<false>(index, count, values, 2);
}

extern "C" void APIENTRY glVertexAttribs3svNV(GLuint index, GLsizei count, const GLshort *values)
{
    SetAttributes<false>(index, count, values, 3);
}

extern "C" void APIENTRY glVertexAttribs3fvNV(GLuint index, GLsizei count, const GLfloat *values)
{
    SetAttributes<false>(index, count, values, 3);
}

extern "C" void APIENTRY glVertexAttribs3dvNV(GLuint index, GLsizei count, const GLdouble *values)
{
    SetAttributes<false>(index, count, values, 3);
}

extern "C" void APIENTRY glVertexAttribs4svNV(GLuint index, GLsizei count, const GLshort *values)
{
    SetAttributes<false>(index, count, values, 4);
}

extern "C" void APIENTRY glVertexAttribs4fvNV(GLuint index, GLsizei count, const GLfloat *values)
{
    SetAttributes<false>(index, count, values, 4);
}

extern "C" void APIENTRY glVertexAttribs4dvNV(GLuint index, GLsizei count, const GLdouble *values)
{
    SetAttributes<false>(index, count, values, 4);
}

extern "C" void APIENTRY glVertexAttribs4ubvNV(GLuint index, GLsizei count, const GLubyte *values)
{
    SetAttributes<true>(index, count, values, 4);
}

// --- NV_vertex_program: arrays and queries

extern "C" void APIENTRY glVertexAttribPointerNV(GLuint index, GLint size, GLenum type, GLsizei stride, const void *pointer)
{
    SetGenericArray(index, size, type, type == GL_UNSIGNED_BYTE, stride, pointer, {GL_UNSIGNED_BYTE, GL_SHORT, GL_FLOAT, GL_DOUBLE});
}

extern "C" void APIENTRY glGetVertexAttribfvNV(GLuint index, GLenum name, GLfloat *values)
{
    GetAttribute(index, name, values);
}

extern "C" void APIENTRY glGetVertexAttribdvNV(GLuint index, GLenum name, GLdouble *values)
{
    GetAttribute(index, name, values);
}

extern "C" void APIENTRY glGetVertexAttribivNV(GLuint index, GLenum name, GLint *values)
{
    GetAttribute(index, name, values);
}

extern "C" void APIENTRY glGetVertexAttribPointervNV(GLuint index, GLenum name, void **pointer)
{
    GetAttributePointer(index, name, pointer);
}

}  // namespace xodk::graphics::gl
