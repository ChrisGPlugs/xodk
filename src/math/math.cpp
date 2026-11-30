// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// xodk::math (<xodk/math/math.hpp>) on cglm, which stays inside libxodk. XODK's types have cglm's layouts (16 floats
// column after column; four floats x, y, z, w), so they are handed to it in place.

// The NV2A's clip space: right-handed, depth 0 (near) to 1 (far). XODK's types carry no 16-byte alignment, so cglm reads
// them with unaligned loads.
#define CGLM_FORCE_DEPTH_ZERO_TO_ONE
#define CGLM_FORCE_RIGHT_HANDED
#define CGLM_ALL_UNALIGNED

#include <cglm/cglm.h>
#include <xodk/math/math.hpp>

namespace xodk::math {

static_assert(sizeof(Matrix4) == sizeof(mat4) && sizeof(Vector4) == sizeof(vec4) && sizeof(Vector3) == sizeof(vec3));
static_assert(sizeof(Vector2) == sizeof(vec2) && sizeof(Quaternion) == sizeof(versor));

namespace {

// cglm's view of XODK's types.
vec4 *ColumnsOf(Matrix4 &matrix)
{
    return reinterpret_cast<vec4 *>(&matrix);
}

vec4 *ColumnsOf(const Matrix4 &matrix)
{
    return reinterpret_cast<vec4 *>(const_cast<Matrix4 *>(&matrix));
}

float *ComponentsOf(Vector2 &vector)
{
    return &vector.x;
}

float *ComponentsOf(Vector3 &vector)
{
    return &vector.x;
}

float *ComponentsOf(Vector4 &vector)
{
    return &vector.x;
}

float *ComponentsOf(Quaternion &rotation)
{
    return &rotation.x;
}

}  // namespace

// --- Vectors

Vector2 Normalize(Vector2 a)
{
    glm_vec2_normalize(ComponentsOf(a));
    return a;
}

Vector3 Normalize(Vector3 a)
{
    glm_vec3_normalize(ComponentsOf(a));
    return a;
}

Vector4 Normalize(Vector4 a)
{
    glm_vec4_normalize(ComponentsOf(a));
    return a;
}

// --- Matrices

Matrix4 MakeIdentity()
{
    Matrix4 identity;
    glm_mat4_identity(ColumnsOf(identity));
    return identity;
}

Matrix4 Multiply(const Matrix4 &a, const Matrix4 &b)
{
    Matrix4 product;
    glm_mat4_mul(ColumnsOf(a), ColumnsOf(b), ColumnsOf(product));
    return product;
}

Vector4 Transform(const Matrix4 &matrix, Vector4 vector)
{
    Vector4 transformed;
    glm_mat4_mulv(ColumnsOf(matrix), ComponentsOf(vector), ComponentsOf(transformed));
    return transformed;
}

Vector3 TransformPoint(const Matrix4 &matrix, Vector3 point)
{
    Vector3 transformed;
    glm_mat4_mulv3(ColumnsOf(matrix), ComponentsOf(point), 1.0f, ComponentsOf(transformed));
    return transformed;
}

Matrix4 Invert(const Matrix4 &matrix)
{
    Matrix4 inverse;
    glm_mat4_inv(ColumnsOf(matrix), ColumnsOf(inverse));
    return inverse;
}

Matrix4 Transpose(const Matrix4 &matrix)
{
    Matrix4 transposed;
    glm_mat4_transpose_to(ColumnsOf(matrix), ColumnsOf(transposed));
    return transposed;
}

Matrix4 MakeTranslation(Vector3 offset)
{
    Matrix4 translation;
    glm_translate_make(ColumnsOf(translation), ComponentsOf(offset));
    return translation;
}

Matrix4 MakeScaling(Vector3 scale)
{
    Matrix4 scaling;
    glm_scale_make(ColumnsOf(scaling), ComponentsOf(scale));
    return scaling;
}

Matrix4 MakeRotationX(float angle)
{
    Matrix4 rotation = MakeIdentity();
    glm_rotate_x(ColumnsOf(rotation), angle, ColumnsOf(rotation));
    return rotation;
}

Matrix4 MakeRotationY(float angle)
{
    Matrix4 rotation = MakeIdentity();
    glm_rotate_y(ColumnsOf(rotation), angle, ColumnsOf(rotation));
    return rotation;
}

Matrix4 MakeRotationZ(float angle)
{
    Matrix4 rotation = MakeIdentity();
    glm_rotate_z(ColumnsOf(rotation), angle, ColumnsOf(rotation));
    return rotation;
}

Matrix4 MakeRotation(Vector3 axis, float angle)
{
    Matrix4 rotation;
    glm_rotate_make(ColumnsOf(rotation), angle, ComponentsOf(axis));
    return rotation;
}

Matrix4 MakeRotation(Quaternion rotation)
{
    Matrix4 matrix;
    glm_quat_mat4(ComponentsOf(rotation), ColumnsOf(matrix));
    return matrix;
}

Matrix4 MakePerspective(float verticalFieldOfView, float aspectRatio, float nearDistance, float farDistance)
{
    Matrix4 projection;
    glm_perspective(verticalFieldOfView, aspectRatio, nearDistance, farDistance, ColumnsOf(projection));
    return projection;
}

Matrix4 MakeFrustum(float left, float right, float bottom, float top, float nearDistance, float farDistance)
{
    Matrix4 projection;
    glm_frustum(left, right, bottom, top, nearDistance, farDistance, ColumnsOf(projection));
    return projection;
}

Matrix4 MakeOrthographic(float left, float right, float bottom, float top, float nearDistance, float farDistance)
{
    Matrix4 projection;
    glm_ortho(left, right, bottom, top, nearDistance, farDistance, ColumnsOf(projection));
    return projection;
}

Matrix4 MakeLookAt(Vector3 eye, Vector3 target, Vector3 up)
{
    Matrix4 view;
    glm_lookat(ComponentsOf(eye), ComponentsOf(target), ComponentsOf(up), ColumnsOf(view));
    return view;
}

Matrix4 MakeViewport(float x, float y, float width, float height, float minimumDepth, float maximumDepth)
{
    Matrix4 viewport = MakeTranslation({x + width / 2.0f, y + height / 2.0f, minimumDepth});
    Vector3 scale = {width / 2.0f, height / -2.0f, maximumDepth - minimumDepth};
    glm_scale(ColumnsOf(viewport), ComponentsOf(scale));
    return viewport;
}

// --- Quaternions

Quaternion MakeQuaternion(Vector3 axis, float angle)
{
    Quaternion rotation;
    glm_quatv(ComponentsOf(rotation), angle, ComponentsOf(axis));
    return rotation;
}

Quaternion Multiply(Quaternion a, Quaternion b)
{
    Quaternion product;
    glm_quat_mul(ComponentsOf(a), ComponentsOf(b), ComponentsOf(product));
    return product;
}

Quaternion Normalize(Quaternion rotation)
{
    glm_quat_normalize(ComponentsOf(rotation));
    return rotation;
}

Quaternion Invert(Quaternion rotation)
{
    Quaternion inverse;
    glm_quat_inv(ComponentsOf(rotation), ComponentsOf(inverse));
    return inverse;
}

Quaternion Slerp(Quaternion a, Quaternion b, float amount)
{
    Quaternion between;
    glm_quat_slerp(ComponentsOf(a), ComponentsOf(b), amount, ComponentsOf(between));
    return between;
}

Vector3 Rotate(Quaternion rotation, Vector3 vector)
{
    Vector3 rotated;
    glm_quat_rotatev(ComponentsOf(rotation), ComponentsOf(vector), ComponentsOf(rotated));
    return rotated;
}

}  // namespace xodk::math
