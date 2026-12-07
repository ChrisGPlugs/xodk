// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Stencil: the stencil buffer and user clip planes in one room. A torus and a box move under a lamp near the
// ceiling, and a mirror hangs on the back wall. The window has a 24-bit depth, 8-bit stencil buffer (Z24S8, asked for
// with SDL_GL_STENCIL_SIZE 8).
//   - Shadows are stencil shadow volumes. Each frame the CPU finds each mesh's silhouette as the lamp sees it (the edges
//     where a triangle facing the lamp meets one facing away) and extrudes it away from the lamp. The room is drawn in
//     ambient light, the volumes count into the stencil buffer with colour and depth writes off, and the lamp's light
//     is added where the count is 0. Z-pass counts the volume faces in front of each pixel; z-fail counts those behind
//     it, which also needs the volume closed (the lit triangles in front, their extruded copies behind) but stays right
//     when the near plane or a clip plane cuts a volume.
//   - The mirror: its quad sets stencil bit 7, and the room is drawn again through a reflection about the mirror's
//     plane, only where that bit is set, with its own shadows counted above the bit. A clip plane (glClipPlane) cuts
//     away everything behind the mirror's plane, such as the pillar outside the room, which would otherwise show in
//     front of the reflection. Depth and stencil are then cleared together and the room is drawn as seen.
//   - The complexity view counts every fragment the frame draws (GL_INCR, depth test off) and colours each pixel by
//     its count, dark blue for 1 to white for 8 or more.
// Every pass keeps GL_KEEP as the stencil-fail operation, as the NV2A culls hidden pixels early (Z-cull) only then
// (sdk/PERFORMANCE.md, section 4).
// After the first frames the title checks that the floor in the torus's shadow is darker than a lit spot and that the
// mirror shows the room, and prints "gl_stencil: PASS ..." or "FAIL ...". A switches the complexity view, X between
// z-pass and z-fail, Y the clip plane; BACK (or Escape) ends the title. The frame rate goes to the debug output once a
// second.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_ttf.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <map>
#include <numbers>
#include <string>
#include <utility>
#include <vector>
#include <xodk.hpp>

