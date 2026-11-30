// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The math area's C API (src/math/math.h): each function is one call into its C++ twin. The C structures have
// the C++ ones' layouts, checked here, so they are converted with std::bit_cast.

#include <bit>
#include <cstddef>
#include <xodk/math/math.h>
#include <xodk/math/math.hpp>

using namespace xodk::math;

static_assert(sizeof(xodk_math_vector2) == sizeof(Vector2) && sizeof(xodk_math_vector3) == sizeof(Vector3));
static_assert(sizeof(xodk_math_vector4) == sizeof(Vector4) && sizeof(xodk_math_quaternion) == sizeof(Quaternion));
static_assert(sizeof(xodk_math_matrix4) == sizeof(Matrix4) && offsetof(xodk_math_matrix4, columns) == offsetof(Matrix4, columns));
static_assert(offsetof(xodk_math_vector4, w) == offsetof(Vector4, w) && offsetof(xodk_math_quaternion, w) == offsetof(Quaternion, w));

namespace {

const Matrix4 &MatrixOf(const xodk_math_matrix4 *matrix)
{
    return *reinterpret_cast<const Matrix4 *>(matrix);
}

}  // namespace

// --- Vectors

extern "C" float xodk_math_vector3_dot(xodk_math_vector3 a, xodk_math_vector3 b)
{
    return Dot(std::bit_cast<Vector3>(a), std::bit_cast<Vector3>(b));
}

extern "C" xodk_math_vector3 xodk_math_vector3_cross(xodk_math_vector3 a, xodk_math_vector3 b)
{
    return std::bit_cast<xodk_math_vector3>(Cross(std::bit_cast<Vector3>(a), std::bit_cast<Vector3>(b)));
}

extern "C" float xodk_math_vector3_length(xodk_math_vector3 a)
{
    return Length(std::bit_cast<Vector3>(a));
}

extern "C" xodk_math_vector3 xodk_math_vector3_lerp(xodk_math_vector3 a, xodk_math_vector3 b, float amount)
{
    return std::bit_cast<xodk_math_vector3>(Lerp(std::bit_cast<Vector3>(a), std::bit_cast<Vector3>(b), amount));
}

extern "C" xodk_math_vector2 xodk_math_vector2_normalize(xodk_math_vector2 a)
{
    return std::bit_cast<xodk_math_vector2>(Normalize(std::bit_cast<Vector2>(a)));
}

extern "C" xodk_math_vector3 xodk_math_vector3_normalize(xodk_math_vector3 a)
{
    return std::bit_cast<xodk_math_vector3>(Normalize(std::bit_cast<Vector3>(a)));
}

extern "C" xodk_math_vector4 xodk_math_vector4_normalize(xodk_math_vector4 a)
{
    return std::bit_cast<xodk_math_vector4>(Normalize(std::bit_cast<Vector4>(a)));
}

// --- Matrices

extern "C" xodk_math_matrix4 xodk_math_make_identity(void)
{
    return std::bit_cast<xodk_math_matrix4>(MakeIdentity());
}

extern "C" xodk_math_matrix4 xodk_math_multiply(const xodk_math_matrix4 *a, const xodk_math_matrix4 *b)
{
    return std::bit_cast<xodk_math_matrix4>(Multiply(MatrixOf(a), MatrixOf(b)));
}

extern "C" xodk_math_vector4 xodk_math_transform(const xodk_math_matrix4 *matrix, xodk_math_vector4 vector)
{
    return std::bit_cast<xodk_math_vector4>(Transform(MatrixOf(matrix), std::bit_cast<Vector4>(vector)));
}

extern "C" xodk_math_vector3 xodk_math_transform_point(const xodk_math_matrix4 *matrix, xodk_math_vector3 point)
{
    return std::bit_cast<xodk_math_vector3>(TransformPoint(MatrixOf(matrix), std::bit_cast<Vector3>(point)));
}

extern "C" xodk_math_matrix4 xodk_math_invert(const xodk_math_matrix4 *matrix)
{
    return std::bit_cast<xodk_math_matrix4>(Invert(MatrixOf(matrix)));
}

extern "C" xodk_math_matrix4 xodk_math_transpose(const xodk_math_matrix4 *matrix)
{
    return std::bit_cast<xodk_math_matrix4>(Transpose(MatrixOf(matrix)));
}

extern "C" xodk_math_matrix4 xodk_math_make_translation(xodk_math_vector3 offset)
{
    return std::bit_cast<xodk_math_matrix4>(MakeTranslation(std::bit_cast<Vector3>(offset)));
}

