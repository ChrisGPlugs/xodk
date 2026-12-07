// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Occlusion Queries: ARB_occlusion_query used two ways, its answers always read a frame or more late, so the CPU
// never waits for the GPU (GL_QUERY_RESULT_AVAILABLE first, GL_QUERY_RESULT only once it says yes).
//
// - Glare: a low sun sets behind a stone wall while pillars circle the wall. Each frame two queries count the sun
//   disc's pixels: once with the depth test passing everything (its pixels on screen) and once against the scene (its
//   pixels visible). Their ratio sets the brightness of the glow, streak, ghosts and veil drawn over the scene, so the
//   glare fades as the wall or a pillar covers the sun and flares as it comes out.
// - Occlusion culling: a field of 48 spinning rings stands behind the wall. After the wall, the ground and the pillars
//   are drawn, each ring's bounding box is drawn with colour and depth writes off inside a query; a ring whose last
//   answer counted no pixels is not drawn. The boxes are cheap (12 triangles, all in one buffer object); the rings are
//   not (1296 lit triangles each). Every two seconds a pair of frames waits for the GPU on purpose (glFinish) to time
//   the box queries with the rings they let through, then all 48 rings, to show the time culling saves.
//
// A query whose answer has not come keeps its ring's last answer and is not started again until it comes, so a ring
// coming out from behind the wall can appear a frame or two late. The camera swings so the sun and the rings go in and
// out of cover. A toggles the culling, Y the boxes' outlines (green drawn, red culled, seen through the wall), BACK (or
// Escape) ends the title.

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
#include <numbers>
#include <string>
#include <vector>
#include <xodk.hpp>

namespace {

namespace math = xodk::math;
using math::Matrix4;
using math::Vector3;
using math::Vector4;

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr float FULL_TURN = 2.0f * std::numbers::pi_v<float>;
// The frustum's half height at distance 1, and the far plane (the ground reaches out to it).
constexpr float FRUSTUM_HALF_HEIGHT = 0.4f;
constexpr float FAR_DISTANCE = 300.0f;

// Where the sun is: low in the sky beyond the wall, at 5 degrees, just under the wall's top seen from the camera.
const Vector3 SUN_DIRECTION = math::Normalize(Vector3{0.0f, std::tan(5.0f * std::numbers::pi_v<float> / 180.0f), -1.0f});
// The sky's colour at the horizon, which the fog fades the ground into.
constexpr GLfloat HORIZON[4] = {0.93f, 0.52f, 0.30f, 1.0f};

// The font, built into the XBE (Roboto, OFL-1.1, THIRD_PARTY.md).
constexpr unsigned char FONT[] = {
#embed "assets/Roboto-Regular.ttf"
};

// --- Meshes

// A lit vertex, as the buffer objects hold it: its colour in 4 bytes, which the NV2A reads in place.
struct Vertex {
    Vector3 position;
    Vector3 normal;
    GLubyte colour[4];
};

static_assert(sizeof(Vertex) == 28);

// A mesh in two buffer objects, drawn as indexed triangles; one without colours of its own takes glColor's.
struct Mesh {
    GLuint vertexBuffer = 0;
    GLuint indexBuffer = 0;
    GLsizei indexCount = 0;
    bool coloured = true;
};

// A vertex of colour red, green, blue (0 to 1).
Vertex MakeVertex(Vector3 position, Vector3 normal, float red, float green, float blue)
{
    auto toByte = [](float value) {
        return static_cast<GLubyte>(std::lround(255.0f * std::clamp(value, 0.0f, 1.0f)));
    };
    return Vertex{position, normal, {toByte(red), toByte(green), toByte(blue), 255}};
}

Mesh Upload(const std::vector<Vertex> &vertices, const std::vector<GLushort> &indices)
{
    Mesh mesh;
    glGenBuffers(1, &mesh.vertexBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)), vertices.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &mesh.indexBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(GLushort)), indices.data(), GL_STATIC_DRAW);
    mesh.indexCount = static_cast<GLsizei>(indices.size());
    return mesh;
}

// Two triangles over the vertices first, first + 1, first + 2 and first + 3, in order around a quad.
void AddQuad(std::vector<GLushort> &indices, size_t first)
{
    const size_t corners[6] = {0, 1, 2, 0, 2, 3};
    for (size_t corner : corners)
        indices.push_back(static_cast<GLushort>(first + corner));
}

// Adds a box from low to high in one colour, each face with its own four vertices so its normal is flat.
void AddBox(std::vector<Vertex> &vertices, std::vector<GLushort> &indices, Vector3 low, Vector3 high, Vector3 colour)
{
    // Each face: its normal, then its corners as choices of low (0) or high (1) in x, y and z.
    struct Face {
        Vector3 normal;
        int corners[4][3];
    };
    static const Face FACES[6] = {
        {{-1.0f, 0.0f, 0.0f}, {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}}}, {{1.0f, 0.0f, 0.0f}, {{1, 0, 0}, {1, 1, 0}, {1, 1, 1}, {1, 0, 1}}},
        {{0.0f, -1.0f, 0.0f}, {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}}, {{0.0f, 1.0f, 0.0f}, {{0, 1, 0}, {0, 1, 1}, {1, 1, 1}, {1, 1, 0}}},
        {{0.0f, 0.0f, -1.0f}, {{0, 0, 0}, {0, 1, 0}, {1, 1, 0}, {1, 0, 0}}}, {{0.0f, 0.0f, 1.0f}, {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}},
    };
    for (const Face &face : FACES) {
        AddQuad(indices, vertices.size());
        for (const int *corner : {face.corners[0], face.corners[1], face.corners[2], face.corners[3]}) {
            Vector3 position{corner[0] != 0 ? high.x : low.x, corner[1] != 0 ? high.y : low.y, corner[2] != 0 ? high.z : low.z};
            vertices.push_back(MakeVertex(position, face.normal, colour.x, colour.y, colour.z));
        }
    }
}