namespace {

using xodk::math::Matrix4;
using xodk::math::Vector3;
using xodk::math::Vector4;

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr double CAMERA_NEAR = 0.25;
constexpr double CAMERA_FAR = 150.0;
constexpr double VERTICAL_FIELD_OF_VIEW = 65.0 * std::numbers::pi / 180.0;
constexpr GLfloat CLEAR_COLOR[4] = {0.02f, 0.02f, 0.03f, 1.0f};

// The room: x from -5 to 5, y from 0 (the floor) to 5, z from -4 (the back wall, with the mirror) to 4.
constexpr float ROOM_HALF_WIDTH = 5.0f;
constexpr float ROOM_HEIGHT = 5.0f;
constexpr float ROOM_HALF_DEPTH = 4.0f;
constexpr float MIRROR_Z = -ROOM_HALF_DEPTH;
constexpr float MIRROR_LEFT = -2.5f;
constexpr float MIRROR_RIGHT = 2.5f;
constexpr float MIRROR_BOTTOM = 0.7f;
constexpr float MIRROR_TOP = 3.7f;

// Stencil bit 7 marks the mirror; the bits below it count shadow volumes and fragments.
constexpr GLint MIRROR_BIT = 0x80;
constexpr GLuint COUNT_BITS = 0x7F;
constexpr GLuint ALL_BITS = 0xFF;

static_assert(sizeof(Vector3) == 3 * sizeof(float), "volume vertices go to glVertexPointer as they are");

struct Color {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
};

// Z-pass counts the shadow volume faces in front of each pixel, z-fail those behind it.
enum class ShadowVolumeMethod : uint8_t {
    Z_PASS,
    Z_FAIL,
};

// What the pad has chosen.
struct Settings {
    ShadowVolumeMethod method = ShadowVolumeMethod::Z_FAIL;
    bool clipPlane = true;
    bool complexity = false;
};

// --- Buffer objects

// A buffer object offset as the pointer argument gl*Pointer and glDrawRangeElements take.
const void *BufferOffset(size_t bytes)
{
    return reinterpret_cast<const void *>(bytes);
}

// --- The room

// A room vertex in its buffer object: the colour as 4 bytes, which the NV2A reads in place.
struct RoomVertex {
    float position[3];
    float normal[3];
    uint8_t color[4];
};

static_assert(sizeof(RoomVertex) == 28, "the room's vertex layout");

// Where each part of the room lies in its buffer object, in vertices.
struct VertexRange {
    GLint first;
    GLsizei count;
};

struct Room {
    GLuint buffer;
    VertexRange shared;    // floor, ceiling, side and front walls, and the pillar outside: drawn in both views
    VertexRange backWall;  // the back wall around the mirror and the mirror's frame: the room as seen only
    VertexRange mirror;    // the mirror's quad (its colour is the glass's tint)
};

// A flat panel from corner along the edges alongU and alongV, cut into cellsU x cellsV cells (the lighting is computed
// at the vertices) chequered in two colours; it faces along alongU x alongV.
void AddPanel(std::vector<RoomVertex> &vertices, Vector3 corner, Vector3 alongU, Vector3 alongV, int cellsU, int cellsV, Color first,
              Color second)
{
    Vector3 normal = xodk::math::Normalize(xodk::math::Cross(alongU, alongV));
    auto addVertex = [&](int u, int v, Color color) {
        float alongUFraction = static_cast<float>(u) / static_cast<float>(cellsU);
        float alongVFraction = static_cast<float>(v) / static_cast<float>(cellsV);
        Vector3 position = corner + alongU * alongUFraction + alongV * alongVFraction;
        vertices.push_back({{position.x, position.y, position.z}, {normal.x, normal.y, normal.z}, {color.red, color.green, color.blue, 255}});
    };
    for (int v = 0; v < cellsV; v++) {
        for (int u = 0; u < cellsU; u++) {
            Color color = (u + v) % 2 == 0 ? first : second;
            addVertex(u, v, color);
            addVertex(u + 1, v, color);
            addVertex(u + 1, v + 1, color);
            addVertex(u, v, color);
            addVertex(u + 1, v + 1, color);
            addVertex(u, v + 1, color);
        }
    }
}

// A box standing on the floor (no bottom face), its faces outwards.
void AddBox(std::vector<RoomVertex> &vertices, Vector3 low, Vector3 high, Color color)
{
    Vector3 size = high - low;
    AddPanel(vertices, {low.x, low.y, high.z}, {size.x, 0.0f, 0.0f}, {0.0f, size.y, 0.0f}, 1, 4, color, color);
    AddPanel(vertices, {high.x, low.y, low.z}, {-size.x, 0.0f, 0.0f}, {0.0f, size.y, 0.0f}, 1, 4, color, color);
    AddPanel(vertices, {high.x, low.y, high.z}, {0.0f, 0.0f, -size.z}, {0.0f, size.y, 0.0f}, 1, 4, color, color);
    AddPanel(vertices, {low.x, low.y, low.z}, {0.0f, 0.0f, size.z}, {0.0f, size.y, 0.0f}, 1, 4, color, color);
    AddPanel(vertices, {low.x, high.y, high.z}, {size.x, 0.0f, 0.0f}, {0.0f, 0.0f, -size.z}, 1, 1, color, color);
}

VertexRange RangeSince(const std::vector<RoomVertex> &vertices, size_t start)
{
    return {static_cast<GLint>(start), static_cast<GLsizei>(vertices.size() - start)};
}

Room BuildRoom()
{
    constexpr Color FLOOR_LIGHT{205, 180, 150};
    constexpr Color FLOOR_DARK{120, 85, 60};
    constexpr Color WALL_LIGHT{215, 210, 195};
    constexpr Color WALL_DARK{190, 185, 170};
    constexpr Color FRONT_LIGHT{110, 150, 200};
    constexpr Color FRONT_DARK{70, 100, 160};
    constexpr Color FRAME{70, 45, 30};
    constexpr Color PILLAR{230, 40, 200};
    constexpr float W = ROOM_HALF_WIDTH;
    constexpr float D = ROOM_HALF_DEPTH;
    constexpr float H = ROOM_HEIGHT;
    std::vector<RoomVertex> vertices;
    Room room{};

    AddPanel(vertices, {-W, 0.0f, D}, {2 * W, 0.0f, 0.0f}, {0.0f, 0.0f, -2 * D}, 20, 16, FLOOR_LIGHT, FLOOR_DARK);
    AddPanel(vertices, {-W, H, -D}, {2 * W, 0.0f, 0.0f}, {0.0f, 0.0f, 2 * D}, 10, 8, WALL_LIGHT, WALL_LIGHT);
    AddPanel(vertices, {-W, 0.0f, -D}, {0.0f, H, 0.0f}, {0.0f, 0.0f, 2 * D}, 10, 16, WALL_LIGHT, WALL_DARK);
    AddPanel(vertices, {W, 0.0f, D}, {0.0f, H, 0.0f}, {0.0f, 0.0f, -2 * D}, 10, 16, WALL_LIGHT, WALL_DARK);
    AddPanel(vertices, {W, 0.0f, D}, {-2 * W, 0.0f, 0.0f}, {0.0f, H, 0.0f}, 10, 5, FRONT_LIGHT, FRONT_DARK);
    // Outside the room, behind the mirror: only the clip plane keeps it out of the reflection.
    AddBox(vertices, {-0.7f, 0.0f, MIRROR_Z - 2.5f}, {0.7f, 4.2f, MIRROR_Z - 1.1f}, PILLAR);
    room.shared = RangeSince(vertices, 0);

    size_t backWallStart = vertices.size();
    AddPanel(vertices, {-W, 0.0f, -D}, {MIRROR_LEFT + W, 0.0f, 0.0f}, {0.0f, H, 0.0f}, 5, 10, WALL_LIGHT, WALL_DARK);
    AddPanel(vertices, {MIRROR_RIGHT, 0.0f, -D}, {W - MIRROR_RIGHT, 0.0f, 0.0f}, {0.0f, H, 0.0f}, 5, 10, WALL_LIGHT, WALL_DARK);
    AddPanel(vertices, {MIRROR_LEFT, 0.0f, -D}, {MIRROR_RIGHT - MIRROR_LEFT, 0.0f, 0.0f}, {0.0f, MIRROR_BOTTOM, 0.0f}, 10, 1, WALL_LIGHT, WALL_DARK);
    AddPanel(vertices, {MIRROR_LEFT, MIRROR_TOP, -D}, {MIRROR_RIGHT - MIRROR_LEFT, 0.0f, 0.0f}, {0.0f, H - MIRROR_TOP, 0.0f}, 10, 3, WALL_LIGHT,
             WALL_DARK);
    // The frame: four strips a little in front of the wall, around the glass.
    constexpr float FRAME_WIDTH = 0.15f;
    constexpr float FRAME_Z = -D + 0.02f;
    AddPanel(vertices, {MIRROR_LEFT - FRAME_WIDTH, MIRROR_BOTTOM - FRAME_WIDTH, FRAME_Z}, {MIRROR_RIGHT - MIRROR_LEFT + 2 * FRAME_WIDTH, 0.0f, 0.0f},
             {0.0f, FRAME_WIDTH, 0.0f}, 8, 1, FRAME, FRAME);
    AddPanel(vertices, {MIRROR_LEFT - FRAME_WIDTH, MIRROR_TOP, FRAME_Z}, {MIRROR_RIGHT - MIRROR_LEFT + 2 * FRAME_WIDTH, 0.0f, 0.0f},
             {0.0f, FRAME_WIDTH, 0.0f}, 8, 1, FRAME, FRAME);
    AddPanel(vertices, {MIRROR_LEFT - FRAME_WIDTH, MIRROR_BOTTOM, FRAME_Z}, {FRAME_WIDTH, 0.0f, 0.0f}, {0.0f, MIRROR_TOP - MIRROR_BOTTOM, 0.0f}, 1, 6,
             FRAME, FRAME);
    AddPanel(vertices, {MIRROR_RIGHT, MIRROR_BOTTOM, FRAME_Z}, {FRAME_WIDTH, 0.0f, 0.0f}, {0.0f, MIRROR_TOP - MIRROR_BOTTOM, 0.0f}, 1, 6, FRAME,
             FRAME);
    room.backWall = RangeSince(vertices, backWallStart);

    size_t mirrorStart = vertices.size();
    AddPanel(vertices, {MIRROR_LEFT, MIRROR_BOTTOM, MIRROR_Z}, {MIRROR_RIGHT - MIRROR_LEFT, 0.0f, 0.0f}, {0.0f, MIRROR_TOP - MIRROR_BOTTOM, 0.0f}, 1, 1,
             {180, 200, 230}, {180, 200, 230});
    for (size_t index = mirrorStart; index < vertices.size(); index++)
        vertices[index].color[3] = 30;
    room.mirror = RangeSince(vertices, mirrorStart);

    glGenBuffers(1, &room.buffer);
    glBindBuffer(GL_ARRAY_BUFFER, room.buffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(RoomVertex)), vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return room;
}

// Draws the ranges of the room, with their colours (the lights take them through GL_COLOR_MATERIAL).
void DrawRoomRanges(const Room &room, std::initializer_list<VertexRange> ranges)
{
    glBindBuffer(GL_ARRAY_BUFFER, room.buffer);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(RoomVertex), BufferOffset(offsetof(RoomVertex, position)));
    glNormalPointer(GL_FLOAT, sizeof(RoomVertex), BufferOffset(offsetof(RoomVertex, normal)));
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(RoomVertex), BufferOffset(offsetof(RoomVertex, color)));
    for (const VertexRange &range : ranges)
        glDrawArrays(GL_TRIANGLES, range.first, range.count);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// --- The shadow casters

