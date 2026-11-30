// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The vertex and its current values (GL 1.5 §2.7): glVertex, glColor, glNormal, glTexCoord, glMultiTexCoord,
// glSecondaryColor, glFogCoord and glEdgeFlag in each of their types, and glRect. A vertex command adds a vertex to the
// glBegin/glEnd pair (outside a pair it does nothing); the others set a current value, which inside a pair varies per
// vertex. Integer colours and normals are normalised as GL 1.5 table 2.9 says; other values are taken as they are.
// While a display list is compiled the current values go into it (state/display_lists.h): one command per pair holds
// the values the pair ends with.

#include "engines/opengl/api/api.h"

#include "engines/opengl/geometry/geometry.h"
#include "engines/opengl/state/display_lists.h"
#include <algorithm>

namespace xodk::graphics::gl {

namespace {

// --- Conversions

float Plain(GLshort value)
{
    return static_cast<float>(value);
}

float Plain(GLint value)
{
    return static_cast<float>(value);
}

float Plain(GLfloat value)
{
    return value;
}

float Plain(GLdouble value)
{
    return static_cast<float>(value);
}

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

float Normalized(GLfloat value)
{
    return value;
}

float Normalized(GLdouble value)
{
    return static_cast<float>(value);
}

// --- Setting values

// A vertex between glBegin and glEnd (outside a pair glVertex does nothing).
void Vertex(float x, float y, float z, float w)
{
    Context *context = CurrentContext();
    if (context == nullptr || !context->immediate.inside)
        return;
    AddVertex(*context, x, y, z, w);
}

// Runs change on the current values glColor and friends write, for attribute; records the command in a list being
// compiled outside a pair (inside one, EndPrimitive records the values the pair ends with), and marks the attribute as
// varying inside a pair.
template <typename Change>
void ChangeCurrent(Attribute attribute, Change change)
{
    Context *context = CurrentContext();
    if (context == nullptr)
        return;
    bool inside = context->immediate.inside;
    if (IsRecording(*context) && !inside) {
        RecordCommand(*context, [change] {
            if (Context *current = CurrentContext())
                change(current->state.current);
        });
    }
    // The context's values, or the list's while it is compiled only.
    change(VertexValues(*context));
    if (inside)
        context->immediate.changed |= MaskOf(attribute);
}

void SetColor(float red, float green, float blue, float alpha)
{
    ChangeCurrent(Attribute::COLOR, [=](CurrentValues &current) {
        current.color[0] = red;
        current.color[1] = green;
        current.color[2] = blue;
        current.color[3] = alpha;
    });
}

void SetNormal(float x, float y, float z)
{
    ChangeCurrent(Attribute::NORMAL, [=](CurrentValues &current) {
        current.normal[0] = x;
        current.normal[1] = y;
        current.normal[2] = z;
    });
}

void SetSecondaryColor(float red, float green, float blue)
{
    ChangeCurrent(Attribute::SECONDARY_COLOR, [=](CurrentValues &current) {
        current.secondaryColor[0] = red;
        current.secondaryColor[1] = green;
        current.secondaryColor[2] = blue;
    });
}

void SetFogCoordinate(float coordinate)
{
    ChangeCurrent(Attribute::FOG_COORDINATE, [=](CurrentValues &current) {
        current.fogCoordinate = coordinate;
    });
}

void SetCoordinatesOfUnit(int unit, float s, float t, float r, float q)
{
    auto attribute = static_cast<Attribute>(static_cast<int>(Attribute::TEXTURE0) + unit);
    ChangeCurrent(attribute, [=](CurrentValues &current) {
        GLfloat *coordinates = current.textureCoordinates[unit];
        coordinates[0] = s;
        coordinates[1] = t;
        coordinates[2] = r;
        coordinates[3] = q;
    });
}

// glTexCoord sets unit 0's coordinates.
void SetTextureCoordinates(float s, float t, float r, float q)
{
    SetCoordinatesOfUnit(0, s, t, r, q);
}

// glMultiTexCoord: target is GL_TEXTUREn; another value is GL_INVALID_ENUM.
void SetUnitTextureCoordinates(GLenum target, float s, float t, float r, float q)
{
    if (target < GL_TEXTURE0 || target >= GL_TEXTURE0 + TEXTURE_UNITS) {
        if (Context *context = CurrentContext())
            RecordError(*context, GL_INVALID_ENUM);
        return;
    }
    SetCoordinatesOfUnit(static_cast<int>(target - GL_TEXTURE0), s, t, r, q);
}

// glRect: a polygon of the rectangle's four corners at z 0, as GL 1.5 §2.10 says.
template <typename Value>
void Rectangle(Value x1, Value y1, Value x2, Value y2)
{
    glBegin(GL_POLYGON);
    glVertex2f(static_cast<float>(x1), static_cast<float>(y1));
    glVertex2f(static_cast<float>(x2), static_cast<float>(y1));
    glVertex2f(static_cast<float>(x2), static_cast<float>(y2));
    glVertex2f(static_cast<float>(x1), static_cast<float>(y2));
    glEnd();
}

}  // namespace

// --- glFogCoord (GL 1.4, EXT_fog_coord) and glEdgeFlag

extern "C" void APIENTRY glFogCoordf(GLfloat coordinate)
{
    SetFogCoordinate(coordinate);
}

extern "C" void APIENTRY glFogCoordfv(const GLfloat *coordinate)
{
    SetFogCoordinate(coordinate[0]);
}

extern "C" void APIENTRY glFogCoordd(GLdouble coordinate)
{
    SetFogCoordinate(static_cast<float>(coordinate));
}

extern "C" void APIENTRY glFogCoorddv(const GLdouble *coordinate)
{
    SetFogCoordinate(static_cast<float>(coordinate[0]));
}

extern "C" void APIENTRY glFogCoordfEXT(GLfloat coordinate)
{
    SetFogCoordinate(coordinate);
}

extern "C" void APIENTRY glFogCoordfvEXT(const GLfloat *coordinate)
{
    SetFogCoordinate(coordinate[0]);
}

extern "C" void APIENTRY glFogCoorddEXT(GLdouble coordinate)
{
    SetFogCoordinate(static_cast<float>(coordinate));
}

extern "C" void APIENTRY glFogCoorddvEXT(const GLdouble *coordinate)
{
    SetFogCoordinate(static_cast<float>(coordinate[0]));
}

// Edge flags mark polygon edges for GL_LINE polygon mode; the NV2A draws every edge, so the flag is only kept.
extern "C" void APIENTRY glEdgeFlag(GLboolean flag)
{
    Context *context = CurrentContext();
    if (context == nullptr)
        return;
    VertexValues(*context).edgeFlag = flag != GL_FALSE;
}

extern "C" void APIENTRY glEdgeFlagv(const GLboolean *flag)
{
    glEdgeFlag(flag[0]);
}

// --- glRect

extern "C" void APIENTRY glRectf(GLfloat x1, GLfloat y1, GLfloat x2, GLfloat y2)
{
    Rectangle(x1, y1, x2, y2);
}

extern "C" void APIENTRY glRectfv(const GLfloat *first, const GLfloat *second)
{
    Rectangle(first[0], first[1], second[0], second[1]);
}

extern "C" void APIENTRY glRectd(GLdouble x1, GLdouble y1, GLdouble x2, GLdouble y2)
{
    Rectangle(x1, y1, x2, y2);
}

extern "C" void APIENTRY glRectdv(const GLdouble *first, const GLdouble *second)
{
    Rectangle(first[0], first[1], second[0], second[1]);
}

extern "C" void APIENTRY glRecti(GLint x1, GLint y1, GLint x2, GLint y2)
{
    Rectangle(x1, y1, x2, y2);
}

extern "C" void APIENTRY glRectiv(const GLint *first, const GLint *second)
{
    Rectangle(first[0], first[1], second[0], second[1]);
}

extern "C" void APIENTRY glRects(GLshort x1, GLshort y1, GLshort x2, GLshort y2)
{
    Rectangle(x1, y1, x2, y2);
}

extern "C" void APIENTRY glRectsv(const GLshort *first, const GLshort *second)
{
    Rectangle(first[0], first[1], second[0], second[1]);
}

// --- glVertex

extern "C" void APIENTRY glVertex2s(GLshort x, GLshort y)
{
    Vertex(Plain(x), Plain(y), 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertex2sv(const GLshort *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertex2i(GLint x, GLint y)
{
    Vertex(Plain(x), Plain(y), 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertex2iv(const GLint *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertex2f(GLfloat x, GLfloat y)
{
    Vertex(Plain(x), Plain(y), 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertex2fv(const GLfloat *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertex2d(GLdouble x, GLdouble y)
{
    Vertex(Plain(x), Plain(y), 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertex2dv(const GLdouble *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glVertex3s(GLshort x, GLshort y, GLshort z)
{
    Vertex(Plain(x), Plain(y), Plain(z), 1.0f);
}

extern "C" void APIENTRY glVertex3sv(const GLshort *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glVertex3i(GLint x, GLint y, GLint z)
{
    Vertex(Plain(x), Plain(y), Plain(z), 1.0f);
}

extern "C" void APIENTRY glVertex3iv(const GLint *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glVertex3f(GLfloat x, GLfloat y, GLfloat z)
{
    Vertex(Plain(x), Plain(y), Plain(z), 1.0f);
}

extern "C" void APIENTRY glVertex3fv(const GLfloat *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glVertex3d(GLdouble x, GLdouble y, GLdouble z)
{
    Vertex(Plain(x), Plain(y), Plain(z), 1.0f);
}

extern "C" void APIENTRY glVertex3dv(const GLdouble *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glVertex4s(GLshort x, GLshort y, GLshort z, GLshort w)
{
    Vertex(Plain(x), Plain(y), Plain(z), Plain(w));
}

extern "C" void APIENTRY glVertex4sv(const GLshort *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glVertex4i(GLint x, GLint y, GLint z, GLint w)
{
    Vertex(Plain(x), Plain(y), Plain(z), Plain(w));
}

extern "C" void APIENTRY glVertex4iv(const GLint *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glVertex4f(GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    Vertex(Plain(x), Plain(y), Plain(z), Plain(w));
}

extern "C" void APIENTRY glVertex4fv(const GLfloat *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glVertex4d(GLdouble x, GLdouble y, GLdouble z, GLdouble w)
{
    Vertex(Plain(x), Plain(y), Plain(z), Plain(w));
}

extern "C" void APIENTRY glVertex4dv(const GLdouble *values)
{
    Vertex(Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

// --- glColor (integers normalised, GL 1.5 table 2.9)

extern "C" void APIENTRY glColor3b(GLbyte red, GLbyte green, GLbyte blue)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), 1.0f);
}

extern "C" void APIENTRY glColor3bv(const GLbyte *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), 1.0f);
}

extern "C" void APIENTRY glColor3s(GLshort red, GLshort green, GLshort blue)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), 1.0f);
}

extern "C" void APIENTRY glColor3sv(const GLshort *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), 1.0f);
}

extern "C" void APIENTRY glColor3i(GLint red, GLint green, GLint blue)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), 1.0f);
}

extern "C" void APIENTRY glColor3iv(const GLint *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), 1.0f);
}

extern "C" void APIENTRY glColor3f(GLfloat red, GLfloat green, GLfloat blue)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), 1.0f);
}

extern "C" void APIENTRY glColor3fv(const GLfloat *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), 1.0f);
}

extern "C" void APIENTRY glColor3d(GLdouble red, GLdouble green, GLdouble blue)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), 1.0f);
}