// A number from 0 to 1 that looks random, the same for the same two whole numbers.
float Scatter(int a, int b)
{
    auto bits = static_cast<uint32_t>(a * 73856093) ^ static_cast<uint32_t>(b * 19349663);
    bits = (bits ^ (bits >> 13)) * 0x5BD1E995u;
    return static_cast<float>((bits ^ (bits >> 15)) & 0xFFFFu) / 65535.0f;
}

constexpr float WALL_HALF_WIDTH = 5.0f;
constexpr float WALL_HEIGHT = 5.5f;
constexpr float WALL_HALF_DEPTH = 0.6f;
constexpr int WALL_COURSES = 5;

// The wall the rings hide behind: courses of stone blocks, every other course shifted by half a block, each block a
// little different in colour and in how far its face stands out. The blocks meet with no gaps, so nothing shows
// through.
Mesh MakeWall()
{
    constexpr float BLOCK_WIDTH = 2.0f;
    constexpr float COURSE_HEIGHT = WALL_HEIGHT / WALL_COURSES;
    std::vector<Vertex> vertices;
    std::vector<GLushort> indices;
    for (int course = 0; course < WALL_COURSES; course++) {
        float left = -WALL_HALF_WIDTH;
        float next = -WALL_HALF_WIDTH + ((course % 2) != 0 ? BLOCK_WIDTH / 2 : BLOCK_WIDTH);
        for (int block = 0; left < WALL_HALF_WIDTH; block++) {
            float right = std::min(next, WALL_HALF_WIDTH);
            float shade = 0.36f + 0.14f * Scatter(course, block);
            float front = WALL_HALF_DEPTH + 0.08f * Scatter(block, course + 7);
            Vector3 low{left, COURSE_HEIGHT * static_cast<float>(course), -WALL_HALF_DEPTH};
            Vector3 high{right, COURSE_HEIGHT * static_cast<float>(course + 1), front};
            AddBox(vertices, indices, low, high, Vector3{shade * 1.08f, shade, shade * 0.95f});
            left = right;
            next = right + BLOCK_WIDTH;
        }
    }
    return Upload(vertices, indices);
}

constexpr float PILLAR_HEIGHT = 6.5f;

// A pillar: a square shaft on a base, under a wider cap.
Mesh MakePillar()
{
    const Vector3 stone{0.66f, 0.54f, 0.44f};
    const Vector3 trim{0.52f, 0.42f, 0.36f};
    std::vector<Vertex> vertices;
    std::vector<GLushort> indices;
    AddBox(vertices, indices, Vector3{-0.55f, 0.0f, -0.55f}, Vector3{0.55f, 0.35f, 0.55f}, trim);
    AddBox(vertices, indices, Vector3{-0.4f, 0.35f, -0.4f}, Vector3{0.4f, PILLAR_HEIGHT - 0.35f, 0.4f}, stone);
    AddBox(vertices, indices, Vector3{-0.6f, PILLAR_HEIGHT - 0.35f, -0.6f}, Vector3{0.6f, PILLAR_HEIGHT, 0.6f}, trim);
    return Upload(vertices, indices);
}

// The ground: a flat grid of size x size units at height 0, in cells small enough for the per-vertex fog to fade it,
// its earth a little lighter or darker at each corner.
Mesh MakeGround(float size, int cells)
{
    std::vector<Vertex> vertices;
    std::vector<GLushort> indices;
    for (int row = 0; row <= cells; row++) {
        for (int column = 0; column <= cells; column++) {
            float x = size * (static_cast<float>(column) / static_cast<float>(cells) - 0.5f);
            float z = size * (static_cast<float>(row) / static_cast<float>(cells) - 0.5f);
            float shade = 0.75f + 0.5f * Scatter(row, column);
            vertices.push_back(MakeVertex(Vector3{x, 0.0f, z}, Vector3{0.0f, 1.0f, 0.0f}, 0.34f * shade, 0.27f * shade, 0.22f * shade));
        }
    }
    for (int row = 0; row < cells; row++) {
        for (int column = 0; column < cells; column++) {
            auto corner = static_cast<GLushort>(row * (cells + 1) + column);
            auto below = static_cast<GLushort>(corner + cells + 1);
            const GLushort quad[6] = {corner, below, static_cast<GLushort>(below + 1), corner, static_cast<GLushort>(below + 1),
                                      static_cast<GLushort>(corner + 1)};
            indices.insert(indices.end(), quad, quad + 6);
        }
    }
    return Upload(vertices, indices);
}

constexpr float RING_RADIUS = 0.9f;
constexpr float TUBE_RADIUS = 0.32f;
constexpr int RING_SEGMENTS = 36;
constexpr int TUBE_SEGMENTS = 18;