extern "C" xodk_math_matrix4 xodk_math_make_scaling(xodk_math_vector3 scale)
{
    return std::bit_cast<xodk_math_matrix4>(MakeScaling(std::bit_cast<Vector3>(scale)));
}

extern "C" xodk_math_matrix4 xodk_math_make_rotation_x(float angle)
{
    return std::bit_cast<xodk_math_matrix4>(MakeRotationX(angle));
}

extern "C" xodk_math_matrix4 xodk_math_make_rotation_y(float angle)
{
    return std::bit_cast<xodk_math_matrix4>(MakeRotationY(angle));
}

extern "C" xodk_math_matrix4 xodk_math_make_rotation_z(float angle)
{
    return std::bit_cast<xodk_math_matrix4>(MakeRotationZ(angle));
}

extern "C" xodk_math_matrix4 xodk_math_make_rotation(xodk_math_vector3 axis, float angle)
{
    return std::bit_cast<xodk_math_matrix4>(MakeRotation(std::bit_cast<Vector3>(axis), angle));
}

extern "C" xodk_math_matrix4 xodk_math_make_rotation_from_quaternion(xodk_math_quaternion rotation)
{
    return std::bit_cast<xodk_math_matrix4>(MakeRotation(std::bit_cast<Quaternion>(rotation)));
}

extern "C" xodk_math_matrix4 xodk_math_make_perspective(float vertical_field_of_view, float aspect_ratio, float near_distance, float far_distance)
{
    return std::bit_cast<xodk_math_matrix4>(MakePerspective(vertical_field_of_view, aspect_ratio, near_distance, far_distance));
}

extern "C" xodk_math_matrix4 xodk_math_make_frustum(float left, float right, float bottom, float top, float near_distance, float far_distance)
{
    return std::bit_cast<xodk_math_matrix4>(MakeFrustum(left, right, bottom, top, near_distance, far_distance));
}

extern "C" xodk_math_matrix4 xodk_math_make_orthographic(float left, float right, float bottom, float top, float near_distance, float far_distance)
{
    return std::bit_cast<xodk_math_matrix4>(MakeOrthographic(left, right, bottom, top, near_distance, far_distance));
}

extern "C" xodk_math_matrix4 xodk_math_make_look_at(xodk_math_vector3 eye, xodk_math_vector3 target, xodk_math_vector3 up)
{
    return std::bit_cast<xodk_math_matrix4>(MakeLookAt(std::bit_cast<Vector3>(eye), std::bit_cast<Vector3>(target), std::bit_cast<Vector3>(up)));
}

extern "C" xodk_math_matrix4 xodk_math_make_viewport(float x, float y, float width, float height, float minimum_depth, float maximum_depth)
{
    return std::bit_cast<xodk_math_matrix4>(MakeViewport(x, y, width, height, minimum_depth, maximum_depth));
}

// --- Quaternions

extern "C" xodk_math_quaternion xodk_math_make_quaternion(xodk_math_vector3 axis, float angle)
{
    return std::bit_cast<xodk_math_quaternion>(MakeQuaternion(std::bit_cast<Vector3>(axis), angle));
}

extern "C" xodk_math_quaternion xodk_math_quaternion_multiply(xodk_math_quaternion a, xodk_math_quaternion b)
{
    return std::bit_cast<xodk_math_quaternion>(Multiply(std::bit_cast<Quaternion>(a), std::bit_cast<Quaternion>(b)));
}

extern "C" xodk_math_quaternion xodk_math_quaternion_normalize(xodk_math_quaternion rotation)
{
    return std::bit_cast<xodk_math_quaternion>(Normalize(std::bit_cast<Quaternion>(rotation)));
}

extern "C" xodk_math_quaternion xodk_math_quaternion_invert(xodk_math_quaternion rotation)
{
    return std::bit_cast<xodk_math_quaternion>(Invert(std::bit_cast<Quaternion>(rotation)));
}

extern "C" xodk_math_quaternion xodk_math_quaternion_slerp(xodk_math_quaternion a, xodk_math_quaternion b, float amount)
{
    return std::bit_cast<xodk_math_quaternion>(Slerp(std::bit_cast<Quaternion>(a), std::bit_cast<Quaternion>(b), amount));
}

extern "C" xodk_math_vector3 xodk_math_quaternion_rotate(xodk_math_quaternion rotation, xodk_math_vector3 vector)
{
    return std::bit_cast<xodk_math_vector3>(Rotate(std::bit_cast<Quaternion>(rotation), std::bit_cast<Vector3>(vector)));
}