extern "C" void APIENTRY glColor3dv(const GLdouble *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), 1.0f);
}

extern "C" void APIENTRY glColor3ub(GLubyte red, GLubyte green, GLubyte blue)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), 1.0f);
}

extern "C" void APIENTRY glColor3ubv(const GLubyte *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), 1.0f);
}

extern "C" void APIENTRY glColor3us(GLushort red, GLushort green, GLushort blue)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), 1.0f);
}

extern "C" void APIENTRY glColor3usv(const GLushort *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), 1.0f);
}

extern "C" void APIENTRY glColor3ui(GLuint red, GLuint green, GLuint blue)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), 1.0f);
}

extern "C" void APIENTRY glColor3uiv(const GLuint *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), 1.0f);
}

extern "C" void APIENTRY glColor4b(GLbyte red, GLbyte green, GLbyte blue, GLbyte alpha)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), Normalized(alpha));
}

extern "C" void APIENTRY glColor4bv(const GLbyte *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), Normalized(values[3]));
}

extern "C" void APIENTRY glColor4s(GLshort red, GLshort green, GLshort blue, GLshort alpha)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), Normalized(alpha));
}

extern "C" void APIENTRY glColor4sv(const GLshort *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), Normalized(values[3]));
}

extern "C" void APIENTRY glColor4i(GLint red, GLint green, GLint blue, GLint alpha)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), Normalized(alpha));
}

