// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Skinning: matrix-palette skinning in an ARB vertex program. Eight tentacles sway on the sea floor, a wave running
// up each of them. A tentacle is one static mesh, a tapering tube, in buffer objects sent once: every vertex carries,
// beside its position and normal, the two bones it follows and how much of each (generic attributes 1 and 6). A
// tentacle has four bones in a chain; each frame the CPU works out each bone's matrix (where the bone is now, times the
// inverse of where it was in the mesh) and sends them as 12 local parameters, three rows a bone. The vertex program picks
// each vertex's two bones by relative addressing (ARL, palette[a.x + n]), blends the two transformed positions and normals
// by the weights, and lights the result per vertex. The CPU touches no vertex: the same mesh draws all eight tentacles,
// each with its own palette. BACK on a pad (or Escape) ends the title; the frame rate goes to the debug output once a
// second.

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <vector>
#include <xodk.hpp>

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr float FULL_TURN = 2.0f * std::numbers::pi_v<float>;

namespace math = xodk::math;
using math::Matrix4;
using math::Vector3;

// --- The tentacle mesh

constexpr int BONES = 4;
constexpr float LENGTH = 3.2f;
constexpr float BONE_LENGTH = LENGTH / BONES;
constexpr int RINGS = 32;  // along the tentacle
constexpr int SIDES = 12;  // around it
constexpr float BASE_RADIUS = 0.22f;
constexpr float TIP_RADIUS = 0.0f;

// One vertex of the mesh. The bones are given as their first parameter's index (bone * 3), so the program loads them
// into the address register as they are.
struct SkinnedVertex {
    float position[3];
    float normal[3];
    float weights[3];      // the first bone's share, the second's, and the height along the tentacle (0 to 1)
    float boneOffsets[2];  // the two bones' first palette rows
};

// The two bones a point at height follows and their shares: the bones whose middles it lies between, so each joint bends
// smoothly; past the first or last middle, that bone alone.
void WeighBones(float height, SkinnedVertex &vertex)
{
    float along = height / BONE_LENGTH - 0.5f;
    int first = std::clamp(static_cast<int>(std::floor(along)), 0, BONES - 2);
    float share = std::clamp(along - static_cast<float>(first), 0.0f, 1.0f);
    vertex.weights[0] = 1.0f - share;
    vertex.weights[1] = share;
    vertex.boneOffsets[0] = static_cast<float>(first * 3);
    vertex.boneOffsets[1] = static_cast<float>((first + 1) * 3);
}

// The tube from y = 0 to LENGTH, narrowing to a point, as indexed triangles.
void BuildTentacle(std::vector<SkinnedVertex> &vertices, std::vector<GLushort> &indices)
{
    for (int ring = 0; ring <= RINGS; ring++) {
        float along = static_cast<float>(ring) / RINGS;
        float height = LENGTH * along;
        float radius = BASE_RADIUS + (TIP_RADIUS - BASE_RADIUS) * along;
        // The tube's side leans in as it narrows: its normal tilts up by that slope.
        float slope = (BASE_RADIUS - TIP_RADIUS) / LENGTH;
        for (int side = 0; side <= SIDES; side++) {
            float angle = FULL_TURN * static_cast<float>(side) / SIDES;
            Vector3 normal = math::Normalize(Vector3{std::cos(angle), slope, std::sin(angle)});
            SkinnedVertex vertex{};
            vertex.position[0] = radius * std::cos(angle);
            vertex.position[1] = height;
            vertex.position[2] = radius * std::sin(angle);
            std::memcpy(vertex.normal, &normal, sizeof(vertex.normal));
            WeighBones(height, vertex);
            vertex.weights[2] = along;
            vertices.push_back(vertex);
        }
    }
    constexpr int ROW = SIDES + 1;
    for (int ring = 0; ring < RINGS; ring++) {
        for (int side = 0; side < SIDES; side++) {
            auto corner = [ring, side](int up, int around) {
                return static_cast<GLushort>((ring + up) * ROW + side + around);
            };
            // Counter-clockwise from outside.
            indices.insert(indices.end(), {corner(0, 0), corner(1, 0), corner(1, 1), corner(0, 0), corner(1, 1), corner(0, 1)});
        }
    }
}

// The mesh in two buffer objects, and how many indices it has.
struct TentacleMesh {
    GLuint vertexBuffer = 0;
    GLuint indexBuffer = 0;
    GLsizei indexCount = 0;
};

