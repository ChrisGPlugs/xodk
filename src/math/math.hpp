// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// 3D maths for titles: vectors, 4 x 4 matrices and quaternions, in the conventions the NV2A takes. Its C API is
// <xodk/math/math.h>.
//
// - Matrices are column-major: columns[3] holds the translation, and a matrix's 16 floats go to a vertex program as they
//   are (gpu::SetProgramConstants(location, matrix.Data(), 4)). A vector is transformed as matrix * vector, so
//   projection * view * model applies model first.
// - Right-handed, with clip-space depth from 0 (near) to 1 (far), as Direct3D and the NV2A have it: the projections below
//   produce that; MakeViewport maps it onto the framebuffer and the depth buffer's range.
// - Angles are radians.
//
// The component arithmetic is inline; the rest is in libxodk. Dot, Cross, Length and Lerp keep their mathematical names.

#pragma once

#include <cmath>

namespace xodk::math {

struct Vector2 {
    float x;
    float y;
};

struct Vector3 {
    float x;
    float y;
    float z;
};

struct Vector4 {
    float x;
    float y;
    float z;
    float w;
};

// A rotation: x, y, z the axis times sin(angle / 2), w cos(angle / 2).
struct Quaternion {
    float x;
    float y;
    float z;
    float w;
};

// Four columns; columns[3] is the translation.
struct Matrix4 {
    Vector4 columns[4];

    // The 16 floats, column after column, as a vertex program's constants take them.
    [[nodiscard]] const float *Data() const
    {
        return &columns[0].x;
    }