// A ring standing up in the x-y plane around the origin: RING_SEGMENTS x TUBE_SEGMENTS x 2 triangles, with no colours
// of its own (each ring is drawn in its own).
Mesh MakeRing()
{
    std::vector<Vertex> vertices;
    std::vector<GLushort> indices;
    for (int around = 0; around <= RING_SEGMENTS; around++) {
        float u = FULL_TURN * static_cast<float>(around) / RING_SEGMENTS;
        for (int tube = 0; tube <= TUBE_SEGMENTS; tube++) {
            float v = FULL_TURN * static_cast<float>(tube) / TUBE_SEGMENTS;
            Vector3 normal{std::cos(v) * std::cos(u), std::cos(v) * std::sin(u), std::sin(v)};
            Vector3 centre{RING_RADIUS * std::cos(u), RING_RADIUS * std::sin(u), 0.0f};
            vertices.push_back(MakeVertex(centre + TUBE_RADIUS * normal, normal, 1.0f, 1.0f, 1.0f));
        }
    }
    for (int around = 0; around < RING_SEGMENTS; around++) {
        for (int tube = 0; tube < TUBE_SEGMENTS; tube++) {
            auto corner = static_cast<GLushort>(around * (TUBE_SEGMENTS + 1) + tube);
            auto next = static_cast<GLushort>(corner + TUBE_SEGMENTS + 1);
            const GLushort quad[6] = {corner, next, static_cast<GLushort>(next + 1), corner, static_cast<GLushort>(next + 1),
                                      static_cast<GLushort>(corner + 1)};
            indices.insert(indices.end(), quad, quad + 6);
        }
    }
    Mesh mesh = Upload(vertices, indices);
    mesh.coloured = false;
    return mesh;
}

// Draws a mesh lit, through the model-view matrix of the moment: in its own colours, or in colour if it has none.
void DrawMesh(const Mesh &mesh, const GLfloat *colour = nullptr)
{
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vertexBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.indexBuffer);
    glVertexPointer(3, GL_FLOAT, sizeof(Vertex), nullptr);
    glNormalPointer(GL_FLOAT, sizeof(Vertex), reinterpret_cast<const void *>(offsetof(Vertex, normal)));
    if (mesh.coloured) {
        glEnableClientState(GL_COLOR_ARRAY);
        glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vertex), reinterpret_cast<const void *>(offsetof(Vertex, colour)));
    } else {
        glDisableClientState(GL_COLOR_ARRAY);
        glColor3fv(colour);
    }
    glDrawElements(GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_SHORT, nullptr);
    glDisableClientState(GL_COLOR_ARRAY);
}

// --- Queries read late

// An occlusion query whose answer is collected only once the GPU has given it. While an answer is outstanding, the
// query is not started again and its last answer stands.
struct LateQuery {
    GLuint name = 0;
    bool outstanding = false;  // started, its answer not collected yet
    bool answered = false;     // at least one answer collected
    GLuint pixels = 0;         // the last answer: the pixels that passed the depth test
};

// Collects the query's answer if the GPU has given it, never waiting; false while it is still outstanding.
bool Collect(LateQuery &query)
{
    if (!query.outstanding)
        return true;
    GLuint available = GL_FALSE;
    glGetQueryObjectuiv(query.name, GL_QUERY_RESULT_AVAILABLE, &available);
    if (available == GL_FALSE)
        return false;
    glGetQueryObjectuiv(query.name, GL_QUERY_RESULT, &query.pixels);
    query.outstanding = false;
    query.answered = true;
    return true;
}

// --- The field of rings

constexpr int FIELD_COLUMNS = 8;
constexpr int FIELD_ROWS = 6;
constexpr int FIELD_SIZE = FIELD_COLUMNS * FIELD_ROWS;
// The rings stand on the ground; the box around one holds it however it spins about its upright axis.
constexpr float RING_HEIGHT = RING_RADIUS + TUBE_RADIUS + 0.05f;
constexpr float BOX_HALF_WIDTH = RING_RADIUS + TUBE_RADIUS + 0.03f;
constexpr float BOX_HEIGHT = 2.0f * RING_HEIGHT;
// The indices of a box's 12 triangles, and of its 12 edges.
constexpr int BOX_TRIANGLE_INDICES = 36;
constexpr int BOX_EDGE_INDICES = 24;

// A ring of the field: where it stands, its colour and spin, its query, and whether this frame draws it.
struct FieldRing {
    Vector3 position;
    GLfloat colour[3];
    float phase;
    LateQuery query;
    bool drawn;
};

// The field's bounding boxes in one buffer object (eight corners each), their triangles in another, and their edges
// for the outlines.
struct FieldBoxes {
    GLuint cornerBuffer = 0;
    GLuint triangleBuffer = 0;
    std::vector<GLushort> edges;
};

// The rings in rows behind the wall, a little out of line, in colours around the colour wheel.
std::vector<FieldRing> MakeField()
{
    std::vector<FieldRing> field;
    for (int row = 0; row < FIELD_ROWS; row++) {
        for (int column = 0; column < FIELD_COLUMNS; column++) {
            float x = -10.5f + 3.0f * static_cast<float>(column) + 0.7f * std::sin(1.7f * static_cast<float>(row) + static_cast<float>(column));
            float z = -10.0f - 3.2f * static_cast<float>(row);
            float hue = FULL_TURN * static_cast<float>(row * FIELD_COLUMNS + column) / FIELD_SIZE;
            FieldRing ring{};
            ring.position = Vector3{x, RING_HEIGHT, z};
            ring.colour[0] = 0.55f + 0.45f * std::cos(hue);
            ring.colour[1] = 0.55f + 0.45f * std::cos(hue - FULL_TURN / 3.0f);
            ring.colour[2] = 0.55f + 0.45f * std::cos(hue + FULL_TURN / 3.0f);
            ring.phase = 0.9f * static_cast<float>(column + 3 * row);
            ring.drawn = true;
            glGenQueries(1, &ring.query.name);
            field.push_back(ring);
        }
    }
    return field;
}