extern "C" void APIENTRY glColor4iv(const GLint *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), Normalized(values[3]));
}

extern "C" void APIENTRY glColor4f(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), Normalized(alpha));
}

extern "C" void APIENTRY glColor4fv(const GLfloat *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), Normalized(values[3]));
}

extern "C" void APIENTRY glColor4d(GLdouble red, GLdouble green, GLdouble blue, GLdouble alpha)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), Normalized(alpha));
}

extern "C" void APIENTRY glColor4dv(const GLdouble *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), Normalized(values[3]));
}

extern "C" void APIENTRY glColor4ub(GLubyte red, GLubyte green, GLubyte blue, GLubyte alpha)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), Normalized(alpha));
}

extern "C" void APIENTRY glColor4ubv(const GLubyte *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), Normalized(values[3]));
}

extern "C" void APIENTRY glColor4us(GLushort red, GLushort green, GLushort blue, GLushort alpha)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), Normalized(alpha));
}

extern "C" void APIENTRY glColor4usv(const GLushort *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), Normalized(values[3]));
}

extern "C" void APIENTRY glColor4ui(GLuint red, GLuint green, GLuint blue, GLuint alpha)
{
    SetColor(Normalized(red), Normalized(green), Normalized(blue), Normalized(alpha));
}

extern "C" void APIENTRY glColor4uiv(const GLuint *values)
{
    SetColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]), Normalized(values[3]));
}