constexpr uint16_t NO_TRIANGLE = 0xFFFF;

// An edge of a closed mesh: first to second runs the way ownTriangle winds; otherTriangle has it the other way.
struct Edge {
    uint16_t first;
    uint16_t second;
    uint16_t ownTriangle;
    uint16_t otherTriangle;
};

// A closed mesh that casts shadows: its corners and triangles (counter-clockwise from outside) for the volumes, and
// its vertices with normals in buffer objects for drawing.
struct ShadowCaster {
    std::vector<Vector3> corners;
    std::vector<std::array<uint16_t, 3>> triangles;
    std::vector<Edge> edges;
    GLuint vertexBuffer = 0;
    GLuint indexBuffer = 0;
    GLsizei vertexCount = 0;
    GLsizei indexCount = 0;
    Color color{};
};

// Pairs each triangle edge with the triangle that shares it the other way round; false when the mesh is not closed.
bool FindEdges(ShadowCaster &caster)
{
    std::map<std::pair<uint16_t, uint16_t>, size_t> edgeOf;
    for (size_t triangle = 0; triangle < caster.triangles.size(); triangle++) {
        for (int side = 0; side < 3; side++) {
            uint16_t first = caster.triangles[triangle][static_cast<size_t>(side)];
            uint16_t second = caster.triangles[triangle][static_cast<size_t>((side + 1) % 3)];
            std::pair<uint16_t, uint16_t> key = std::minmax(first, second);
            auto found = edgeOf.find(key);
            if (found == edgeOf.end()) {
                edgeOf.emplace(key, caster.edges.size());
                caster.edges.push_back({first, second, static_cast<uint16_t>(triangle), NO_TRIANGLE});
            } else {
                caster.edges[found->second].otherTriangle = static_cast<uint16_t>(triangle);
            }
        }
    }
    for (const Edge &edge : caster.edges) {
        if (edge.otherTriangle == NO_TRIANGLE)
            return false;
    }
    return true;
}

// The drawing vertices (position and normal, interleaved) and indices into buffer objects.
void UploadCaster(ShadowCaster &caster, const std::vector<GLfloat> &vertices, const std::vector<GLushort> &indices)
{
    glGenBuffers(1, &caster.vertexBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, caster.vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(GLfloat)), vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glGenBuffers(1, &caster.indexBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, caster.indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(GLushort)), indices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    caster.vertexCount = static_cast<GLsizei>(vertices.size() / 6);
    caster.indexCount = static_cast<GLsizei>(indices.size());
}

constexpr int RING_SEGMENTS = 28;
constexpr int TUBE_SEGMENTS = 12;
constexpr float RING_RADIUS = 1.0f;
constexpr float TUBE_RADIUS = 0.32f;