TentacleMesh UploadTentacle()
{
    std::vector<SkinnedVertex> vertices;
    std::vector<GLushort> indices;
    BuildTentacle(vertices, indices);
    TentacleMesh mesh;
    glGenBuffers(1, &mesh.vertexBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(SkinnedVertex)), vertices.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &mesh.indexBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(GLushort)), indices.data(), GL_STATIC_DRAW);
    mesh.indexCount = static_cast<GLsizei>(indices.size());
    return mesh;
}

// Points the arrays at the vertex buffer: position and normal as usual, the weights and bones as generic attributes 1 and 6
// (the numbers NV_vertex_program leaves free).
void BindTentacleArrays(const TentacleMesh &mesh)
{
    constexpr GLsizei STRIDE = sizeof(SkinnedVertex);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vertexBuffer);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.indexBuffer);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glVertexPointer(3, GL_FLOAT, STRIDE, reinterpret_cast<const void *>(offsetof(SkinnedVertex, position)));
    glNormalPointer(GL_FLOAT, STRIDE, reinterpret_cast<const void *>(offsetof(SkinnedVertex, normal)));
    glEnableVertexAttribArrayARB(1);
    glEnableVertexAttribArrayARB(6);
    glVertexAttribPointerARB(1, 3, GL_FLOAT, GL_FALSE, STRIDE, reinterpret_cast<const void *>(offsetof(SkinnedVertex, weights)));
    glVertexAttribPointerARB(6, 2, GL_FLOAT, GL_FALSE, STRIDE, reinterpret_cast<const void *>(offsetof(SkinnedVertex, boneOffsets)));
}

void UnbindTentacleArrays()
{
    glDisableVertexAttribArrayARB(6);
    glDisableVertexAttribArrayARB(1);
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// --- The vertex program

// program.local[0..11]: the palette, three rows a bone. [12]: the direction to the light, in the world. [13], [14]: the
// colour at the base and at the tip. [15]: the ambient light.
constexpr GLuint LIGHT_PARAMETER = 12;
constexpr GLuint BASE_COLOUR_PARAMETER = 13;
constexpr GLuint TIP_COLOUR_PARAMETER = 14;
constexpr GLuint AMBIENT_PARAMETER = 15;

constexpr const char *SKINNING_PROGRAM = R"(!!ARBvp1.0
# Matrix-palette skinning: each vertex blends two of four bones.
ATTRIB position = vertex.position;
ATTRIB normal = vertex.normal;
ATTRIB weights = vertex.attrib[1];
ATTRIB bones = vertex.attrib[6];
PARAM palette[12] = { program.local[0..11] };
PARAM toLight = program.local[12];
PARAM baseColour = program.local[13];
PARAM tipColour = program.local[14];
PARAM ambient = program.local[15];
PARAM viewProjection[4] = { state.matrix.mvp };
ADDRESS bone;
TEMP moved, turned, skinned, skinnedNormal, colour;

# The first bone, by its share.
ARL bone.x, bones.x;
DP4 moved.x, palette[bone.x + 0], position;
DP4 moved.y, palette[bone.x + 1], position;
DP4 moved.z, palette[bone.x + 2], position;
DP3 turned.x, palette[bone.x + 0], normal;
DP3 turned.y, palette[bone.x + 1], normal;
DP3 turned.z, palette[bone.x + 2], normal;
MUL skinned.xyz, moved, weights.x;
MUL skinnedNormal.xyz, turned, weights.x;

# The second bone, added by its share.
ARL bone.x, bones.y;
DP4 moved.x, palette[bone.x + 0], position;
DP4 moved.y, palette[bone.x + 1], position;
DP4 moved.z, palette[bone.x + 2], position;
DP3 turned.x, palette[bone.x + 0], normal;
DP3 turned.y, palette[bone.x + 1], normal;
DP3 turned.z, palette[bone.x + 2], normal;
MAD skinned.xyz, moved, weights.y, skinned;
MAD skinnedNormal.xyz, turned, weights.y, skinnedNormal;
MOV skinned.w, position.w;

DP4 result.position.x, viewProjection[0], skinned;
DP4 result.position.y, viewProjection[1], skinned;
DP4 result.position.z, viewProjection[2], skinned;
DP4 result.position.w, viewProjection[3], skinned;

# Diffuse light on the blended normal, over a colour from base to tip.
DP3 turned.w, skinnedNormal, skinnedNormal;
RSQ turned.w, turned.w;
MUL skinnedNormal.xyz, skinnedNormal, turned.w;
DP3 colour.w, skinnedNormal, toLight;
MAX colour.w, colour.w, ambient.w;
SUB colour.xyz, tipColour, baseColour;
MAD colour.xyz, colour, weights.z, baseColour;
MUL colour.xyz, colour, colour.w;
ADD result.color.xyz, colour, ambient;
MOV result.color.w, baseColour.w;
END
)";