// --- glNormal

extern "C" void APIENTRY glNormal3b(GLbyte x, GLbyte y, GLbyte z)
{
    SetNormal(Normalized(x), Normalized(y), Normalized(z));
}

extern "C" void APIENTRY glNormal3bv(const GLbyte *values)
{
    SetNormal(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glNormal3s(GLshort x, GLshort y, GLshort z)
{
    SetNormal(Normalized(x), Normalized(y), Normalized(z));
}

extern "C" void APIENTRY glNormal3sv(const GLshort *values)
{
    SetNormal(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glNormal3i(GLint x, GLint y, GLint z)
{
    SetNormal(Normalized(x), Normalized(y), Normalized(z));
}

extern "C" void APIENTRY glNormal3iv(const GLint *values)
{
    SetNormal(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glNormal3f(GLfloat x, GLfloat y, GLfloat z)
{
    SetNormal(Normalized(x), Normalized(y), Normalized(z));
}

extern "C" void APIENTRY glNormal3fv(const GLfloat *values)
{
    SetNormal(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glNormal3d(GLdouble x, GLdouble y, GLdouble z)
{
    SetNormal(Normalized(x), Normalized(y), Normalized(z));
}

extern "C" void APIENTRY glNormal3dv(const GLdouble *values)
{
    SetNormal(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

// --- glTexCoord and glMultiTexCoord

extern "C" void APIENTRY glTexCoord1s(GLshort s)
{
    SetTextureCoordinates(Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord1sv(const GLshort *values)
{
    SetTextureCoordinates(Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord1i(GLint s)
{
    SetTextureCoordinates(Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord1iv(const GLint *values)
{
    SetTextureCoordinates(Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord1f(GLfloat s)
{
    SetTextureCoordinates(Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord1fv(const GLfloat *values)
{
    SetTextureCoordinates(Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord1d(GLdouble s)
{
    SetTextureCoordinates(Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord1dv(const GLdouble *values)
{
    SetTextureCoordinates(Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord2s(GLshort s, GLshort t)
{
    SetTextureCoordinates(Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord2sv(const GLshort *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord2i(GLint s, GLint t)
{
    SetTextureCoordinates(Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord2iv(const GLint *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord2f(GLfloat s, GLfloat t)
{
    SetTextureCoordinates(Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord2fv(const GLfloat *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord2d(GLdouble s, GLdouble t)
{
    SetTextureCoordinates(Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord2dv(const GLdouble *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glTexCoord3s(GLshort s, GLshort t, GLshort r)
{
    SetTextureCoordinates(Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glTexCoord3sv(const GLshort *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glTexCoord3i(GLint s, GLint t, GLint r)
{
    SetTextureCoordinates(Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glTexCoord3iv(const GLint *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glTexCoord3f(GLfloat s, GLfloat t, GLfloat r)
{
    SetTextureCoordinates(Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glTexCoord3fv(const GLfloat *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glTexCoord3d(GLdouble s, GLdouble t, GLdouble r)
{
    SetTextureCoordinates(Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glTexCoord3dv(const GLdouble *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glTexCoord4s(GLshort s, GLshort t, GLshort r, GLshort q)
{
    SetTextureCoordinates(Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glTexCoord4sv(const GLshort *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glTexCoord4i(GLint s, GLint t, GLint r, GLint q)
{
    SetTextureCoordinates(Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glTexCoord4iv(const GLint *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glTexCoord4f(GLfloat s, GLfloat t, GLfloat r, GLfloat q)
{
    SetTextureCoordinates(Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glTexCoord4fv(const GLfloat *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glTexCoord4d(GLdouble s, GLdouble t, GLdouble r, GLdouble q)
{
    SetTextureCoordinates(Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glTexCoord4dv(const GLdouble *values)
{
    SetTextureCoordinates(Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glMultiTexCoord1s(GLenum target, GLshort s)
{
    SetUnitTextureCoordinates(target, Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1sv(GLenum target, const GLshort *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1sARB(GLenum target, GLshort s)
{
    SetUnitTextureCoordinates(target, Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1svARB(GLenum target, const GLshort *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1i(GLenum target, GLint s)
{
    SetUnitTextureCoordinates(target, Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1iv(GLenum target, const GLint *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1iARB(GLenum target, GLint s)
{
    SetUnitTextureCoordinates(target, Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1ivARB(GLenum target, const GLint *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1f(GLenum target, GLfloat s)
{
    SetUnitTextureCoordinates(target, Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1fv(GLenum target, const GLfloat *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1fARB(GLenum target, GLfloat s)
{
    SetUnitTextureCoordinates(target, Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1fvARB(GLenum target, const GLfloat *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1d(GLenum target, GLdouble s)
{
    SetUnitTextureCoordinates(target, Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1dv(GLenum target, const GLdouble *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1dARB(GLenum target, GLdouble s)
{
    SetUnitTextureCoordinates(target, Plain(s), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord1dvARB(GLenum target, const GLdouble *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), 0.0f, 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2s(GLenum target, GLshort s, GLshort t)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2sv(GLenum target, const GLshort *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2sARB(GLenum target, GLshort s, GLshort t)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2svARB(GLenum target, const GLshort *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2i(GLenum target, GLint s, GLint t)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2iv(GLenum target, const GLint *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2iARB(GLenum target, GLint s, GLint t)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2ivARB(GLenum target, const GLint *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2f(GLenum target, GLfloat s, GLfloat t)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2fv(GLenum target, const GLfloat *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2fARB(GLenum target, GLfloat s, GLfloat t)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2fvARB(GLenum target, const GLfloat *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2d(GLenum target, GLdouble s, GLdouble t)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2dv(GLenum target, const GLdouble *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2dARB(GLenum target, GLdouble s, GLdouble t)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord2dvARB(GLenum target, const GLdouble *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), 0.0f, 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3s(GLenum target, GLshort s, GLshort t, GLshort r)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3sv(GLenum target, const GLshort *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3sARB(GLenum target, GLshort s, GLshort t, GLshort r)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3svARB(GLenum target, const GLshort *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3i(GLenum target, GLint s, GLint t, GLint r)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3iv(GLenum target, const GLint *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3iARB(GLenum target, GLint s, GLint t, GLint r)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3ivARB(GLenum target, const GLint *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3f(GLenum target, GLfloat s, GLfloat t, GLfloat r)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3fv(GLenum target, const GLfloat *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3fARB(GLenum target, GLfloat s, GLfloat t, GLfloat r)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3fvARB(GLenum target, const GLfloat *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3d(GLenum target, GLdouble s, GLdouble t, GLdouble r)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3dv(GLenum target, const GLdouble *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3dARB(GLenum target, GLdouble s, GLdouble t, GLdouble r)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord3dvARB(GLenum target, const GLdouble *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), 1.0f);
}

extern "C" void APIENTRY glMultiTexCoord4s(GLenum target, GLshort s, GLshort t, GLshort r, GLshort q)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glMultiTexCoord4sv(GLenum target, const GLshort *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glMultiTexCoord4sARB(GLenum target, GLshort s, GLshort t, GLshort r, GLshort q)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glMultiTexCoord4svARB(GLenum target, const GLshort *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glMultiTexCoord4i(GLenum target, GLint s, GLint t, GLint r, GLint q)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glMultiTexCoord4iv(GLenum target, const GLint *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glMultiTexCoord4iARB(GLenum target, GLint s, GLint t, GLint r, GLint q)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glMultiTexCoord4ivARB(GLenum target, const GLint *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glMultiTexCoord4f(GLenum target, GLfloat s, GLfloat t, GLfloat r, GLfloat q)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glMultiTexCoord4fv(GLenum target, const GLfloat *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glMultiTexCoord4fARB(GLenum target, GLfloat s, GLfloat t, GLfloat r, GLfloat q)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glMultiTexCoord4fvARB(GLenum target, const GLfloat *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glMultiTexCoord4d(GLenum target, GLdouble s, GLdouble t, GLdouble r, GLdouble q)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glMultiTexCoord4dv(GLenum target, const GLdouble *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

extern "C" void APIENTRY glMultiTexCoord4dARB(GLenum target, GLdouble s, GLdouble t, GLdouble r, GLdouble q)
{
    SetUnitTextureCoordinates(target, Plain(s), Plain(t), Plain(r), Plain(q));
}

extern "C" void APIENTRY glMultiTexCoord4dvARB(GLenum target, const GLdouble *values)
{
    SetUnitTextureCoordinates(target, Plain(values[0]), Plain(values[1]), Plain(values[2]), Plain(values[3]));
}

// --- glSecondaryColor (GL 1.4, EXT_secondary_color)

extern "C" void APIENTRY glSecondaryColor3b(GLbyte red, GLbyte green, GLbyte blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3bv(const GLbyte *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3bEXT(GLbyte red, GLbyte green, GLbyte blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3bvEXT(const GLbyte *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3s(GLshort red, GLshort green, GLshort blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3sv(const GLshort *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3sEXT(GLshort red, GLshort green, GLshort blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3svEXT(const GLshort *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3i(GLint red, GLint green, GLint blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3iv(const GLint *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3iEXT(GLint red, GLint green, GLint blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3ivEXT(const GLint *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3f(GLfloat red, GLfloat green, GLfloat blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3fv(const GLfloat *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3fEXT(GLfloat red, GLfloat green, GLfloat blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3fvEXT(const GLfloat *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3d(GLdouble red, GLdouble green, GLdouble blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3dv(const GLdouble *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3dEXT(GLdouble red, GLdouble green, GLdouble blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3dvEXT(const GLdouble *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3ub(GLubyte red, GLubyte green, GLubyte blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3ubv(const GLubyte *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3ubEXT(GLubyte red, GLubyte green, GLubyte blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3ubvEXT(const GLubyte *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3us(GLushort red, GLushort green, GLushort blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3usv(const GLushort *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3usEXT(GLushort red, GLushort green, GLushort blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3usvEXT(const GLushort *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3ui(GLuint red, GLuint green, GLuint blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3uiv(const GLuint *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

extern "C" void APIENTRY glSecondaryColor3uiEXT(GLuint red, GLuint green, GLuint blue)
{
    SetSecondaryColor(Normalized(red), Normalized(green), Normalized(blue));
}

extern "C" void APIENTRY glSecondaryColor3uivEXT(const GLuint *values)
{
    SetSecondaryColor(Normalized(values[0]), Normalized(values[1]), Normalized(values[2]));
}

}  // namespace xodk::graphics::gl