// A torus around the y axis, its corners shared between neighbouring triangles (smooth normals).
ShadowCaster BuildTorus()
{
    constexpr float FULL_TURN = 2.0f * std::numbers::pi_v<float>;
    ShadowCaster caster;
    caster.color = {70, 130, 235};
    std::vector<GLfloat> vertices;
    for (int ring = 0; ring < RING_SEGMENTS; ring++) {
        float u = FULL_TURN * static_cast<float>(ring) / RING_SEGMENTS;
        for (int tube = 0; tube < TUBE_SEGMENTS; tube++) {
            float v = FULL_TURN * static_cast<float>(tube) / TUBE_SEGMENTS;
            Vector3 normal{std::cos(v) * std::cos(u), std::sin(v), std::cos(v) * std::sin(u)};
            Vector3 position = Vector3{RING_RADIUS * std::cos(u), 0.0f, RING_RADIUS * std::sin(u)} + TUBE_RADIUS * normal;
            caster.corners.push_back(position);
            vertices.insert(vertices.end(), {position.x, position.y, position.z, normal.x, normal.y, normal.z});
        }
    }
    auto corner = [](int ring, int tube) {
        return static_cast<uint16_t>((ring % RING_SEGMENTS) * TUBE_SEGMENTS + tube % TUBE_SEGMENTS);
    };
    for (int ring = 0; ring < RING_SEGMENTS; ring++) {
        for (int tube = 0; tube < TUBE_SEGMENTS; tube++) {
            // Tube direction first, then ring direction: counter-clockwise from outside.
            caster.triangles.push_back({corner(ring, tube), corner(ring, tube + 1), corner(ring + 1, tube + 1)});
            caster.triangles.push_back({corner(ring, tube), corner(ring + 1, tube + 1), corner(ring + 1, tube)});
        }
    }
    std::vector<GLushort> indices;
    for (const auto &triangle : caster.triangles)
        indices.insert(indices.end(), triangle.begin(), triangle.end());
    UploadCaster(caster, vertices, indices);
    return caster;
}

constexpr float BOX_HALF_SIZE = 0.45f;