// Loads the program; false (with the error on the debug output) when it does not assemble.
bool LoadSkinningProgram(GLuint program)
{
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, program);
    glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, static_cast<GLsizei>(std::strlen(SKINNING_PROGRAM)), SKINNING_PROGRAM);
    if (glGetError() == GL_NO_ERROR)
        return true;
    std::printf("gl_skinning: the vertex program: %s\n", reinterpret_cast<const char *>(glGetString(GL_PROGRAM_ERROR_STRING_ARB)));
    return false;
}

// --- The bones

constexpr int TENTACLES = 8;

// Where a tentacle stands and how it moves: its place on the floor, the direction it bends in, and its wave's phase.
struct Tentacle {
    Matrix4 placement;
    Vector3 bendAxis;
    float phase;
    float tipColour[4];
};

std::array<Tentacle, TENTACLES> tentacles;

// Seven in a ring and one in the middle, each bending across its own direction.
void PlaceTentacles()
{
    static const float TIPS[TENTACLES][4] = {{1.0f, 0.45f, 0.6f, 1.0f}, {1.0f, 0.7f, 0.3f, 1.0f}, {0.6f, 0.9f, 1.0f, 1.0f}, {0.9f, 0.5f, 1.0f, 1.0f},
                                             {1.0f, 0.45f, 0.6f, 1.0f}, {1.0f, 0.7f, 0.3f, 1.0f}, {0.6f, 0.9f, 1.0f, 1.0f}, {1.0f, 0.9f, 0.5f, 1.0f}};
    for (int index = 0; index < TENTACLES; index++) {
        Tentacle &tentacle = tentacles[static_cast<size_t>(index)];
        float angle = FULL_TURN * static_cast<float>(index) / (TENTACLES - 1);
        Vector3 place = index == TENTACLES - 1 ? Vector3{0.0f, 0.0f, 0.0f} : Vector3{1.3f * std::cos(angle), 0.0f, 1.3f * std::sin(angle)};
        // Leaning outwards, away from the middle one.
        float lean = index == TENTACLES - 1 ? 0.0f : -0.3f;
        tentacle.placement = math::MakeTranslation(place) * math::MakeRotation(Vector3{-std::sin(angle), 0.0f, std::cos(angle)}, lean);
        tentacle.bendAxis = math::Normalize(Vector3{std::sin(angle * 1.7f), 0.0f, std::cos(angle * 1.7f)});
        tentacle.phase = 0.9f * static_cast<float>(index);
        std::memcpy(tentacle.tipColour, TIPS[index], sizeof(tentacle.tipColour));
    }
}

// The palette of one tentacle at time: each bone turns at its root by a wave running up the chain. A bone's matrix takes a
// mesh point from where the bone was in the mesh (BONE_LENGTH * bone up the y axis) to where it is now.
std::array<Matrix4, BONES> PoseBones(const Tentacle &tentacle, float time)
{
    std::array<Matrix4, BONES> palette;
    Matrix4 chain = tentacle.placement;
    for (int bone = 0; bone < BONES; bone++) {
        float bend = 0.38f * std::sin(1.7f * time + tentacle.phase - 0.8f * static_cast<float>(bone));
        float twist = 0.25f * std::sin(0.6f * time + tentacle.phase + static_cast<float>(bone));
        if (bone > 0)
            chain = chain * math::MakeTranslation(Vector3{0.0f, BONE_LENGTH, 0.0f});
        chain = chain * math::MakeRotation(tentacle.bendAxis, bend) * math::MakeRotationY(twist);
        palette[static_cast<size_t>(bone)] = chain * math::MakeTranslation(Vector3{0.0f, -BONE_LENGTH * static_cast<float>(bone), 0.0f});
    }
    return palette;
}

