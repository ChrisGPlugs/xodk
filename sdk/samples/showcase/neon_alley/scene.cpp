// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The alley's geometry, camera and lamp (scene.hpp). The street (48 x 160 quads) and the walls are each one
// triangle strip in a static vertex buffer, rows joined by degenerate triangles, so each draws with one glDrawArrays;
// the props are boxes and prisms compiled into display lists with the same attributes, so the same programs draw them.

#include "scene.hpp"

#include "signs.hpp"

#include <GL/glext.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <random>
#include <vector>

namespace neon_alley {

namespace {

using xodk::math::Cross;
using xodk::math::Length;
using xodk::math::Normalize;

// --- The alley's measurements

constexpr float ALLEY_HALF_WIDTH = 6.0f;
constexpr float STREET_HALF_WIDTH = 4.5f;
constexpr float SIDEWALK_HEIGHT = 0.15f;
constexpr float WALL_HEIGHT = 14.0f;
constexpr float NEAR_END = 0.0f;
constexpr float ARCH_Z = -40.0f;
constexpr float FAR_END = -46.0f;
constexpr float STREET_DEPRESSION = 0.03f;

// The texture sizes in metres: one repeat of each texture.
constexpr float COBBLE_METRES = 1.5f;
constexpr float BRICK_METRES = 2.0f;
constexpr float GRIME_METRES = 1.0f;

// --- Strips in vertex buffers

// A grid over origin + u * uEdge + v * vEdge (u and v 0 to 1), its normal Cross(uEdge, vEdge), raised along the
// normal by heightAt (or flat).
struct GridSurface {
    Vector3 origin;
    Vector3 uEdge;
    Vector3 vEdge;
    int uSegments;
    int vSegments;
    float metresPerRepeat;
    float (*heightAt)(Vector3 position);
};

Vector3 GridPosition(const GridSurface &surface, int column, int row)
{
    column = std::clamp(column, 0, surface.uSegments);
    row = std::clamp(row, 0, surface.vSegments);
    float u = static_cast<float>(column) / static_cast<float>(surface.uSegments);
    float v = static_cast<float>(row) / static_cast<float>(surface.vSegments);
    Vector3 position = surface.origin + surface.uEdge * u + surface.vEdge * v;
    if (surface.heightAt != nullptr)
        position += Normalize(Cross(surface.uEdge, surface.vEdge)) * surface.heightAt(position);
    return position;
}

void Store(float *to, Vector3 vector)
{
    to[0] = vector.x;
    to[1] = vector.y;
    to[2] = vector.z;
}

BumpVertex MakeGridVertex(const GridSurface &surface, int column, int row)
{
    Vector3 position = GridPosition(surface, column, row);
    Vector3 alongU = GridPosition(surface, column + 1, row) - GridPosition(surface, column - 1, row);
    Vector3 alongV = GridPosition(surface, column, row + 1) - GridPosition(surface, column, row - 1);
    BumpVertex vertex{};
    Store(vertex.position, position);
    Store(vertex.normal, Normalize(Cross(alongU, alongV)));
    Store(vertex.tangent, Normalize(alongU));
    Store(vertex.binormal, Normalize(alongV));
    float u = static_cast<float>(column) / static_cast<float>(surface.uSegments);
    float v = static_cast<float>(row) / static_cast<float>(surface.vSegments);
    vertex.textureCoordinates[0] = u * Length(surface.uEdge) / surface.metresPerRepeat;
    vertex.textureCoordinates[1] = v * Length(surface.vEdge) / surface.metresPerRepeat;
    return vertex;
}

// Appends the grid to strip, row after row, each row's triangles turning counter-clockwise seen from the normal's side.
// Two repeated vertices join it to what strip held before and each row to the next (four degenerate triangles, which
// keep every row's winding, since each row has an even number of vertices).
template <typename Vertex, typename MakeVertex>
void AppendGrid(std::vector<Vertex> &strip, int uSegments, int vSegments, MakeVertex makeVertex)
{
    for (int row = 0; row < vSegments; row++) {
        if (!strip.empty()) {
            strip.push_back(strip.back());
            strip.push_back(makeVertex(0, row + 1));
        }
        for (int column = 0; column <= uSegments; column++) {
            strip.push_back(makeVertex(column, row + 1));
            strip.push_back(makeVertex(column, row));
        }
    }
}

void AppendSurface(std::vector<BumpVertex> &strip, const GridSurface &surface)
{
    AppendGrid(strip, surface.uSegments, surface.vSegments, [&surface](int column, int row) {
        return MakeGridVertex(surface, column, row);
    });
}

template <typename Vertex>
StripMesh UploadStrip(const std::vector<Vertex> &strip)
{
    StripMesh mesh{0, static_cast<GLsizei>(strip.size())};
    glGenBuffers(1, &mesh.buffer);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.buffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(strip.size() * sizeof(Vertex)), strip.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return mesh;
}

// The street's height: a shallow trough down the middle where the rain collects.
float StreetHeight(Vector3 position)
{
    float across = position.x / STREET_HALF_WIDTH;
    return -STREET_DEPRESSION * (1.0f - across * across);
}

constexpr int STREET_COLUMNS = 24;
constexpr int STREET_ROWS = 80;

// The street: 24 x 80 cells of about half a metre (the lamp's and the neon's vectors are interpolated across each;
// finer cost the vertex programs more than they showed).
GridSurface StreetSurface()
{
    return GridSurface{{-STREET_HALF_WIDTH, 0.0f, NEAR_END}, {2.0f * STREET_HALF_WIDTH, 0.0f, 0.0f}, {0.0f, 0.0f, ARCH_Z - NEAR_END},
                       STREET_COLUMNS, STREET_ROWS,
                       COBBLE_METRES, StreetHeight};
}

StripMesh MakeStreet()
{
    std::vector<BumpVertex> strip;
    AppendSurface(strip, StreetSurface());
    return UploadStrip(strip);
}

// The four walls, in 1 m quads (the light vector is interpolated across each).
StripMesh MakeWalls()
{
    constexpr float LENGTH = NEAR_END - FAR_END;
    constexpr float WIDTH = 2.0f * ALLEY_HALF_WIDTH;
    const GridSurface walls[] = {
        {{-ALLEY_HALF_WIDTH, 0.0f, NEAR_END}, {0.0f, 0.0f, -LENGTH}, {0.0f, WALL_HEIGHT, 0.0f}, 46, 14, BRICK_METRES, nullptr},
        {{ALLEY_HALF_WIDTH, 0.0f, FAR_END}, {0.0f, 0.0f, LENGTH}, {0.0f, WALL_HEIGHT, 0.0f}, 46, 14, BRICK_METRES, nullptr},
        {{ALLEY_HALF_WIDTH, 0.0f, NEAR_END}, {-WIDTH, 0.0f, 0.0f}, {0.0f, WALL_HEIGHT, 0.0f}, 12, 14, BRICK_METRES, nullptr},
        {{-ALLEY_HALF_WIDTH, 0.0f, FAR_END}, {WIDTH, 0.0f, 0.0f}, {0.0f, WALL_HEIGHT, 0.0f}, 12, 14, BRICK_METRES, nullptr},
    };
    std::vector<BumpVertex> strip;
    for (const GridSurface &wall : walls)
        AppendSurface(strip, wall);
    return UploadStrip(strip);
}

// --- Display lists of props

struct Door {
    float wallX;
    float z;
};

constexpr float DOOR_WIDTH = 1.2f;
constexpr float DOOR_HEIGHT = 2.3f;
constexpr Door DOORS[4] = {{-ALLEY_HALF_WIDTH, -8.5f}, {-ALLEY_HALF_WIDTH, -33.0f}, {ALLEY_HALF_WIDTH, -5.0f}, {ALLEY_HALF_WIDTH, -29.0f}};

// One quad of GL_QUADS from corner along uEdge and vEdge, facing Cross(uEdge, vEdge), with its tangent frame and
// texture coordinates in repeats of metresPerRepeat.
void EmitQuad(Vector3 corner, Vector3 uEdge, Vector3 vEdge, float metresPerRepeat)
{
    Vector3 normal = Normalize(Cross(uEdge, vEdge));
    Vector3 tangent = Normalize(uEdge);
    Vector3 binormal = Normalize(vEdge);
    float uRepeats = Length(uEdge) / metresPerRepeat;
    float vRepeats = Length(vEdge) / metresPerRepeat;
    glNormal3f(normal.x, normal.y, normal.z);
    glMultiTexCoord3f(GL_TEXTURE1, tangent.x, tangent.y, tangent.z);
    glMultiTexCoord3f(GL_TEXTURE2, binormal.x, binormal.y, binormal.z);
    const Vector3 corners[4] = {corner, corner + uEdge, corner + uEdge + vEdge, corner + vEdge};
    const float coordinates[4][2] = {{0.0f, 0.0f}, {uRepeats, 0.0f}, {uRepeats, vRepeats}, {0.0f, vRepeats}};
    for (int index = 0; index < 4; index++) {
        glMultiTexCoord2f(GL_TEXTURE0, coordinates[index][0], coordinates[index][1]);
        glVertex3f(corners[index].x, corners[index].y, corners[index].z);
    }
}

// A box from low to high (its six faces outwards).
void EmitBox(Vector3 low, Vector3 high, float metresPerRepeat)
{
    Vector3 size = high - low;
    EmitQuad({high.x, low.y, high.z}, {0.0f, 0.0f, -size.z}, {0.0f, size.y, 0.0f}, metresPerRepeat);
    EmitQuad({low.x, low.y, low.z}, {0.0f, 0.0f, size.z}, {0.0f, size.y, 0.0f}, metresPerRepeat);
    EmitQuad({low.x, low.y, high.z}, {size.x, 0.0f, 0.0f}, {0.0f, size.y, 0.0f}, metresPerRepeat);
    EmitQuad({high.x, low.y, low.z}, {-size.x, 0.0f, 0.0f}, {0.0f, size.y, 0.0f}, metresPerRepeat);
    EmitQuad({low.x, high.y, high.z}, {size.x, 0.0f, 0.0f}, {0.0f, 0.0f, -size.z}, metresPerRepeat);
    EmitQuad({low.x, low.y, low.z}, {size.x, 0.0f, 0.0f}, {0.0f, 0.0f, size.z}, metresPerRepeat);
}

// The side of a vertical prism (sides faces, radius topRadius at the top and bottomRadius at the bottom) around the
// line through base, from base.y to base.y + height.
void EmitPrism(Vector3 base, float bottomRadius, float topRadius, float height, int sides, float metresPerRepeat)
{
    for (int side = 0; side < sides; side++) {
        float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(side) / static_cast<float>(sides);
        float nextAngle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(side + 1) / static_cast<float>(sides);
        Vector3 bottomNext = base + Vector3{bottomRadius * std::cos(nextAngle), 0.0f, bottomRadius * std::sin(nextAngle)};
        Vector3 bottom = base + Vector3{bottomRadius * std::cos(angle), 0.0f, bottomRadius * std::sin(angle)};
        Vector3 topNext = base + Vector3{topRadius * std::cos(nextAngle), height, topRadius * std::sin(nextAngle)};
        EmitQuad(bottomNext, bottom - bottomNext, topNext - bottomNext, metresPerRepeat);
    }
}

// A box against a wall: x0 is the wall's x, depth how far it stands out (towards the middle of the alley), from y0 to
// y1 and z0 to z1.
void EmitWallBox(float wallX, float depth, float y0, float y1, float z0, float z1, float metresPerRepeat)
{
    float inner = wallX < 0.0f ? wallX + depth : wallX - depth;
    EmitBox({std::min(wallX, inner), y0, std::min(z0, z1)}, {std::max(wallX, inner), y1, std::max(z0, z1)}, metresPerRepeat);
}

// A fire escape on the wall at wallX from z0 to z1: three landings with railings and a ladder between them.
void EmitFireEscape(float wallX, float z0, float z1)
{
    constexpr float LANDINGS[3] = {4.0f, 7.5f, 11.0f};
    constexpr float DEPTH = 1.2f;
    float outward = wallX < 0.0f ? 1.0f : -1.0f;
    float railX = wallX + outward * DEPTH;
    for (float landing : LANDINGS) {
        EmitWallBox(wallX, DEPTH, landing - 0.06f, landing, z0, z1, GRIME_METRES);
        // The rail along the outer edge and its posts.
        EmitBox({std::min(railX, railX - outward * 0.05f), landing + 0.95f, z1}, {std::max(railX, railX - outward * 0.05f), landing + 1.0f, z0},
                GRIME_METRES);
        for (float z = z1; z <= z0 + 0.01f; z += 1.0f) {
            EmitBox({std::min(railX, railX - outward * 0.05f), landing, z - 0.025f}, {std::max(railX, railX - outward * 0.05f), landing + 0.95f, z + 0.025f},
                    GRIME_METRES);
        }
    }
    // The ladder: two stiles from the street to the top landing.
    for (float stile : {z1 + 0.3f, z1 + 0.75f}) {
        EmitBox({std::min(railX, railX - outward * 0.04f), 1.2f, stile - 0.02f}, {std::max(railX, railX - outward * 0.04f), LANDINGS[2], stile + 0.02f},
                GRIME_METRES);
    }
    for (float rung = 1.4f; rung < LANDINGS[2]; rung += 0.35f) {
        EmitBox({std::min(railX, railX - outward * 0.03f), rung, z1 + 0.3f}, {std::max(railX, railX - outward * 0.03f), rung + 0.03f, z1 + 0.75f},
                GRIME_METRES);
    }
}

// The doors at z on the wall at wallX, metal doors (the grime list) set back in frames of bricks (the brick list).
void EmitDoorFrames()
{
    constexpr float FRAME = 0.25f;
    constexpr float FRAME_DEPTH = 0.3f;
    for (const Door &door : DOORS) {
        float left = door.z - DOOR_WIDTH / 2.0f;
        float right = door.z + DOOR_WIDTH / 2.0f;
        EmitWallBox(door.wallX, FRAME_DEPTH, SIDEWALK_HEIGHT, DOOR_HEIGHT + FRAME, left - FRAME, left, BRICK_METRES);
        EmitWallBox(door.wallX, FRAME_DEPTH, SIDEWALK_HEIGHT, DOOR_HEIGHT + FRAME, right, right + FRAME, BRICK_METRES);
        EmitWallBox(door.wallX, FRAME_DEPTH, DOOR_HEIGHT, DOOR_HEIGHT + FRAME, left, right, BRICK_METRES);
    }
}

void EmitDoors()
{
    for (const Door &door : DOORS)
        EmitWallBox(door.wallX, 0.05f, SIDEWALK_HEIGHT, DOOR_HEIGHT, door.z - DOOR_WIDTH / 2.0f, door.z + DOOR_WIDTH / 2.0f, GRIME_METRES);
}

void EmitArchway()
{
    constexpr float DEPTH = 0.4f;
    constexpr float PILLAR = 0.8f;
    EmitBox({-STREET_HALF_WIDTH, 0.0f, ARCH_Z - DEPTH}, {-STREET_HALF_WIDTH + PILLAR, 8.0f, ARCH_Z + DEPTH}, BRICK_METRES);
    EmitBox({STREET_HALF_WIDTH - PILLAR, 0.0f, ARCH_Z - DEPTH}, {STREET_HALF_WIDTH, 8.0f, ARCH_Z + DEPTH}, BRICK_METRES);
    EmitBox({-ALLEY_HALF_WIDTH, 8.0f, ARCH_Z - DEPTH}, {ALLEY_HALF_WIDTH, 9.0f, ARCH_Z + DEPTH}, BRICK_METRES);
}

// A sign's backing box: BACKING_MARGIN larger than the sign each way, from just behind its tubes to depth behind them.
constexpr float BACKING_MARGIN = 0.12f;

void EmitBacking(const SignPlacement &sign, float depth)
{
    Vector3 facing = Cross(sign.right, sign.up);
    Vector3 halfSize = sign.right * (sign.width * 0.5f + BACKING_MARGIN) + sign.up * (sign.height * 0.5f + BACKING_MARGIN);
    Vector3 cornerA = sign.center - facing * depth - halfSize;
    Vector3 cornerB = sign.center - facing * 0.02f + halfSize;
    EmitBox({std::min(cornerA.x, cornerB.x), std::min(cornerA.y, cornerB.y), std::min(cornerA.z, cornerB.z)},
            {std::max(cornerA.x, cornerB.x), std::max(cornerA.y, cornerB.y), std::max(cornerA.z, cornerB.z)}, GRIME_METRES);
}

GLuint CompileBrickProps()
{
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    glBegin(GL_QUADS);
    EmitArchway();
    EmitDoorFrames();
    glEnd();
    glEndList();
    return list;
}

GLuint CompileGrimeProps()
{
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    glBegin(GL_QUADS);
    // The sidewalks along both walls, and the paving beyond the archway.
    EmitBox({-ALLEY_HALF_WIDTH, 0.0f, FAR_END}, {-STREET_HALF_WIDTH, SIDEWALK_HEIGHT, NEAR_END}, GRIME_METRES);
    EmitBox({STREET_HALF_WIDTH, 0.0f, FAR_END}, {ALLEY_HALF_WIDTH, SIDEWALK_HEIGHT, NEAR_END}, GRIME_METRES);
    EmitBox({-STREET_HALF_WIDTH, -0.05f, FAR_END}, {STREET_HALF_WIDTH, 0.0f, ARCH_Z}, GRIME_METRES);
    // The steam vents' grates and manhole cover in the street (the AC units' vents are the units themselves).
    for (const SteamVentPlacement &vent : STEAM_VENTS) {
        if (vent.kind == VentKind::GRATE)
            EmitBox(vent.position + Vector3{-0.4f, -0.04f, -0.4f}, vent.position + Vector3{0.4f, 0.0f, 0.4f}, GRIME_METRES);
        else if (vent.kind == VentKind::MANHOLE)
            EmitPrism(vent.position - Vector3{0.0f, 0.04f, 0.0f}, 0.5f, 0.5f, 0.04f, 16, GRIME_METRES);
    }
    // The finale sign's backing plate just behind its tubes (seen from behind, the sign shows its back), and the three
    // brackets that stand it on the archway's beam.
    Vector3 finaleCenter = FINALE_PLACEMENT.center;
    float plateBottom = finaleCenter.y - FINALE_PLACEMENT.height * 0.4f;
    EmitBox({finaleCenter.x - FINALE_PLACEMENT.width * 0.48f, plateBottom, finaleCenter.z - 0.12f},
            {finaleCenter.x + FINALE_PLACEMENT.width * 0.48f, finaleCenter.y + FINALE_PLACEMENT.height * 0.45f, finaleCenter.z - 0.05f}, GRIME_METRES);
    for (float side : {-1.0f, 0.0f, 1.0f}) {
        float x = finaleCenter.x + side * FINALE_PLACEMENT.width * 0.4f;
        EmitBox({x - 0.05f, 9.0f, finaleCenter.z - 0.3f}, {x + 0.05f, plateBottom, finaleCenter.z - 0.06f}, GRIME_METRES);
    }
    EmitDoors();
    // AC units: (wall, height, z).
    constexpr float AIR_CONDITIONERS[5][3] = {{-1, 5.0f, -6.0f}, {-1, 8.5f, -19.0f}, {-1, 4.2f, -36.0f}, {1, 6.2f, -11.0f}, {1, 9.0f, -27.0f}};
    for (const auto &unit : AIR_CONDITIONERS)
        EmitWallBox(unit[0] * ALLEY_HALF_WIDTH, 0.7f, unit[1], unit[1] + 0.65f, unit[2] - 0.5f, unit[2] + 0.5f, GRIME_METRES);
    // Drain pipes up the walls.
    constexpr float PIPES[4][2] = {{-1, -3.2f}, {-1, -24.5f}, {1, -16.0f}, {1, -35.0f}};
    for (const auto &pipe : PIPES) {
        float x = pipe[0] * (ALLEY_HALF_WIDTH - 0.18f);
        EmitPrism({x, 0.0f, pipe[1]}, 0.09f, 0.09f, WALL_HEIGHT, 10, GRIME_METRES);
    }
    EmitFireEscape(ALLEY_HALF_WIDTH, -17.0f, -21.0f);
    EmitFireEscape(-ALLEY_HALF_WIDTH, -28.0f, -32.0f);
    // The cables the lamp and the banners hang from.
    EmitBox({-ALLEY_HALF_WIDTH, LAMP_PIVOT.y, LAMP_PIVOT.z - 0.015f}, {ALLEY_HALF_WIDTH, LAMP_PIVOT.y + 0.03f, LAMP_PIVOT.z + 0.015f}, GRIME_METRES);
    for (const BannerPlacement &banner : BANNER_PLACEMENTS) {
        float z = banner.topLeft.z;
        EmitBox({-ALLEY_HALF_WIDTH, banner.topLeft.y, z - 0.015f}, {ALLEY_HALF_WIDTH, banner.topLeft.y + 0.03f, z + 0.015f}, GRIME_METRES);
    }
    glEnd();
    glEndList();
    return list;
}

// The signs' backing boxes, a little larger than the signs and behind them (seen from behind, a sign shows its back);
// the HOTEL blade's reaches out from the wall on two brackets. Drawn in dark paint.
GLuint CompileSignBackings()
{
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    glBegin(GL_QUADS);
    for (const SignPlacement &sign : SIGN_PLACEMENTS)
        EmitBacking(sign, 0.05f);
    for (const NeonFixture &fixture : NEON_FIXTURES) {
        EmitBacking(fixture.placement, fixture.backingDepth);
        const SignPlacement &blade = fixture.placement;
        if (std::fabs(blade.right.x) < 0.5f)
            continue;
        float wallX = blade.center.x < 0.0f ? -ALLEY_HALF_WIDTH : ALLEY_HALF_WIDTH;
        float edgeX = blade.center.x + (wallX > 0.0f ? 1.0f : -1.0f) * (blade.width * 0.5f + BACKING_MARGIN);
        for (float height : {blade.height * 0.4f, -blade.height * 0.4f}) {
            float y = blade.center.y + height;
            EmitBox({std::min(edgeX, wallX), y - 0.05f, blade.center.z - 0.16f}, {std::max(edgeX, wallX), y + 0.05f, blade.center.z - 0.06f},
                    GRIME_METRES);
        }
    }
    glEnd();
    glEndList();
    return list;
}

// The lamp: its cable from the pivot and a conical shade around the bulb, LAMP_LENGTH below the pivot.
GLuint CompileLampFixture()
{
    GLuint list = glGenLists(1);
    glNewList(list, GL_COMPILE);
    glBegin(GL_QUADS);
    EmitBox({-0.015f, -LAMP_LENGTH + 0.25f, -0.015f}, {0.015f, 0.0f, 0.015f}, GRIME_METRES);
    EmitPrism({0.0f, -LAMP_LENGTH - 0.05f, 0.0f}, 0.45f, 0.12f, 0.35f, 12, GRIME_METRES);
    EmitBox({-0.08f, -LAMP_LENGTH + 0.3f, -0.08f}, {0.08f, -LAMP_LENGTH + 0.45f, 0.08f}, GRIME_METRES);
    glEnd();
    glEndList();
    return list;
}

// --- Banners and rain

constexpr int BANNER_GRID = 16;  // vertices along each side
// At full rain; the rain level draws its share of them.
constexpr int RAIN_STREAKS = 2800;

StripMesh MakeBanner()
{
    std::vector<BannerVertex> strip;
    constexpr int SEGMENTS = BANNER_GRID - 1;
    AppendGrid(strip, SEGMENTS, SEGMENTS, [](int column, int row) {
        float u = static_cast<float>(column) / SEGMENTS;
        float v = static_cast<float>(row) / SEGMENTS;
        return BannerVertex{{u, v, 0.0f}, {u, v}};
    });
    return UploadStrip(strip);
}

void MakeRain(Scene &scene)
{
    std::minstd_rand random(2001);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    std::vector<RainVertex> vertices;
    vertices.reserve(RAIN_STREAKS * 2);
    for (int streak = 0; streak < RAIN_STREAKS; streak++) {
        float x = unit(random);
        float y = unit(random);
        float z = unit(random);
        vertices.push_back(RainVertex{{x, y, z}, 0.0f});
        vertices.push_back(RainVertex{{x, y, z}, 1.0f});
    }
    glGenBuffers(1, &scene.rainBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, scene.rainBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(RainVertex)), vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    scene.rainVertexCount = static_cast<GLsizei>(vertices.size());
}

// --- The camera

constexpr float MOVE_SPEED = 4.0f;  // metres a second at full stick
constexpr float SPRINT_BOOST = 3.0f;  // the right trigger moves forward and back, and turns, faster with how far it is pressed: 4 times fully down
constexpr float TURN_SPEED = 1.8f;  // radians a second at full stick
constexpr float STICK_DEAD_ZONE = 7000.0f;
constexpr float MAXIMUM_PITCH = 1.4f;

// A stick axis from -1 to 1, 0 inside the dead zone.
float ReadAxis(SDL_Gamepad *gamepad, SDL_GamepadAxis axis)
{
    float value = static_cast<float>(SDL_GetGamepadAxis(gamepad, axis));
    if (std::fabs(value) < STICK_DEAD_ZONE)
        return 0.0f;
    float sign = value < 0.0f ? -1.0f : 1.0f;
    return sign * std::min(1.0f, (std::fabs(value) - STICK_DEAD_ZONE) / (32767.0f - STICK_DEAD_ZONE));
}

}  // namespace

StripRange StreetRows(float nearZ, float farZ)
{
    // AppendGrid's rows: the first 2 x (columns + 1) vertices, each later one 2 more for its join.
    constexpr float ROW_METRES = (NEAR_END - ARCH_Z) / STREET_ROWS;
    constexpr int ROW_VERTICES = 2 * (STREET_COLUMNS + 1);
    auto rowStart = [](int row) {
        return row == 0 ? 0 : ROW_VERTICES + (row - 1) * (ROW_VERTICES + 2);
    };
    int first = std::clamp(static_cast<int>(std::floor((NEAR_END - nearZ) / ROW_METRES)), 0, STREET_ROWS);
    int end = std::clamp(static_cast<int>(std::ceil((NEAR_END - farZ) / ROW_METRES)), first, STREET_ROWS);
    return StripRange{rowStart(first), static_cast<GLsizei>(rowStart(end) - rowStart(first))};
}

void CreateScene(Scene &scene)
{
    scene.street = MakeStreet();
    scene.walls = MakeWalls();
    scene.brickProps = CompileBrickProps();
    scene.grimeProps = CompileGrimeProps();
    scene.signBackings = CompileSignBackings();
    scene.lampFixture = CompileLampFixture();
    scene.banner = MakeBanner();
    MakeRain(scene);
}

void DestroyScene(Scene &scene)
{
    const GLuint buffers[] = {scene.street.buffer, scene.walls.buffer, scene.banner.buffer, scene.rainBuffer};
    glDeleteBuffers(static_cast<GLsizei>(std::size(buffers)), buffers);
    glDeleteLists(scene.brickProps, 1);
    glDeleteLists(scene.grimeProps, 1);
    glDeleteLists(scene.signBackings, 1);
    glDeleteLists(scene.lampFixture, 1);
    scene = {};
}

Camera MakeStartCamera()
{
    return Camera{{0.0f, 1.7f, -1.5f}, 0.0f, 0.05f, 0.0f};
}

Vector3 CameraForward(const Camera &camera)
{
    return Vector3{-std::sin(camera.yaw) * std::cos(camera.pitch), std::sin(camera.pitch), -std::cos(camera.yaw) * std::cos(camera.pitch)};
}

Vector3 CameraRight(const Camera &camera)
{
    return Vector3{std::cos(camera.yaw), 0.0f, -std::sin(camera.yaw)};
}

Vector3 CameraUp(const Camera &camera)
{
    Vector3 level = Cross(CameraRight(camera), CameraForward(camera));
    return level * std::cos(camera.roll) + CameraRight(camera) * std::sin(camera.roll);
}

xodk::math::Matrix4 MakeViewMatrix(const Camera &camera)
{
    return xodk::math::MakeLookAt(camera.position, camera.position + CameraForward(camera), CameraUp(camera));
}

void FlyCamera(Camera &camera, SDL_Gamepad *gamepad, float seconds, bool invertVertical)
{
    if (gamepad == nullptr)
        return;
    float strafe = ReadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX);
    float sprint = static_cast<float>(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) / 32767.0f;
    float boost = 1.0f + SPRINT_BOOST * std::clamp(sprint, 0.0f, 1.0f);
    float advance = -ReadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY) * boost;
    float turn = ReadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTX) * boost;
    float tilt = ReadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTY) * boost * (invertVertical ? -1.0f : 1.0f);
    camera.yaw -= turn * TURN_SPEED * seconds;
    camera.pitch = std::clamp(camera.pitch - tilt * TURN_SPEED * seconds, -MAXIMUM_PITCH, MAXIMUM_PITCH);
    camera.position += (CameraForward(camera) * advance + CameraRight(camera) * strafe) * (MOVE_SPEED * seconds);
    camera.position.x = std::clamp(camera.position.x, -ALLEY_HALF_WIDTH + 0.4f, ALLEY_HALF_WIDTH - 0.4f);
    camera.position.y = std::clamp(camera.position.y, 0.4f, WALL_HEIGHT - 0.5f);
    camera.position.z = std::clamp(camera.position.z, FAR_END + 0.5f, NEAR_END - 0.5f);
}

Lamp ComputeLamp(float seconds)
{
    float angle = std::asin(0.8f * std::sin(seconds) / LAMP_LENGTH);
    return Lamp{angle, LAMP_PIVOT + Vector3{LAMP_LENGTH * std::sin(angle), -LAMP_LENGTH * std::cos(angle), 0.0f}};
}

}  // namespace neon_alley