// A cube: eight shared corners for the volumes, 24 vertices with flat normals for drawing.
ShadowCaster BuildCube()
{
    // Corner n has x, y, z positive where its bits 0, 1, 2 are set; each face lists its corners counter-clockwise from
    // outside.
    static constexpr uint16_t FACES[6][4] = {{1, 3, 7, 5}, {0, 4, 6, 2}, {2, 6, 7, 3}, {0, 1, 5, 4}, {4, 5, 7, 6}, {0, 2, 3, 1}};
    static constexpr float NORMALS[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    ShadowCaster caster;
    caster.color = {235, 150, 60};
    for (int index = 0; index < 8; index++) {
        caster.corners.push_back({(index & 1) != 0 ? BOX_HALF_SIZE : -BOX_HALF_SIZE, (index & 2) != 0 ? BOX_HALF_SIZE : -BOX_HALF_SIZE,
                                  (index & 4) != 0 ? BOX_HALF_SIZE : -BOX_HALF_SIZE});
    }
    std::vector<GLfloat> vertices;
    std::vector<GLushort> indices;
    for (int face = 0; face < 6; face++) {
        const uint16_t *quad = FACES[face];
        caster.triangles.push_back({quad[0], quad[1], quad[2]});
        caster.triangles.push_back({quad[0], quad[2], quad[3]});
        auto first = static_cast<GLushort>(vertices.size() / 6);
        for (int corner = 0; corner < 4; corner++) {
            Vector3 position = caster.corners[quad[corner]];
            vertices.insert(vertices.end(), {position.x, position.y, position.z, NORMALS[face][0], NORMALS[face][1], NORMALS[face][2]});
        }
        indices.insert(indices.end(), {first, static_cast<GLushort>(first + 1), static_cast<GLushort>(first + 2), first,
                                       static_cast<GLushort>(first + 2), static_cast<GLushort>(first + 3)});
    }
    UploadCaster(caster, vertices, indices);
    return caster;
}

// Draws the caster's mesh in color, in model coordinates.
void DrawCaster(const ShadowCaster &caster, Color color)
{
    constexpr GLsizei STRIDE = 6 * sizeof(GLfloat);
    glColor4ub(color.red, color.green, color.blue, 255);
    glBindBuffer(GL_ARRAY_BUFFER, caster.vertexBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, caster.indexBuffer);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glVertexPointer(3, GL_FLOAT, STRIDE, BufferOffset(0));
    glNormalPointer(GL_FLOAT, STRIDE, BufferOffset(3 * sizeof(GLfloat)));
    glDrawRangeElements(GL_TRIANGLES, 0, static_cast<GLuint>(caster.vertexCount - 1), caster.indexCount, GL_UNSIGNED_SHORT, BufferOffset(0));
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// --- Shadow volumes

// How far the silhouette is pushed away from the lamp: well past the room, and well inside the far plane, which a
// z-fail volume must not reach.
constexpr float EXTRUSION = 40.0f;

// The caster's shadow volume in its model coordinates, as triangles facing out of the volume, for a lamp at
// lampPosition (model coordinates). Z-fail also gets the caps: the triangles facing the lamp, and their extruded
// copies turned round.
void BuildShadowVolume(const ShadowCaster &caster, Vector3 lampPosition, ShadowVolumeMethod method, std::vector<Vector3> &volume)
{
    volume.clear();
    std::vector<bool> facesLamp(caster.triangles.size());
    for (size_t index = 0; index < caster.triangles.size(); index++) {
        const auto &triangle = caster.triangles[index];
        Vector3 a = caster.corners[triangle[0]];
        Vector3 normal = xodk::math::Cross(caster.corners[triangle[1]] - a, caster.corners[triangle[2]] - a);
        facesLamp[index] = xodk::math::Dot(normal, lampPosition - a) > 0.0f;
    }
    auto extruded = [&](uint16_t corner) {
        Vector3 position = caster.corners[corner];
        return position + xodk::math::Normalize(position - lampPosition) * EXTRUSION;
    };
    // The silhouette: each edge between a triangle facing the lamp and one facing away becomes a quad running from the
    // edge away from the lamp, wound as the lit triangle winds the edge.
    for (const Edge &edge : caster.edges) {
        bool ownLit = facesLamp[edge.ownTriangle];
        if (ownLit == facesLamp[edge.otherTriangle])
            continue;
        uint16_t first = ownLit ? edge.first : edge.second;
        uint16_t second = ownLit ? edge.second : edge.first;
        Vector3 near0 = caster.corners[first];
        Vector3 near1 = caster.corners[second];
        Vector3 far0 = extruded(first);
        Vector3 far1 = extruded(second);
        volume.insert(volume.end(), {near0, far0, far1, near0, far1, near1});
    }
    if (method == ShadowVolumeMethod::Z_PASS)
        return;
    for (size_t index = 0; index < caster.triangles.size(); index++) {
        if (!facesLamp[index])
            continue;
        const auto &triangle = caster.triangles[index];
        volume.insert(volume.end(), {caster.corners[triangle[0]], caster.corners[triangle[1]], caster.corners[triangle[2]]});
        volume.insert(volume.end(), {extruded(triangle[2]), extruded(triangle[1]), extruded(triangle[0])});
    }
}

// --- The frame's scene

// Where everything is at one moment.
struct Scene {
    Vector3 lamp;
    Matrix4 camera;
    Matrix4 torusModel;
    Matrix4 cubeModel;
};

Scene SceneAt(float time)
{
    Scene scene;
    scene.lamp = {1.0f * std::cos(0.3f * time), 4.3f, -0.5f + 1.0f * std::sin(0.3f * time)};
    scene.camera = xodk::math::MakeLookAt({2.2f * std::sin(0.25f * time), 2.4f, 3.8f}, {0.0f, 1.4f, MIRROR_Z}, {0.0f, 1.0f, 0.0f});
    float torusAngle = 0.5f * time;
    scene.torusModel = xodk::math::MakeTranslation({2.0f * std::cos(torusAngle), 1.3f + 0.3f * std::sin(time), -0.5f + 2.0f * std::sin(torusAngle)})
                       * xodk::math::MakeRotation({1.0f, 0.3f, 0.0f}, 0.9f * time);
    float cubeAngle = 0.5f * time + std::numbers::pi_v<float>;
    scene.cubeModel = xodk::math::MakeTranslation({2.2f * std::cos(cubeAngle), 0.9f + 0.2f * std::sin(1.3f * time), -0.5f + 2.2f * std::sin(cubeAngle)})
                      * xodk::math::MakeRotation({0.2f, 1.0f, 0.4f}, 1.2f * time);
    return scene;
}

// The reflection about the mirror's plane (z = MIRROR_Z).
Matrix4 MirrorReflection()
{
    return xodk::math::MakeTranslation({0.0f, 0.0f, 2.0f * MIRROR_Z}) * xodk::math::MakeScaling({1.0f, 1.0f, -1.0f});
}

// What the frame draws with.
struct Resources {
    Room room;
    ShadowCaster torus;
    ShadowCaster cube;
    std::vector<Vector3> torusVolume;
    std::vector<Vector3> cubeVolume;
};

void LoadProjection()
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    double top = CAMERA_NEAR * std::tan(VERTICAL_FIELD_OF_VIEW / 2.0);
    double right = top * WIDTH / HEIGHT;
    glFrustum(-right, right, -top, top, CAMERA_NEAR, CAMERA_FAR);
    glMatrixMode(GL_MODELVIEW);
}

// The casters, under the model-view matrix of the view.
void DrawCasters(const Resources &resources, const Scene &scene)
{
    glPushMatrix();
    glMultMatrixf(scene.torusModel.Data());
    DrawCaster(resources.torus, resources.torus.color);
    glPopMatrix();
    glPushMatrix();
    glMultMatrixf(scene.cubeModel.Data());
    DrawCaster(resources.cube, resources.cube.color);
    glPopMatrix();
}

// The lamp: a small glowing cube (the box's mesh, scaled), unlit.
void DrawLamp(const Resources &resources, const Scene &scene)
{
    glDisable(GL_LIGHTING);
    glPushMatrix();
    glTranslatef(scene.lamp.x, scene.lamp.y, scene.lamp.z);
    glScalef(0.3f, 0.3f, 0.3f);
    DrawCaster(resources.cube, {255, 240, 180});
    glPopMatrix();
    glEnable(GL_LIGHTING);
}

// Everything that is lit, as one view sees it: the room seen directly has its back wall; the reflection has none.
void DrawLitGeometry(const Resources &resources, const Scene &scene, bool seenDirectly)
{
    DrawCasters(resources, scene);
    if (seenDirectly)
        DrawRoomRanges(resources.room, {resources.room.shared, resources.room.backWall});
    else
        DrawRoomRanges(resources.room, {resources.room.shared});
}

void DrawShadowVolumeTriangles(const Resources &resources, const Scene &scene)
{
    glEnableClientState(GL_VERTEX_ARRAY);
    glPushMatrix();
    glMultMatrixf(scene.torusModel.Data());
    glVertexPointer(3, GL_FLOAT, 0, resources.torusVolume.data());
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(resources.torusVolume.size()));
    glPopMatrix();
    glPushMatrix();
    glMultMatrixf(scene.cubeModel.Data());
    glVertexPointer(3, GL_FLOAT, 0, resources.cubeVolume.data());
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(resources.cubeVolume.size()));
    glPopMatrix();
    glDisableClientState(GL_VERTEX_ARRAY);
}

// --- The passes

// The part of the stencil buffer a view draws in: the room seen directly anywhere, from count 0; the reflection only
// where the mirror's bit is set, counting above it.
struct StencilRegion {
    GLenum function;
    GLint base;
    GLuint mask;
};

constexpr StencilRegion WHOLE_WINDOW = {GL_ALWAYS, 0, 0};
constexpr StencilRegion INSIDE_MIRROR = {GL_EQUAL, MIRROR_BIT, static_cast<GLuint>(MIRROR_BIT)};

// The lamp's light, or only the ambient light.
void SetLighting(bool lampOn)
{
    static const GLfloat AMBIENT[4] = {0.2f, 0.2f, 0.24f, 1.0f};
    static const GLfloat LAMP[4] = {1.0f, 0.9f, 0.75f, 1.0f};
    static const GLfloat NONE[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, lampOn ? NONE : AMBIENT);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, lampOn ? LAMP : NONE);
}