// The boxes around the field's rings; they stay where the rings stand.
FieldBoxes MakeFieldBoxes(const std::vector<FieldRing> &field)
{
    // The corners of a box are numbered by bits: 1 high x, 2 high y, 4 high z.
    static const GLushort FACES[BOX_TRIANGLE_INDICES] = {0, 2, 6, 0, 6, 4, 1, 3, 7, 1, 7, 5, 0, 1, 5, 0, 5, 4,
                                                         2, 3, 7, 2, 7, 6, 0, 1, 3, 0, 3, 2, 4, 5, 7, 4, 7, 6};
    static const GLushort EDGES[BOX_EDGE_INDICES] = {0, 1, 2, 3, 4, 5, 6, 7, 0, 2, 1, 3, 4, 6, 5, 7, 0, 4, 1, 5, 2, 6, 3, 7};
    std::vector<Vector3> corners;
    std::vector<GLushort> triangles;
    FieldBoxes boxes;
    for (const FieldRing &ring : field) {
        auto first = static_cast<GLushort>(corners.size());
        for (int corner = 0; corner < 8; corner++) {
            float x = (corner & 1) != 0 ? BOX_HALF_WIDTH : -BOX_HALF_WIDTH;
            float y = (corner & 2) != 0 ? BOX_HEIGHT : 0.0f;
            float z = (corner & 4) != 0 ? BOX_HALF_WIDTH : -BOX_HALF_WIDTH;
            corners.push_back(Vector3{ring.position.x + x, y, ring.position.z + z});
        }
        for (GLushort index : FACES)
            triangles.push_back(static_cast<GLushort>(first + index));
        for (GLushort index : EDGES)
            boxes.edges.push_back(static_cast<GLushort>(first + index));
    }
    glGenBuffers(1, &boxes.cornerBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, boxes.cornerBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(corners.size() * sizeof(Vector3)), corners.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &boxes.triangleBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, boxes.triangleBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(triangles.size() * sizeof(GLushort)), triangles.data(), GL_STATIC_DRAW);
    return boxes;
}

// Starts a query on each ring's box whose last answer has come, against the depth of what is drawn so far. The boxes
// write nothing: colour and depth writes are off, so they neither show nor hide each other.
void QueryBoxes(std::vector<FieldRing> &field, const FieldBoxes &boxes)
{
    glDisable(GL_LIGHTING);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glBindBuffer(GL_ARRAY_BUFFER, boxes.cornerBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, boxes.triangleBuffer);
    glVertexPointer(3, GL_FLOAT, sizeof(Vector3), nullptr);
    glDisableClientState(GL_NORMAL_ARRAY);
    for (size_t index = 0; index < field.size(); index++) {
        LateQuery &query = field[index].query;
        if (query.outstanding)
            continue;
        glBeginQuery(GL_SAMPLES_PASSED, query.name);
        glDrawElements(GL_TRIANGLES, BOX_TRIANGLE_INDICES, GL_UNSIGNED_SHORT, reinterpret_cast<const void *>(index * BOX_TRIANGLE_INDICES * sizeof(GLushort)));
        glEndQuery(GL_SAMPLES_PASSED);
        query.outstanding = true;
    }
    glEnableClientState(GL_NORMAL_ARRAY);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glEnable(GL_LIGHTING);
}

// Draws the rings marked drawn, each spinning about its upright axis.
void DrawRings(const std::vector<FieldRing> &field, const Mesh &ringMesh, float time)
{
    for (const FieldRing &ring : field) {
        if (!ring.drawn)
            continue;
        glPushMatrix();
        glTranslatef(ring.position.x, ring.position.y, ring.position.z);
        glRotatef((0.8f * time + ring.phase) * 360.0f / FULL_TURN, 0.0f, 1.0f, 0.0f);
        DrawMesh(ringMesh, ring.colour);
        glPopMatrix();
    }
}

