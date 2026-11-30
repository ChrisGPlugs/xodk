// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The C API of <xodk/math/math.hpp>: vectors, column-major 4 x 4 matrices and quaternions in the NV2A's conventions
// (right-handed, clip-space depth 0 to 1, radians). Each function calls its C++ twin.

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct xodk_math_vector2 {
    float x;
    float y;
} xodk_math_vector2;

typedef struct xodk_math_vector3 {
    float x;
    float y;
    float z;
} xodk_math_vector3;

typedef struct xodk_math_vector4 {
    float x;
    float y;
    float z;
    float w;
} xodk_math_vector4;

typedef struct xodk_math_quaternion {
    float x;
    float y;
    float z;
    float w;
} xodk_math_quaternion;

// Four columns; columns[3] is the translation. &matrix.columns[0].x is the 16 floats a vertex program takes.
typedef struct xodk_math_matrix4 {
    xodk_math_vector4 columns[4];
} xodk_math_matrix4;

// Vectors
float xodk_math_vector3_dot(xodk_math_vector3 a, xodk_math_vector3 b);
xodk_math_vector3 xodk_math_vector3_cross(xodk_math_vector3 a, xodk_math_vector3 b);
float xodk_math_vector3_length(xodk_math_vector3 a);
xodk_math_vector3 xodk_math_vector3_lerp(xodk_math_vector3 a, xodk_math_vector3 b, float amount);
xodk_math_vector2 xodk_math_vector2_normalize(xodk_math_vector2 a);
xodk_math_vector3 xodk_math_vector3_normalize(xodk_math_vector3 a);
xodk_math_vector4 xodk_math_vector4_normalize(xodk_math_vector4 a);

// Matrices (a * b applies b first)
xodk_math_matrix4 xodk_math_make_identity(void);
xodk_math_matrix4 xodk_math_multiply(const xodk_math_matrix4 *a, const xodk_math_matrix4 *b);
xodk_math_vector4 xodk_math_transform(const xodk_math_matrix4 *matrix, xodk_math_vector4 vector);
xodk_math_vector3 xodk_math_transform_point(const xodk_math_matrix4 *matrix, xodk_math_vector3 point);
xodk_math_matrix4 xodk_math_invert(const xodk_math_matrix4 *matrix);
xodk_math_matrix4 xodk_math_transpose(const xodk_math_matrix4 *matrix);
xodk_math_matrix4 xodk_math_make_translation(xodk_math_vector3 offset);
xodk_math_matrix4 xodk_math_make_scaling(xodk_math_vector3 scale);
xodk_math_matrix4 xodk_math_make_rotation_x(float angle);
xodk_math_matrix4 xodk_math_make_rotation_y(float angle);
xodk_math_matrix4 xodk_math_make_rotation_z(float angle);
xodk_math_matrix4 xodk_math_make_rotation(xodk_math_vector3 axis, float angle);
xodk_math_matrix4 xodk_math_make_rotation_from_quaternion(xodk_math_quaternion rotation);
xodk_math_matrix4 xodk_math_make_perspective(float vertical_field_of_view, float aspect_ratio, float near_distance, float far_distance);
xodk_math_matrix4 xodk_math_make_frustum(float left, float right, float bottom, float top, float near_distance, float far_distance);
xodk_math_matrix4 xodk_math_make_orthographic(float left, float right, float bottom, float top, float near_distance, float far_distance);
xodk_math_matrix4 xodk_math_make_look_at(xodk_math_vector3 eye, xodk_math_vector3 target, xodk_math_vector3 up);
xodk_math_matrix4 xodk_math_make_viewport(float x, float y, float width, float height, float minimum_depth, float maximum_depth);

// Quaternions (a * b rotates by b, then a)
xodk_math_quaternion xodk_math_make_quaternion(xodk_math_vector3 axis, float angle);
xodk_math_quaternion xodk_math_quaternion_multiply(xodk_math_quaternion a, xodk_math_quaternion b);
xodk_math_quaternion xodk_math_quaternion_normalize(xodk_math_quaternion rotation);
xodk_math_quaternion xodk_math_quaternion_invert(xodk_math_quaternion rotation);
xodk_math_quaternion xodk_math_quaternion_slerp(xodk_math_quaternion a, xodk_math_quaternion b, float amount);
xodk_math_vector3 xodk_math_quaternion_rotate(xodk_math_quaternion rotation, xodk_math_vector3 vector);

#ifdef __cplusplus
}
#endif