// The shadow volumes counted into the region's stencil bits, colour and depth untouched. The NV2A has one stencil
// state, so each face set is its own pass (XODK's two-sided stencil would split the draw the same way); the increments
// go first, so a count never drops below the region's base while the faces are drawn.
void CountShadowVolumes(const Resources &resources, const Scene &scene, StencilRegion region, ShadowVolumeMethod method)
{
    struct Pass {
        GLenum culledFaces;
        GLenum depthFail;
        GLenum depthPass;
    };
    // Z-fail: back faces behind the scene count up, front faces behind it count down. Z-pass: front faces in front of
    // the scene count up, back faces in front of it count down.
    static constexpr Pass Z_FAIL_PASSES[2] = {{GL_FRONT, GL_INCR, GL_KEEP}, {GL_BACK, GL_DECR, GL_KEEP}};
    static constexpr Pass Z_PASS_PASSES[2] = {{GL_BACK, GL_KEEP, GL_INCR}, {GL_FRONT, GL_KEEP, GL_DECR}};
    const Pass *passes = method == ShadowVolumeMethod::Z_FAIL ? Z_FAIL_PASSES : Z_PASS_PASSES;
    glDisable(GL_LIGHTING);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glDepthFunc(GL_LESS);
    glStencilFunc(region.function, region.base, region.mask);
    for (int index = 0; index < 2; index++) {
        glCullFace(passes[index].culledFaces);
        // The stencil-fail operation stays GL_KEEP, so the depth culling stays on.
        glStencilOp(GL_KEEP, passes[index].depthFail, passes[index].depthPass);
        DrawShadowVolumeTriangles(resources, scene);
    }
    glCullFace(GL_BACK);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_LIGHTING);
}

// One view of the room with its shadows, under the model-view matrix view: ambient light everywhere, the volumes
// counted, then the lamp's light added where the count is the region's base (outside every volume).
void DrawShadowedView(const Resources &resources, const Scene &scene, const Matrix4 &view, StencilRegion region, ShadowVolumeMethod method,
                      bool seenDirectly)
{
    glLoadMatrixf(view.Data());
    const GLfloat lampPosition[4] = {scene.lamp.x, scene.lamp.y, scene.lamp.z, 1.0f};
    glLightfv(GL_LIGHT0, GL_POSITION, lampPosition);

    glStencilFunc(region.function, region.base, region.mask);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    if (seenDirectly) {
        // The glass's depth first, so nothing behind the mirror (the pillar outside) is drawn over the reflection, and
        // the lamp's light skips the glass.
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        DrawRoomRanges(resources.room, {resources.room.mirror});
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    SetLighting(false);
    DrawLitGeometry(resources, scene, seenDirectly);
    DrawLamp(resources, scene);

    CountShadowVolumes(resources, scene, region, method);

    glStencilFunc(GL_EQUAL, region.base, ALL_BITS);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    SetLighting(true);
    DrawLitGeometry(resources, scene, seenDirectly);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
}

// Sets the mirror's stencil bit where its glass is (no colour, no depth).
void MarkMirror(const Resources &resources, const Scene &scene)
{
    glLoadMatrixf(scene.camera.Data());
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glStencilFunc(GL_ALWAYS, MIRROR_BIT, ALL_BITS);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    DrawRoomRanges(resources.room, {resources.room.mirror});
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

// Starts the reflected view: the reflection turns every triangle's winding round, and the clip plane keeps only what
// lies in front of the mirror (glClipPlane takes the plane in the coordinates of the model-view matrix loaded now: the
// room's, before the reflection).
Matrix4 BeginReflection(const Scene &scene, bool clipPlane)
{
    Matrix4 reflected = scene.camera * MirrorReflection();
    glLoadMatrixf(reflected.Data());
    static const GLdouble IN_FRONT_OF_MIRROR[4] = {0.0, 0.0, 1.0, -MIRROR_Z};
    glClipPlane(GL_CLIP_PLANE0, IN_FRONT_OF_MIRROR);
    if (clipPlane)
        glEnable(GL_CLIP_PLANE0);
    glFrontFace(GL_CW);
    return reflected;
}

void EndReflection()
{
    glFrontFace(GL_CCW);
    glDisable(GL_CLIP_PLANE0);
}

// The frame as it looks: the reflection inside the mirror, then the room.
void DrawRoomFrame(const Resources &resources, const Scene &scene, const Settings &settings)
{
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    MarkMirror(resources, scene);
    Matrix4 reflected = BeginReflection(scene, settings.clipPlane);
    DrawShadowedView(resources, scene, reflected, INSIDE_MIRROR, settings.method, false);
    EndReflection();

    // Depth and stencil cleared together, so the depth buffer is stored compressed again (sdk/PERFORMANCE.md).
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    DrawShadowedView(resources, scene, scene.camera, WHOLE_WINDOW, settings.method, true);

    // A faint tint on the glass.
    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    DrawRoomRanges(resources.room, {resources.room.mirror});
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
}

// --- The complexity view

constexpr int HEAT_LEVELS = 8;

// Everything the frame draws, counted: one stencil increment per fragment, the depth test off. The reflection counts
// inside the mirror (the count bits below the mirror's bit); the geometry is counted twice, for its ambient and lamp
// passes, and the volumes with both faces.
void CountFragments(const Resources &resources, const Scene &scene, const Settings &settings)
{
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    MarkMirror(resources, scene);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilMask(COUNT_BITS);
    glStencilOp(GL_KEEP, GL_INCR, GL_INCR);
    auto countView = [&](StencilRegion region, bool seenDirectly) {
        glStencilFunc(region.function, region.base, region.mask);
        for (int pass = 0; pass < 2; pass++)
            DrawLitGeometry(resources, scene, seenDirectly);
        DrawLamp(resources, scene);
        if (seenDirectly)
            DrawRoomRanges(resources.room, {resources.room.mirror});
        glDisable(GL_CULL_FACE);
        DrawShadowVolumeTriangles(resources, scene);
        glEnable(GL_CULL_FACE);
    };
    BeginReflection(scene, settings.clipPlane);
    countView(INSIDE_MIRROR, false);
    EndReflection();
    glLoadMatrixf(scene.camera.Data());
    countView(WHOLE_WINDOW, true);
    glStencilMask(ALL_BITS);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
}

// Colours each pixel by its count: a full-window rectangle per level, drawn where the count reaches it.
void DrawHeatMap()
{
    static const GLfloat HEAT[HEAT_LEVELS][3] = {{0.0f, 0.0f, 0.55f}, {0.0f, 0.35f, 1.0f}, {0.0f, 0.8f, 0.8f}, {0.1f, 0.8f, 0.1f},
                                                 {0.9f, 0.9f, 0.0f}, {1.0f, 0.5f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}};
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, 1.0, 0.0, 1.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    for (int level = 0; level < HEAT_LEVELS; level++) {
        // Passes where level + 1 <= the count.
        glStencilFunc(GL_LEQUAL, level + 1, COUNT_BITS);
        glColor3fv(HEAT[level]);
        glRectf(0.0f, 0.0f, 1.0f, 1.0f);
    }
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    LoadProjection();
}

// --- The text

constexpr int HUD_WIDTH = 512;
constexpr int HUD_HEIGHT = 64;

// The font, built into the XBE (Roboto, OFL-1.1, THIRD_PARTY.md).
constexpr unsigned char FONT[] = {
#embed "assets/Roboto-Regular.ttf"
};

std::vector<std::string> HudLines(const Settings &settings)
{
    std::vector<std::string> lines;
    if (settings.complexity) {
        lines.push_back("Fragments a pixel: dark blue 1 ... white 8 or more");
    } else {
        lines.push_back(std::string("Shadow volumes: ") + (settings.method == ShadowVolumeMethod::Z_FAIL ? "z-fail" : "z-pass")
                        + "    Mirror clip plane: " + (settings.clipPlane ? "on" : "off"));
    }
    lines.push_back("A: complexity   X: z-pass/z-fail   Y: clip plane   BACK: end");
    return lines;
}

// Draws the lines into a surface with SDL_ttf and uploads it into the HUD texture.
void UpdateHud(TTF_Font *font, GLuint texture, const std::vector<std::string> &lines)
{
    SDL_Surface *hud = SDL_CreateSurface(HUD_WIDTH, HUD_HEIGHT, SDL_PIXELFORMAT_RGBA32);
    if (hud == nullptr)
        return;
    SDL_FillSurfaceRect(hud, nullptr, SDL_MapSurfaceRGBA(hud, 0, 0, 0, 150));
    int y = 6;
    for (const std::string &line : lines) {
        SDL_Surface *text = TTF_RenderText_Blended(font, line.c_str(), 0, SDL_Color{255, 255, 255, 255});
        if (text != nullptr) {
            SDL_Rect where{10, y, text->w, text->h};
            SDL_BlitSurface(text, nullptr, hud, &where);
            SDL_DestroySurface(text);
        }
        y += TTF_GetFontLineSkip(font);
    }
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, HUD_WIDTH, HUD_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, hud->pixels);
    SDL_DestroySurface(hud);
}

GLuint CreateHudTexture()
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, HUD_WIDTH, HUD_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    return texture;
}