// The boxes' outlines over everything, the depth test off: green for drawn rings, red for culled ones.
void DrawBoxOutlines(const std::vector<FieldRing> &field, const FieldBoxes &boxes)
{
    std::vector<GLushort> drawnEdges;
    std::vector<GLushort> culledEdges;
    for (size_t index = 0; index < field.size(); index++) {
        std::vector<GLushort> &edges = field[index].drawn ? drawnEdges : culledEdges;
        auto first = boxes.edges.begin() + static_cast<std::ptrdiff_t>(index * BOX_EDGE_INDICES);
        edges.insert(edges.end(), first, first + BOX_EDGE_INDICES);
    }
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindBuffer(GL_ARRAY_BUFFER, boxes.cornerBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glVertexPointer(3, GL_FLOAT, sizeof(Vector3), nullptr);
    glDisableClientState(GL_NORMAL_ARRAY);
    if (!culledEdges.empty()) {
        glColor4f(1.0f, 0.25f, 0.2f, 0.6f);
        glDrawElements(GL_LINES, static_cast<GLsizei>(culledEdges.size()), GL_UNSIGNED_SHORT, culledEdges.data());
    }
    if (!drawnEdges.empty()) {
        glColor4f(0.35f, 1.0f, 0.45f, 0.6f);
        glDrawElements(GL_LINES, static_cast<GLsizei>(drawnEdges.size()), GL_UNSIGNED_SHORT, drawnEdges.data());
    }
    glEnableClientState(GL_NORMAL_ARRAY);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

// --- The sun and its glare

constexpr float SUN_DISTANCE = 250.0f;
constexpr float SUN_RADIUS = 7.0f;
constexpr int SUN_SEGMENTS = 32;
constexpr int GLARE_TEXTURE_SIZE = 64;

// The sun's two queries (its pixels on screen, its pixels visible), the glare's textures, and how bright the glare is.
struct Sun {
    LateQuery onScreen;
    LateQuery visible;
    GLuint glowTexture = 0;
    GLuint ringTexture = 0;
    float brightness = 0.0f;
};

// A grey texture whose value at each distance from its centre (0 at the centre, 1 at its edge) shape gives.
GLuint MakeGlareTexture(float (*shape)(float distance))
{
    std::vector<GLubyte> texels(GLARE_TEXTURE_SIZE * GLARE_TEXTURE_SIZE);
    for (int y = 0; y < GLARE_TEXTURE_SIZE; y++) {
        for (int x = 0; x < GLARE_TEXTURE_SIZE; x++) {
            float dx = (static_cast<float>(x) + 0.5f) / (GLARE_TEXTURE_SIZE / 2) - 1.0f;
            float dy = (static_cast<float>(y) + 0.5f) / (GLARE_TEXTURE_SIZE / 2) - 1.0f;
            float value = std::clamp(shape(std::sqrt(dx * dx + dy * dy)), 0.0f, 1.0f);
            texels[static_cast<size_t>(y * GLARE_TEXTURE_SIZE + x)] = static_cast<GLubyte>(255.0f * value);
        }
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, GLARE_TEXTURE_SIZE, GLARE_TEXTURE_SIZE, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, texels.data());
    return texture;
}

// A soft glow, brightest at the centre.
float GlowShape(float distance)
{
    float fade = 1.0f - distance;
    return fade * fade * fade;
}

// A thin bright ring, as lens ghosts look.
float RingShape(float distance)
{
    float offset = (distance - 0.8f) / 0.1f;
    return 0.6f * std::exp(-offset * offset) + 0.12f * std::max(0.0f, 1.0f - distance);
}

Sun MakeSun()
{
    Sun sun;
    glGenQueries(1, &sun.onScreen.name);
    glGenQueries(1, &sun.visible.name);
    sun.glowTexture = MakeGlareTexture(GlowShape);
    sun.ringTexture = MakeGlareTexture(RingShape);
    return sun;
}

// Collects the sun's answers when both have come and sets the glare's brightness from them; false while they are
// outstanding.
bool CollectSun(Sun &sun)
{
    if (!Collect(sun.onScreen) || !Collect(sun.visible))
        return false;
    if (sun.onScreen.answered && sun.onScreen.pixels > 0)
        sun.brightness = static_cast<float>(sun.visible.pixels) / static_cast<float>(sun.onScreen.pixels);
    else
        sun.brightness = 0.0f;
    return true;
}

// The sun's disc far along its direction from the eye (so it keeps its place in the sky as the camera moves), facing the
// eye, as a triangle fan.
std::array<Vector3, SUN_SEGMENTS + 2> MakeSunDisc(Vector3 eye)
{
    Vector3 right = math::Normalize(math::Cross(SUN_DIRECTION, Vector3{0.0f, 1.0f, 0.0f}));
    Vector3 up = math::Cross(right, SUN_DIRECTION);
    Vector3 centre = eye + SUN_DIRECTION * SUN_DISTANCE;
    std::array<Vector3, SUN_SEGMENTS + 2> disc{};
    disc[0] = centre;
    for (int segment = 0; segment <= SUN_SEGMENTS; segment++) {
        float angle = FULL_TURN * static_cast<float>(segment) / SUN_SEGMENTS;
        disc[static_cast<size_t>(segment + 1)] = centre + right * (SUN_RADIUS * std::cos(angle)) + up * (SUN_RADIUS * std::sin(angle));
    }
    return disc;
}

// Draws the sun after the scene, counting its pixels twice: on screen (the depth test passing all, nothing written),
// then visible (against the scene's depth, drawn). A new pair starts only once the last pair's answers are in.
void DrawSun(Sun &sun, Vector3 eye)
{
    std::array<Vector3, SUN_SEGMENTS + 2> disc = MakeSunDisc(eye);
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glDepthMask(GL_FALSE);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisableClientState(GL_NORMAL_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(Vector3), disc.data());
    glColor3f(1.0f, 0.93f, 0.75f);
    bool start = !sun.onScreen.outstanding && !sun.visible.outstanding;
    if (start) {
        glDepthFunc(GL_ALWAYS);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glBeginQuery(GL_SAMPLES_PASSED, sun.onScreen.name);
        glDrawArrays(GL_TRIANGLE_FAN, 0, static_cast<GLsizei>(disc.size()));
        glEndQuery(GL_SAMPLES_PASSED);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthFunc(GL_LEQUAL);
        glBeginQuery(GL_SAMPLES_PASSED, sun.visible.name);
    }
    glDrawArrays(GL_TRIANGLE_FAN, 0, static_cast<GLsizei>(disc.size()));
    if (start) {
        glEndQuery(GL_SAMPLES_PASSED);
        sun.onScreen.outstanding = true;
        sun.visible.outstanding = true;
    }
    glEnableClientState(GL_NORMAL_ARRAY);
    glDepthMask(GL_TRUE);
}

// The whole texture on a rectangle centred at (x, y) in pixels, width wide and height high.
void DrawSprite(float x, float y, float width, float height)
{
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(x - width / 2, y - height / 2);
    glTexCoord2f(1.0f, 0.0f);
    glVertex2f(x + width / 2, y - height / 2);
    glTexCoord2f(1.0f, 1.0f);
    glVertex2f(x + width / 2, y + height / 2);
    glTexCoord2f(0.0f, 1.0f);
    glVertex2f(x - width / 2, y + height / 2);
    glEnd();
}

// The glare in window pixels (y up), added to the scene: a veil over the whole picture, a glow and a streak on the
// sun, and ghosts on the line from the sun through the picture's centre, all as bright as the sun is visible.
void DrawGlare(const Sun &sun, Vector3 sunOnScreen)
{
    if (sun.brightness <= 0.0f)
        return;
    float strength = sun.brightness;
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glColor3f(0.22f * strength, 0.12f * strength, 0.06f * strength);
    glRectf(0.0f, 0.0f, WIDTH, HEIGHT);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, sun.glowTexture);
    glColor3f(1.0f * strength, 0.75f * strength, 0.45f * strength);
    DrawSprite(sunOnScreen.x, sunOnScreen.y, 380.0f, 380.0f);
    glColor3f(0.9f * strength, 0.6f * strength, 0.4f * strength);
    DrawSprite(sunOnScreen.x, sunOnScreen.y, 900.0f, 26.0f);
    // Each ghost: how far along the line it sits (0 the sun, 1 the centre), its size, and its tint.
    struct Ghost {
        float along;
        float size;
        GLfloat tint[3];
    };
    static const Ghost GHOSTS[] = {
        {0.55f, 46.0f, {0.35f, 0.25f, 0.10f}}, {0.95f, 22.0f, {0.20f, 0.30f, 0.20f}}, {1.35f, 70.0f, {0.10f, 0.18f, 0.35f}},
        {1.70f, 34.0f, {0.30f, 0.15f, 0.30f}}, {2.10f, 110.0f, {0.12f, 0.20f, 0.28f}},
    };
    glBindTexture(GL_TEXTURE_2D, sun.ringTexture);
    for (const Ghost &ghost : GHOSTS) {
        float x = sunOnScreen.x + (WIDTH / 2.0f - sunOnScreen.x) * ghost.along;
        float y = sunOnScreen.y + (HEIGHT / 2.0f - sunOnScreen.y) * ghost.along;
        glColor3f(ghost.tint[0] * strength, ghost.tint[1] * strength, ghost.tint[2] * strength);
        DrawSprite(x, y, ghost.size, ghost.size);
    }
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
}

// --- The text

constexpr int HUD_WIDTH = 1024;
constexpr int HUD_HEIGHT = 256;
constexpr float HUD_SCALE = 0.625f;  // HUD texels to window pixels

GLuint MakeHudTexture()
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, HUD_WIDTH, HUD_HEIGHT, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    return texture;
}