    [[nodiscard]] float *Data()
    {
        return &columns[0].x;
    }
};

inline constexpr Quaternion IDENTITY_QUATERNION = {0.0f, 0.0f, 0.0f, 1.0f};

// --- Vector arithmetic

constexpr Vector2 operator+(Vector2 a, Vector2 b)
{
    return {a.x + b.x, a.y + b.y};
}

constexpr Vector2 operator-(Vector2 a, Vector2 b)
{
    return {a.x - b.x, a.y - b.y};
}

constexpr Vector2 operator-(Vector2 a)
{
    return {-a.x, -a.y};
}

constexpr Vector2 operator*(Vector2 a, float scale)
{
    return {a.x * scale, a.y * scale};
}

constexpr Vector2 operator*(float scale, Vector2 a)
{
    return a * scale;
}

constexpr Vector2 operator/(Vector2 a, float divisor)
{
    return {a.x / divisor, a.y / divisor};
}

constexpr Vector3 operator+(Vector3 a, Vector3 b)
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

constexpr Vector3 operator-(Vector3 a, Vector3 b)
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

constexpr Vector3 operator-(Vector3 a)
{
    return {-a.x, -a.y, -a.z};
}

constexpr Vector3 operator*(Vector3 a, float scale)
{
    return {a.x * scale, a.y * scale, a.z * scale};
}

constexpr Vector3 operator*(float scale, Vector3 a)
{
    return a * scale;
}

constexpr Vector3 operator/(Vector3 a, float divisor)
{
    return {a.x / divisor, a.y / divisor, a.z / divisor};
}

constexpr Vector4 operator+(Vector4 a, Vector4 b)
{
    return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
}

constexpr Vector4 operator-(Vector4 a, Vector4 b)
{
    return {a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w};
}

constexpr Vector4 operator-(Vector4 a)
{
    return {-a.x, -a.y, -a.z, -a.w};
}

constexpr Vector4 operator*(Vector4 a, float scale)
{
    return {a.x * scale, a.y * scale, a.z * scale, a.w * scale};
}

constexpr Vector4 operator*(float scale, Vector4 a)
{
    return a * scale;
}

constexpr Vector4 operator/(Vector4 a, float divisor)
{
    return {a.x / divisor, a.y / divisor, a.z / divisor, a.w / divisor};
}

template <typename Vector>
constexpr Vector &operator+=(Vector &a, Vector b)
    requires requires { a + b; }
{
    a = a + b;
    return a;
}

template <typename Vector>
constexpr Vector &operator-=(Vector &a, Vector b)
    requires requires { a - b; }
{
    a = a - b;
    return a;
}

template <typename Vector>
constexpr Vector &operator*=(Vector &a, float scale)
    requires requires { a * scale; }
{
    a = a * scale;
    return a;
}

template <typename Vector>
constexpr Vector &operator/=(Vector &a, float divisor)
    requires requires { a / divisor; }
{
    a = a / divisor;
    return a;
}

constexpr float Dot(Vector2 a, Vector2 b)
{
    return a.x * b.x + a.y * b.y;
}

constexpr float Dot(Vector3 a, Vector3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

constexpr float Dot(Vector4 a, Vector4 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

constexpr Vector3 Cross(Vector3 a, Vector3 b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline float Length(Vector2 a)
{
    return std::sqrt(Dot(a, a));
}

inline float Length(Vector3 a)
{
    return std::sqrt(Dot(a, a));
}

inline float Length(Vector4 a)
{
    return std::sqrt(Dot(a, a));
}

// a at amount 0, b at amount 1.
constexpr Vector2 Lerp(Vector2 a, Vector2 b, float amount)
{
    return a + (b - a) * amount;
}

constexpr Vector3 Lerp(Vector3 a, Vector3 b, float amount)
{
    return a + (b - a) * amount;
}

constexpr Vector4 Lerp(Vector4 a, Vector4 b, float amount)
{
    return a + (b - a) * amount;
}

// a scaled to length 1; a vector too short to have a direction becomes zero.
[[nodiscard]] Vector2 Normalize(Vector2 a);
[[nodiscard]] Vector3 Normalize(Vector3 a);
[[nodiscard]] Vector4 Normalize(Vector4 a);

// --- Matrices

[[nodiscard]] Matrix4 MakeIdentity();
// a * b: applies b first, then a.
[[nodiscard]] Matrix4 Multiply(const Matrix4 &a, const Matrix4 &b);
[[nodiscard]] Vector4 Transform(const Matrix4 &matrix, Vector4 vector);
// The point (w = 1) transformed, without the perspective divide.
[[nodiscard]] Vector3 TransformPoint(const Matrix4 &matrix, Vector3 point);
[[nodiscard]] Matrix4 Invert(const Matrix4 &matrix);
[[nodiscard]] Matrix4 Transpose(const Matrix4 &matrix);

inline Matrix4 operator*(const Matrix4 &a, const Matrix4 &b)
{
    return Multiply(a, b);
}

inline Vector4 operator*(const Matrix4 &matrix, Vector4 vector)
{
    return Transform(matrix, vector);
}

[[nodiscard]] Matrix4 MakeTranslation(Vector3 offset);
[[nodiscard]] Matrix4 MakeScaling(Vector3 scale);
[[nodiscard]] Matrix4 MakeRotationX(float angle);
[[nodiscard]] Matrix4 MakeRotationY(float angle);
[[nodiscard]] Matrix4 MakeRotationZ(float angle);
// A rotation by angle about axis (any length but zero).
[[nodiscard]] Matrix4 MakeRotation(Vector3 axis, float angle);
[[nodiscard]] Matrix4 MakeRotation(Quaternion rotation);

// Projections into the NV2A's clip space (right-handed, depth 0 at nearDistance to 1 at farDistance).
[[nodiscard]] Matrix4 MakePerspective(float verticalFieldOfView, float aspectRatio, float nearDistance, float farDistance);
[[nodiscard]] Matrix4 MakeFrustum(float left, float right, float bottom, float top, float nearDistance, float farDistance);
[[nodiscard]] Matrix4 MakeOrthographic(float left, float right, float bottom, float top, float nearDistance, float farDistance);
// A camera at eye looking at target, up the way up points.
[[nodiscard]] Matrix4 MakeLookAt(Vector3 eye, Vector3 target, Vector3 up);
// Clip space to the framebuffer: x and y onto the rectangle at (x, y) of width x height pixels (y downwards), depth 0..1
// onto minimumDepth..maximumDepth (the depth buffer's range: 65535 for 16 bits, 16777215 for 24). A vertex program that
// writes screen positions applies it after the projection.
[[nodiscard]] Matrix4 MakeViewport(float x, float y, float width, float height, float minimumDepth, float maximumDepth);

// --- Quaternions

[[nodiscard]] Quaternion MakeQuaternion(Vector3 axis, float angle);
// a * b: rotates by b, then by a.
[[nodiscard]] Quaternion Multiply(Quaternion a, Quaternion b);
[[nodiscard]] Quaternion Normalize(Quaternion rotation);
[[nodiscard]] Quaternion Invert(Quaternion rotation);
// The rotation amount of the way from a to b, along the shortest arc.
[[nodiscard]] Quaternion Slerp(Quaternion a, Quaternion b, float amount);
[[nodiscard]] Vector3 Rotate(Quaternion rotation, Vector3 vector);

inline Quaternion operator*(Quaternion a, Quaternion b)
{
    return Multiply(a, b);
}

}  // namespace xodk::math