// The HUD at the window's top left, over everything.
void DrawHud(GLuint texture)
{
    constexpr float LEFT = 24.0f;
    constexpr float TOP = 20.0f;
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, WIDTH, HEIGHT, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindTexture(GL_TEXTURE_2D, texture);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(LEFT, TOP);
    glTexCoord2f(0.0f, 1.0f);
    glVertex2f(LEFT, TOP + HUD_HEIGHT);
    glTexCoord2f(1.0f, 1.0f);
    glVertex2f(LEFT + HUD_WIDTH, TOP + HUD_HEIGHT);
    glTexCoord2f(1.0f, 0.0f);
    glVertex2f(LEFT + HUD_WIDTH, TOP);
    glEnd();
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_LIGHTING);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_STENCIL_TEST);
    LoadProjection();
}

// --- The checks

// Where a point of the room lands on the window (GL window coordinates), seen by the camera.
Vector3 WindowPointOf(const Scene &scene, Vector3 point)
{
    double top = CAMERA_NEAR * std::tan(VERTICAL_FIELD_OF_VIEW / 2.0);
    double right = top * WIDTH / HEIGHT;
    Matrix4 projection = xodk::math::MakeFrustum(static_cast<float>(-right), static_cast<float>(right), static_cast<float>(-top), static_cast<float>(top),
                                                 static_cast<float>(CAMERA_NEAR), static_cast<float>(CAMERA_FAR));
    Vector4 clip = projection * (scene.camera * Vector4{point.x, point.y, point.z, 1.0f});
    return Vector3{(clip.x / clip.w * 0.5f + 0.5f) * WIDTH, (clip.y / clip.w * 0.5f + 0.5f) * HEIGHT, 0.0f};
}