// Draws the lines into a surface with SDL_ttf, on a dark band as tall as they are, and uploads it into the HUD texture.
void UpdateHud(TTF_Font *font, GLuint hudTexture, const std::vector<std::string> &lines)
{
    SDL_Surface *hud = SDL_CreateSurface(HUD_WIDTH, HUD_HEIGHT, SDL_PIXELFORMAT_ARGB8888);
    if (hud == nullptr)
        return;
    SDL_FillSurfaceRect(hud, nullptr, SDL_MapSurfaceRGBA(hud, 0, 0, 0, 0));
    int lineHeight = TTF_GetFontLineSkip(font);
    SDL_Rect band{0, 0, HUD_WIDTH, 16 + lineHeight * static_cast<int>(lines.size())};
    SDL_FillSurfaceRect(hud, &band, SDL_MapSurfaceRGBA(hud, 0, 0, 0, 140));
    int y = 8;
    for (const std::string &line : lines) {
        SDL_Surface *text = line.empty() ? nullptr : TTF_RenderText_Blended(font, line.c_str(), 0, SDL_Color{255, 255, 255, 255});
        if (text != nullptr) {
            SDL_Rect where{16, y, text->w, text->h};
            SDL_BlitSurface(text, nullptr, hud, &where);
            SDL_DestroySurface(text);
        }
        y += lineHeight;
    }
    // ARGB8888 is B, G, R, A in memory: GL_BGRA, the GPU's own order.
    glBindTexture(GL_TEXTURE_2D, hudTexture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, HUD_WIDTH, HUD_HEIGHT, GL_BGRA, GL_UNSIGNED_BYTE, hud->pixels);
    SDL_DestroySurface(hud);
}

// The HUD texture at the top left of the window (window pixels, y up).
void DrawHud(GLuint hudTexture)
{
    constexpr float RIGHT = HUD_WIDTH * HUD_SCALE;
    constexpr float BOTTOM = HEIGHT - HUD_HEIGHT * HUD_SCALE;
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindTexture(GL_TEXTURE_2D, hudTexture);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(0.0f, HEIGHT);
    glTexCoord2f(0.0f, 1.0f);
    glVertex2f(0.0f, BOTTOM);
    glTexCoord2f(1.0f, 1.0f);
    glVertex2f(RIGHT, BOTTOM);
    glTexCoord2f(1.0f, 0.0f);
    glVertex2f(RIGHT, HEIGHT);
    glEnd();
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
}

// --- The scene

constexpr int PILLAR_COUNT = 4;
constexpr float PILLAR_ORBIT = 7.5f;
constexpr float CAMERA_DISTANCE = 14.0f;
constexpr float EYE_HEIGHT = 4.0f;

// The meshes that are always drawn: the ground, the wall the rings hide behind, the pillars circling it.
struct Scenery {
    Mesh ground;
    Mesh wall;
    Mesh pillar;
};

// The camera swings from side to side in front of the wall, looking past it towards the sun: at the middle of the swing
// the wall hides the sun and most of the rings, at the ends the sun and the rings at that side come out.
Vector3 EyeAt(float time)
{
    float swing = 0.7f * std::sin(0.22f * time);
    return Vector3{CAMERA_DISTANCE * std::sin(swing), EYE_HEIGHT, CAMERA_DISTANCE * std::cos(swing)};
}

// Window pixels, y up, for 2D drawing.
void SetUpWindowProjection()
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, WIDTH, 0.0, HEIGHT, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