// Sends a palette as program.local[0..11]: each bone's top three rows (a Matrix4 keeps columns).
void SendPalette(const std::array<Matrix4, BONES> &palette)
{
    for (int bone = 0; bone < BONES; bone++) {
        const Matrix4 &matrix = palette[static_cast<size_t>(bone)];
        for (int row = 0; row < 3; row++) {
            const float *columns = matrix.Data();
            GLfloat values[4] = {columns[row], columns[4 + row], columns[8 + row], columns[12 + row]};
            glProgramLocalParameter4fvARB(GL_VERTEX_PROGRAM_ARB, static_cast<GLuint>(bone * 3 + row), values);
        }
    }
}

// --- The scene

// The light and the colours every tentacle shares; the ambient's w is the least diffuse light a side gets.
void SetSharedParameters()
{
    Vector3 toLight = math::Normalize(Vector3{0.4f, 1.0f, 0.5f});
    glProgramLocalParameter4fARB(GL_VERTEX_PROGRAM_ARB, LIGHT_PARAMETER, toLight.x, toLight.y, toLight.z, 0.0f);
    glProgramLocalParameter4fARB(GL_VERTEX_PROGRAM_ARB, BASE_COLOUR_PARAMETER, 0.4f, 0.22f, 0.7f, 1.0f);
    glProgramLocalParameter4fARB(GL_VERTEX_PROGRAM_ARB, AMBIENT_PARAMETER, 0.08f, 0.1f, 0.16f, 0.2f);
}

void DrawTentacles(const TentacleMesh &mesh, GLuint program, float time)
{
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, program);
    glEnable(GL_VERTEX_PROGRAM_ARB);
    SetSharedParameters();
    BindTentacleArrays(mesh);
    for (const Tentacle &tentacle : tentacles) {
        SendPalette(PoseBones(tentacle, time));
        glProgramLocalParameter4fvARB(GL_VERTEX_PROGRAM_ARB, TIP_COLOUR_PARAMETER, tentacle.tipColour);
        glDrawElements(GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_SHORT, nullptr);
    }
    UnbindTentacleArrays();
    glDisable(GL_VERTEX_PROGRAM_ARB);
}

// The sea floor: a sandy disc, darker towards its edge (fixed function).
void DrawFloor()
{
    constexpr int SEGMENTS = 48;
    constexpr float RADIUS = 6.0f;
    glBegin(GL_TRIANGLE_FAN);
    glColor3f(0.42f, 0.38f, 0.3f);
    glVertex3f(0.0f, 0.0f, 0.0f);
    glColor3f(0.05f, 0.08f, 0.14f);
    for (int segment = SEGMENTS; segment >= 0; segment--) {
        float angle = FULL_TURN * static_cast<float>(segment) / SEGMENTS;
        glVertex3f(RADIUS * std::cos(angle), 0.0f, RADIUS * std::sin(angle));
    }
    glEnd();
}

// The camera circles slowly, looking a little down at the tentacles.
void SetUpCamera(float time)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    double aspect = static_cast<double>(WIDTH) / HEIGHT;
    glFrustum(-0.4 * aspect, 0.4 * aspect, -0.4, 0.4, 1.0, 40.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(0.0f, -1.8f, -7.0f);
    glRotatef(16.0f, 1.0f, 0.0f, 0.0f);
    glRotatef(time * 7.0f, 0.0f, 1.0f, 0.0f);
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
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::printf("gl_skinning: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window *window = SDL_CreateWindow("GL Skinning", WIDTH, HEIGHT, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("gl_skinning: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    GLuint program = 0;
    glGenProgramsARB(1, &program);
    if (!LoadSkinningProgram(program))
        return 1;
    TentacleMesh mesh = UploadTentacle();
    PlaceTentacles();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glClearColor(0.03f, 0.07f, 0.14f, 1.0f);

    bool running = true;
    Uint64 start = SDL_GetTicks();
    Uint64 secondStart = start;
    int framesThisSecond = 0;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
        }
        float time = static_cast<float>(SDL_GetTicks() - start) / 1000.0f;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        SetUpCamera(time);
        DrawFloor();
        DrawTentacles(mesh, program, time);
        SDL_GL_SwapWindow(window);

        framesThisSecond++;
        Uint64 now = SDL_GetTicks();
        if (now - secondStart >= 1000) {
            std::printf("gl_skinning: %d frames a second, GL error 0x%04X\n", framesThisSecond, glGetError());
            secondStart = now;
            framesThisSecond = 0;
        }
    }
    glDeleteBuffers(1, &mesh.vertexBuffer);
    glDeleteBuffers(1, &mesh.indexBuffer);
    glDeleteProgramsARB(1, &program);
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