// The sum of the pixel's red, green and blue (read back once, for the check only).
int BrightnessAt(Vector3 windowPoint)
{
    GLubyte pixel[4] = {0, 0, 0, 0};
    glReadPixels(static_cast<GLint>(windowPoint.x), static_cast<GLint>(windowPoint.y), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    return pixel[0] + pixel[1] + pixel[2];
}

// At the start the lamp is straight above the torus's ring nearest it, so the floor below that point is in shadow; a
// spot of the floor nearer the camera is lit. The mirror's middle reflects the lit front wall, not the empty window.
void CheckFrame(const Scene &scene)
{
    Vector3 ringPoint = xodk::math::TransformPoint(scene.torusModel, {-RING_RADIUS, 0.0f, 0.0f});
    Vector3 shadowed = scene.lamp + (scene.lamp.y / (scene.lamp.y - ringPoint.y)) * (ringPoint - scene.lamp);
    int dark = BrightnessAt(WindowPointOf(scene, shadowed));
    int bright = BrightnessAt(WindowPointOf(scene, {-1.0f, 0.0f, -1.0f}));
    std::printf("gl_stencil: %s the torus's shadow on the floor (brightness %d in shadow, %d lit)\n", dark + 60 < bright ? "PASS" : "FAIL", dark, bright);
    int mirror = BrightnessAt(WindowPointOf(scene, {0.5f * (MIRROR_LEFT + MIRROR_RIGHT), 0.5f * (MIRROR_BOTTOM + MIRROR_TOP), MIRROR_Z}));
    std::printf("gl_stencil: %s the mirror shows the room (brightness %d)\n", mirror > 120 ? "PASS" : "FAIL", mirror);
}

bool IsQuit(const SDL_Event &event)
{
    if (event.type == SDL_EVENT_QUIT)
        return true;
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK)
        return true;
    return event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE;
}

// Applies a pad button to the settings; true when they changed.
bool ApplyButton(Settings &settings, Uint8 button)
{
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:
        settings.complexity = !settings.complexity;
        return true;
    case SDL_GAMEPAD_BUTTON_WEST:
        settings.method = settings.method == ShadowVolumeMethod::Z_FAIL ? ShadowVolumeMethod::Z_PASS : ShadowVolumeMethod::Z_FAIL;
        return true;
    case SDL_GAMEPAD_BUTTON_NORTH:
        settings.clipPlane = !settings.clipPlane;
        return true;
    default:
        return false;
    }
}

void SetUpFixedState()
{
    static const GLfloat NO_SPECULAR[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    glClearColor(CLEAR_COLOR[0], CLEAR_COLOR[1], CLEAR_COLOR[2], CLEAR_COLOR[3]);
    glClearStencil(0);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glEnable(GL_STENCIL_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_NORMALIZE);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glLightfv(GL_LIGHT0, GL_SPECULAR, NO_SPECULAR);
    glLightf(GL_LIGHT0, GL_CONSTANT_ATTENUATION, 1.0f);
    glLightf(GL_LIGHT0, GL_LINEAR_ATTENUATION, 0.05f);
    glLightf(GL_LIGHT0, GL_QUADRATIC_ATTENUATION, 0.02f);
    LoadProjection();
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD) || !TTF_Init()) {
        std::printf("gl_stencil: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    // Any stencil gives Z24S8; 24-bit depth keeps the NV2A's depth culling (16-bit depth turns it off).
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Stencil", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    TTF_Font *font = TTF_OpenFontIO(SDL_IOFromConstMem(FONT, sizeof(FONT)), true, 18.0f);
    if (context == nullptr || font == nullptr) {
        std::printf("gl_stencil: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    GLint stencilBits = 0;
    glGetIntegerv(GL_STENCIL_BITS, &stencilBits);
    std::printf("gl_stencil: %s the window has %d stencil bits\n", stencilBits == 8 ? "PASS" : "FAIL", stencilBits);

    Resources resources;
    resources.room = BuildRoom();
    resources.torus = BuildTorus();
    resources.cube = BuildCube();
    if (!FindEdges(resources.torus) || !FindEdges(resources.cube))
        std::printf("gl_stencil: FAIL a shadow caster is not closed\n");
    SetUpFixedState();
    Settings settings;
    GLuint hudTexture = CreateHudTexture();
    UpdateHud(font, hudTexture, HudLines(settings));

    bool running = true;
    Uint64 start = SDL_GetTicks();
    Uint64 secondStart = start;
    int framesThisSecond = 0;
    int frame = 0;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
            else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && ApplyButton(settings, event.gbutton.button))
                UpdateHud(font, hudTexture, HudLines(settings));
        }
        // The first frames hold everything still for the checks.
        float time = frame < 3 ? 0.0f : static_cast<float>(SDL_GetTicks() - start) / 1000.0f;
        Scene scene = SceneAt(time);
        Matrix4 lampInTorus = xodk::math::Invert(scene.torusModel);
        Matrix4 lampInCube = xodk::math::Invert(scene.cubeModel);
        BuildShadowVolume(resources.torus, xodk::math::TransformPoint(lampInTorus, scene.lamp), settings.method, resources.torusVolume);
        BuildShadowVolume(resources.cube, xodk::math::TransformPoint(lampInCube, scene.lamp), settings.method, resources.cubeVolume);
        if (settings.complexity) {
            CountFragments(resources, scene, settings);
            DrawHeatMap();
        } else {
            DrawRoomFrame(resources, scene, settings);
        }
        if (frame == 2)
            CheckFrame(scene);
        DrawHud(hudTexture);
        SDL_GL_SwapWindow(window);
        frame++;

        framesThisSecond++;
        Uint64 now = SDL_GetTicks();
        if (now - secondStart >= 1000) {
            std::printf("gl_stencil: %d frames a second, GL error 0x%04X\n", framesThisSecond, glGetError());
            secondStart = now;
            framesThisSecond = 0;
        }
    }
    glDeleteTextures(1, &hudTexture);
    GLuint buffers[5] = {resources.room.buffer, resources.torus.vertexBuffer, resources.torus.indexBuffer, resources.cube.vertexBuffer,
                         resources.cube.indexBuffer};
    glDeleteBuffers(5, buffers);
    TTF_CloseFont(font);
    TTF_Quit();
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