// The sky behind everything: deep blue at the top to the horizon's orange at the middle of the window (the camera looks
// level), orange below it where the fogged ground fades out.
void DrawSky()
{
    SetUpWindowProjection();
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glBegin(GL_QUADS);
    glColor3f(0.07f, 0.09f, 0.24f);
    glVertex2f(0.0f, HEIGHT);
    glColor3fv(HORIZON);
    glVertex2f(0.0f, HEIGHT / 2.0f);
    glVertex2f(WIDTH, HEIGHT / 2.0f);
    glColor3f(0.07f, 0.09f, 0.24f);
    glVertex2f(WIDTH, HEIGHT);
    glColor3fv(HORIZON);
    glVertex2f(0.0f, HEIGHT / 2.0f);
    glVertex2f(0.0f, 0.0f);
    glVertex2f(WIDTH, 0.0f);
    glVertex2f(WIDTH, HEIGHT / 2.0f);
    glEnd();
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

// The perspective and the camera's view; returns projection * view, to find the sun on screen.
Matrix4 SetUpCamera(Vector3 eye)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    constexpr double ASPECT = static_cast<double>(WIDTH) / HEIGHT;
    glFrustum(-FRUSTUM_HALF_HEIGHT * ASPECT, FRUSTUM_HALF_HEIGHT * ASPECT, -FRUSTUM_HALF_HEIGHT, FRUSTUM_HALF_HEIGHT, 1.0, FAR_DISTANCE);
    Matrix4 projection{};
    glGetFloatv(GL_PROJECTION_MATRIX, projection.Data());
    Matrix4 view = math::MakeLookAt(eye, Vector3{0.0f, EYE_HEIGHT, -10.0f}, Vector3{0.0f, 1.0f, 0.0f});
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(view.Data());
    return projection * view;
}

// The sun's light from its direction, and a cool light from the sky above the camera; given after the camera, as
// glLightfv takes directions through the model-view matrix of the moment.
void SetUpLights()
{
    const GLfloat towardsSun[4] = {SUN_DIRECTION.x, SUN_DIRECTION.y, SUN_DIRECTION.z, 0.0f};
    static const GLfloat SKY_DIRECTION[4] = {0.2f, 0.8f, 0.55f, 0.0f};
    static const GLfloat SUN_LIGHT[4] = {1.0f, 0.62f, 0.38f, 1.0f};
    static const GLfloat SKY_LIGHT[4] = {0.45f, 0.50f, 0.72f, 1.0f};
    static const GLfloat AMBIENT[4] = {0.24f, 0.21f, 0.26f, 1.0f};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, AMBIENT);
    glLightfv(GL_LIGHT0, GL_POSITION, towardsSun);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, SUN_LIGHT);
    glLightfv(GL_LIGHT1, GL_POSITION, SKY_DIRECTION);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, SKY_LIGHT);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHT1);
    glEnable(GL_LIGHTING);
    glEnable(GL_COLOR_MATERIAL);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
}

void SetUpFog()
{
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, 30.0f);
    glFogf(GL_FOG_END, 140.0f);
    glFogfv(GL_FOG_COLOR, HORIZON);
}

// The ground, the wall and the pillars circling it: the occluders, drawn before the rings' boxes are queried.
void DrawScenery(const Scenery &scenery, float time)
{
    glEnable(GL_FOG);
    DrawMesh(scenery.ground);
    DrawMesh(scenery.wall);
    for (int pillar = 0; pillar < PILLAR_COUNT; pillar++) {
        float angle = 0.3f * time + FULL_TURN * static_cast<float>(pillar) / PILLAR_COUNT;
        glPushMatrix();
        glTranslatef(PILLAR_ORBIT * std::sin(angle), 0.0f, PILLAR_ORBIT * std::cos(angle));
        DrawMesh(scenery.pillar);
        glPopMatrix();
    }
}

// Where a point lands in the window: x and y in pixels (y up), z the clip-space w (negative behind the eye).
Vector3 ToWindow(const Matrix4 &projectionView, Vector3 point)
{
    Vector4 clip = projectionView * Vector4{point.x, point.y, point.z, 1.0f};
    if (clip.w <= 0.0f)
        return Vector3{0.0f, 0.0f, clip.w};
    return Vector3{(clip.x / clip.w * 0.5f + 0.5f) * WIDTH, (clip.y / clip.w * 0.5f + 0.5f) * HEIGHT, clip.w};
}

// --- The title

// What the last measured pair of frames found: the time of the box queries and the rings they let through in one, the
// time of all the rings in the other.
struct CullingCost {
    double culledMilliseconds = 0.0;
    int drawnRings = 0;
    double allMilliseconds = 0.0;
};

// A pair of frames every MEASURE_EVERY frames waits for the GPU (glFinish) before and after its rings: the first with
// the culling, the second drawing every ring and starting no queries.
constexpr int MEASURE_EVERY = 120;

enum class Measurement : uint8_t {
    NONE,
    CULLED,
    ALL,
};

std::vector<std::string> HudLines(bool culling, bool outlines, int seen, int waiting, const CullingCost &cost, const Sun &sun, double frameMilliseconds)
{
    char line[160];
    std::vector<std::string> lines;
    SDL_snprintf(line, sizeof(line), "Occlusion culling %s (A)    box outlines %s (Y)    frame %.1f ms", culling ? "on" : "off",
                 outlines ? "shown" : "hidden", frameMilliseconds);
    lines.push_back(line);
    SDL_snprintf(line, sizeof(line), "Rings drawn %d, culled %d of %d    answers not in yet %d", culling ? seen : FIELD_SIZE, culling ? FIELD_SIZE - seen : 0,
                 FIELD_SIZE, waiting);
    lines.push_back(line);
    double saved = cost.allMilliseconds - cost.culledMilliseconds;
    SDL_snprintf(line, sizeof(line), "Box queries and %d rings %.2f ms, all %d rings %.2f ms: culling %s %.2f ms", cost.drawnRings, cost.culledMilliseconds,
                 FIELD_SIZE, cost.allMilliseconds, saved >= 0.0 ? "saves" : "costs", std::fabs(saved));
    lines.push_back(line);
    SDL_snprintf(line, sizeof(line), "Sun %d%% visible (%u of %u pixels): the glare follows it", static_cast<int>(std::lround(100.0f * sun.brightness)),
                 sun.visible.pixels, sun.onScreen.pixels);
    lines.push_back(line);
    return lines;
}

bool IsQuit(const SDL_Event &event)
{
    if (event.type == SDL_EVENT_QUIT)
        return true;
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK)
        return true;
    return event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE;
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD) || !TTF_Init()) {
        std::printf("gl_occlusion_queries: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Occlusion Queries", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    TTF_Font *font = TTF_OpenFontIO(SDL_IOFromConstMem(FONT, sizeof(FONT)), true, 22.0f);
    if (context == nullptr || font == nullptr) {
        std::printf("gl_occlusion_queries: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);

    Scenery scenery{MakeGround(400.0f, 40), MakeWall(), MakePillar()};
    Mesh ringMesh = MakeRing();
    std::vector<FieldRing> field = MakeField();
    FieldBoxes boxes = MakeFieldBoxes(field);
    Sun sun = MakeSun();
    GLuint hudTexture = MakeHudTexture();
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    SetUpFog();

    bool culling = true;
    bool outlines = true;
    CullingCost cost;
    int frame = 0;
    int seen = FIELD_SIZE;  // rings whose last answer counted pixels (or that have none yet)
    int waiting = 0;        // rings whose answer has not come
    Uint64 start = SDL_GetTicksNS();
    Uint64 lastFrame = start;
    Uint64 nextHudUpdate = 0;
    Uint64 nextLog = start + SDL_NS_PER_SECOND;
    double frameSum = 0.0;
    int framesSummed = 0;
    double frameMilliseconds = 0.0;
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
            if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH)
                culling = !culling;
            if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH)
                outlines = !outlines;
        }
        float time = static_cast<float>(SDL_GetTicksNS() - start) / SDL_NS_PER_SECOND;
        Measurement measurement = Measurement::NONE;
        if (frame % MEASURE_EVERY == MEASURE_EVERY - 2)
            measurement = Measurement::CULLED;
        else if (frame % MEASURE_EVERY == MEASURE_EVERY - 1)
            measurement = Measurement::ALL;

        // The answers given since the last frame: a ring is drawn while its last answer counted pixels (or it has none yet).
        waiting = 0;
        seen = 0;
        for (FieldRing &ring : field) {
            if (!Collect(ring.query))
                waiting++;
            bool inSight = !ring.query.answered || ring.query.pixels > 0;
            ring.drawn = inSight || !culling || measurement == Measurement::ALL;
            if (inSight)
                seen++;
        }
        CollectSun(sun);

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        DrawSky();
        Vector3 eye = EyeAt(time);
        Matrix4 projectionView = SetUpCamera(eye);
        SetUpLights();
        DrawScenery(scenery, time);
        if (measurement != Measurement::NONE)
            glFinish();
        Uint64 ringsStart = SDL_GetTicksNS();
        if (measurement != Measurement::ALL)
            QueryBoxes(field, boxes);
        DrawRings(field, ringMesh, time);
        if (measurement != Measurement::NONE) {
            glFinish();
            double milliseconds = static_cast<double>(SDL_GetTicksNS() - ringsStart) / SDL_NS_PER_MS;
            if (measurement == Measurement::CULLED) {
                cost.culledMilliseconds = milliseconds;
                cost.drawnRings = seen;
            } else {
                cost.allMilliseconds = milliseconds;
            }
        }
        glDisable(GL_FOG);
        DrawSun(sun, eye);
        if (outlines)
            DrawBoxOutlines(field, boxes);
        SetUpWindowProjection();
        glDisable(GL_LIGHTING);
        glDisable(GL_DEPTH_TEST);
        Vector3 sunOnScreen = ToWindow(projectionView, eye + SUN_DIRECTION * SUN_DISTANCE);
        if (sunOnScreen.z > 0.0f)
            DrawGlare(sun, sunOnScreen);
        DrawHud(hudTexture);
        glEnable(GL_DEPTH_TEST);
        SDL_GL_SwapWindow(window);

        Uint64 now = SDL_GetTicksNS();
        frameSum += static_cast<double>(now - lastFrame) / SDL_NS_PER_MS;
        framesSummed++;
        lastFrame = now;
        frame++;
        if (now >= nextHudUpdate) {
            frameMilliseconds = frameSum / framesSummed;
            frameSum = 0.0;
            framesSummed = 0;
            UpdateHud(font, hudTexture, HudLines(culling, outlines, seen, waiting, cost, sun, frameMilliseconds));
            nextHudUpdate = now + SDL_NS_PER_SECOND / 2;
        }
        if (now >= nextLog) {
            std::printf("gl_occlusion_queries: frame %.1f ms, rings in sight %d of %d, %d answers not in, sun %u of %u pixels, saved %.2f ms, "
                        "GL error 0x%04X\n",
                        frameMilliseconds, seen, FIELD_SIZE, waiting, sun.visible.pixels, sun.onScreen.pixels,
                        cost.allMilliseconds - cost.culledMilliseconds, glGetError());
            nextLog = now + SDL_NS_PER_SECOND;
        }
    }
    TTF_CloseFont(font);
    TTF_Quit();
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
