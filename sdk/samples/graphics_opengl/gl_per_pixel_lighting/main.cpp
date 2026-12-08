// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// GL Per-Pixel Lighting: diffuse and specular light worked out for every pixel from a normal map, with an
// ARB_vertex_program and all eight NV_register_combiners stages, the way the NV2A lights its best-looking surfaces. A
// tiled torus turns over a tiled floor while a warm light circles them.
//
// The vertex program puts the light's vector and the half vector (between the light and the eye) into each vertex's
// tangent space (its tangent and bitangent come in as texture coordinates 1 and 2, beside its normal): the light's
// vector unnormalized as texture coordinate 2, which a normalization cube map on unit 2 turns into a unit vector per
// pixel; the half vector normalized as the primary colour (0.5 + 0.5 H); the light's falloff, 1 - d^2 / range^2, as
// the primary alpha. Unit 0 holds the normal map (gloss in its alpha), unit 1 the colours. The combiners:
//   0: N.L and N.H, dot products of expanded (2x - 1) inputs
//   1: diffuse = N.L x the light's colour                  (N.H)^2
//   2: diffuse x falloff + ambient                          (N.H)^4
//   3: x the surface's colour                                (N.H)^8
//   4:                                                       (N.H)^16: the specular power, from squaring
//   5:                                                       x falloff
//   6:                                                       x gloss
//   7: + specular x the light's specular colour
// Per-stage constants (NV_register_combiners2) give each stage its own colour. The picture is 16-bit (R5G6B5,
// dithered) with a 24-bit depth and stencil buffer, at 720p when the console's video settings allow it.
//
// BACK on a pad (or Escape) ends the title. Once a second the debug output gets the frame statistics, with each pass's
// GPU time (gl::BeginPass; xemu writes no GPU times).

#include <GL/gl.h>
#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <vector>
#include <xodk.hpp>

namespace {

using xodk::math::Matrix4;
using xodk::math::Vector3;
namespace gl = xodk::graphics::gl;

constexpr float TURN = 2.0f * std::numbers::pi_v<float>;

// --- Textures

constexpr int TEXTURE_SIZE = 128;
constexpr int TILE_SIZE = 32;

// A repeating, mipmapped TEXTURE_SIZE x TEXTURE_SIZE RGBA texture from texel(x, y, rgba).
template <typename Texel>
GLuint MakeTexture(Texel texel)
{
    std::vector<GLubyte> image(TEXTURE_SIZE * TEXTURE_SIZE * 4);
    for (int y = 0; y < TEXTURE_SIZE; y++) {
        for (int x = 0; x < TEXTURE_SIZE; x++)
            texel(x, y, &image[static_cast<size_t>(y * TEXTURE_SIZE + x) * 4]);
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, TEXTURE_SIZE, TEXTURE_SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    return texture;
}

// -1 to 1 as 0 to 255, 0 as 128: the combiners' expand mapping (2x - 1) reads it back.
GLubyte EncodeSigned(float value)
{
    return static_cast<GLubyte>(std::lround((value * 0.5f + 0.5f) * 255.0f));
}

// Rounded tiles (flat in the middle, sloping into a groove), glossy, the grooves matte.
GLuint MakeNormalMap()
{
    return MakeTexture([](int x, int y, GLubyte *rgba) {
        float u = (static_cast<float>(x % TILE_SIZE) + 0.5f) / (TILE_SIZE / 2.0f) - 1.0f;
        float v = (static_cast<float>(y % TILE_SIZE) + 0.5f) / (TILE_SIZE / 2.0f) - 1.0f;
        Vector3 normal = xodk::math::Normalize(Vector3{-1.5f * std::pow(u, 5.0f), -1.5f * std::pow(v, 5.0f), 1.0f});
        rgba[0] = EncodeSigned(normal.x);
        rgba[1] = EncodeSigned(normal.y);
        rgba[2] = EncodeSigned(normal.z);
        rgba[3] = std::fabs(u) > 0.9f || std::fabs(v) > 0.9f ? 40 : 255;
    });
}

// Tiles in shades of (red, green, blue), darker in the grooves.
GLuint MakeColours(float red, float green, float blue)
{
    return MakeTexture([red, green, blue](int x, int y, GLubyte *rgba) {
        int tile = (x / TILE_SIZE) * 5 + (y / TILE_SIZE) * 3;
        bool groove = x % TILE_SIZE == 0 || y % TILE_SIZE == 0;
        float light = groove ? 0.35f : 0.75f + 0.06f * static_cast<float>(tile % 5);
        rgba[0] = static_cast<GLubyte>(255.0f * red * light);
        rgba[1] = static_cast<GLubyte>(255.0f * green * light);
        rgba[2] = static_cast<GLubyte>(255.0f * blue * light);
        rgba[3] = 255;
    });
}

// Each texel its own direction, 0.5 + 0.5 (x, y, z): reads a unit vector from an unnormalized one.
GLuint MakeNormalizationCubeMap()
{
    constexpr int SIZE = 64;
    GLuint cube = 0;
    glGenTextures(1, &cube);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cube);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    std::vector<GLubyte> image(SIZE * SIZE * 4, 255);
    for (int face = 0; face < 6; face++) {
        for (int y = 0; y < SIZE; y++) {
            for (int x = 0; x < SIZE; x++) {
                float s = 2.0f * (static_cast<float>(x) + 0.5f) / SIZE - 1.0f;
                float t = 2.0f * (static_cast<float>(y) + 0.5f) / SIZE - 1.0f;
                // The GL's cube map face table: +X, -X, +Y, -Y, +Z, -Z.
                const Vector3 directions[6] = {{1.0f, -t, -s}, {-1.0f, -t, s}, {s, 1.0f, t}, {s, -1.0f, -t}, {s, -t, 1.0f}, {-s, -t, -1.0f}};
                Vector3 direction = xodk::math::Normalize(directions[face]);
                GLubyte *texel = &image[static_cast<size_t>(y * SIZE + x) * 4];
                texel[0] = EncodeSigned(direction.x);
                texel[1] = EncodeSigned(direction.y);
                texel[2] = EncodeSigned(direction.z);
            }
        }
        glTexImage2D(static_cast<GLenum>(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face), 0, GL_RGBA8, SIZE, SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    }
    return cube;
}

// --- Meshes

// A vertex with its frame: the tangent and bitangent run the way the texture's s and t grow.
struct Vertex {
    Vector3 position;
    Vector3 normal;
    Vector3 tangent;
    Vector3 bitangent;
    float s;
    float t;
};

// Triangles in a buffer object.
struct Mesh {
    GLuint buffer = 0;
    GLsizei count = 0;
};

// A grid of columns x rows quads from at(u, v), u and v from 0 to 1, wound anticlockwise when (u, v, normal) is.
template <typename At>
Mesh MakeGrid(int columns, int rows, At at)
{
    std::vector<Vertex> vertices;
    for (int row = 0; row < rows; row++) {
        for (int column = 0; column < columns; column++) {
            const int corners[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
            for (const auto &corner : corners)
                vertices.push_back(at(static_cast<float>(column + corner[0]) / columns, static_cast<float>(row + corner[1]) / rows));
        }
    }
    Mesh mesh;
    mesh.count = static_cast<GLsizei>(vertices.size());
    glGenBuffers(1, &mesh.buffer);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.buffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)), vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    return mesh;
}

Mesh MakeTorus()
{
    return MakeGrid(64, 24, [](float u, float v) {
        // Around the ring the other way, so the triangles wind anticlockwise seen from outside.
        float around = (1.0f - u) * TURN;
        float tube = v * TURN;
        Vector3 out{std::cos(around), 0.0f, std::sin(around)};
        Vector3 normal = std::cos(tube) * out + Vector3{0.0f, std::sin(tube), 0.0f};
        Vector3 bitangent = -std::sin(tube) * out + Vector3{0.0f, std::cos(tube), 0.0f};
        return Vertex{out + 0.45f * normal, normal, Vector3{std::sin(around), 0.0f, -std::cos(around)}, bitangent, u * 12.0f, v * 3.0f};
    });
}

Mesh MakeFloor()
{
    return MakeGrid(8, 8, [](float u, float v) {
        Vector3 position{(u - 0.5f) * 12.0f, -1.6f, (0.5f - v) * 12.0f};
        return Vertex{position, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, u * 6.0f, v * 6.0f};
    });
}

// Draws mesh with its texture coordinates as set 0, its tangents as set 1 and its bitangents as set 2.
void DrawMesh(const Mesh &mesh)
{
    glBindBuffer(GL_ARRAY_BUFFER, mesh.buffer);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(Vertex), reinterpret_cast<const void *>(offsetof(Vertex, position)));
    glNormalPointer(GL_FLOAT, sizeof(Vertex), reinterpret_cast<const void *>(offsetof(Vertex, normal)));
    const size_t offsets[3] = {offsetof(Vertex, s), offsetof(Vertex, tangent), offsetof(Vertex, bitangent)};
    for (int set = 0; set < 3; set++) {
        glClientActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + set));
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(set == 0 ? 2 : 3, GL_FLOAT, sizeof(Vertex), reinterpret_cast<const void *>(offsets[set]));
    }
    glDrawArrays(GL_TRIANGLES, 0, mesh.count);
    for (int set = 2; set >= 0; set--) {
        glClientActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + set));
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    }
    glDisableClientState(GL_NORMAL_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// --- The vertex program

// env[0] the light's position and env[1] the eye's, in the object's own space; env[2] (1 / range^2, 1, 0.5, 0).
constexpr const char *LIGHTING_PROGRAM = R"(!!ARBvp1.0
PARAM mvp[4] = { state.matrix.mvp };
PARAM lightPosition = program.env[0];
PARAM eyePosition = program.env[1];
PARAM factors = program.env[2];
TEMP toLight, toEye, halfVector, local, scalars;
DP4 result.position.x, mvp[0], vertex.position;
DP4 result.position.y, mvp[1], vertex.position;
DP4 result.position.z, mvp[2], vertex.position;
DP4 result.position.w, mvp[3], vertex.position;
MOV result.texcoord[0], vertex.texcoord[0];
MOV result.texcoord[1], vertex.texcoord[0];
SUB toLight, lightPosition, vertex.position;
DP3 result.texcoord[2].x, vertex.texcoord[1], toLight;
DP3 result.texcoord[2].y, vertex.texcoord[2], toLight;
DP3 result.texcoord[2].z, vertex.normal, toLight;
MOV result.texcoord[2].w, factors.y;
DP3 scalars.x, toLight, toLight;
MUL scalars.y, scalars.x, factors.x;
MIN scalars.y, scalars.y, factors.y;
SUB result.color.primary.w, factors.y, scalars.y;
RSQ scalars.x, scalars.x;
MUL toLight.xyz, toLight, scalars.x;
SUB toEye, eyePosition, vertex.position;
DP3 scalars.z, toEye, toEye;
RSQ scalars.z, scalars.z;
MAD halfVector.xyz, toEye, scalars.z, toLight;
DP3 local.x, vertex.texcoord[1], halfVector;
DP3 local.y, vertex.texcoord[2], halfVector;
DP3 local.z, vertex.normal, halfVector;
DP3 scalars.w, local, local;
RSQ scalars.w, scalars.w;
MUL local.xyz, local, scalars.w;
MAD result.color.primary.xyz, local, factors.z, factors.z;
END
)";

GLuint LoadProgram()
{
    GLuint program = 0;
    glGenProgramsARB(1, &program);
    glBindProgramARB(GL_VERTEX_PROGRAM_ARB, program);
    glProgramStringARB(GL_VERTEX_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, static_cast<GLsizei>(std::strlen(LIGHTING_PROGRAM)), LIGHTING_PROGRAM);
    GLint errorPosition = -1;
    glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &errorPosition);
    if (errorPosition != -1)
        std::printf("gl_per_pixel_lighting: %s\n", reinterpret_cast<const char *>(glGetString(GL_PROGRAM_ERROR_STRING_ARB)));
    return program;
}

// --- The register combiners

// One input: a register, its mapping, the part read (GL_RGB, GL_ALPHA, or GL_BLUE for a dot product in an alpha portion).
struct Input {
    GLenum source;
    GLenum mapping;
    GLenum part;
};

constexpr Input ZERO_RGB{GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB};
constexpr Input ONE_RGB{GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_RGB};
constexpr Input ZERO_ALPHA{GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA};
// The unsigned mapping clamps what is below 0 (a light from behind, N.L < 0) to 0.
constexpr Input DIFFUSE{GL_SPARE0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB};
constexpr Input SPECULAR{GL_SPARE1_NV, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA};
constexpr Input FALLOFF{GL_PRIMARY_COLOR_NV, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA};
constexpr Input STAGE_CONSTANT{GL_CONSTANT_COLOR0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB};

// A stage portion whole: A x B to product, C x D to secondProduct (dot products when dots), their sum to sum, with
// stage's constant 0 colour when colour is not null.
void SetStage(int stage, GLenum portion, Input a, Input b, Input c, Input d, GLenum product, GLenum secondProduct, GLenum sum, bool dots = false,
              const GLfloat *colour = nullptr)
{
    auto combiner = static_cast<GLenum>(GL_COMBINER0_NV + stage);
    const Input inputs[4] = {a, b, c, d};
    for (int variable = 0; variable < 4; variable++) {
        glCombinerInputNV(combiner, portion, static_cast<GLenum>(GL_VARIABLE_A_NV + variable), inputs[variable].source, inputs[variable].mapping,
                          inputs[variable].part);
    }
    GLboolean dot = dots ? GL_TRUE : GL_FALSE;
    glCombinerOutputNV(combiner, portion, product, secondProduct, sum, GL_NONE, GL_NONE, dot, dot, GL_FALSE);
    if (colour != nullptr)
        glCombinerStageParameterfvNV(combiner, GL_CONSTANT_COLOR0_NV, colour);
}

// Stage's alpha portion: spare 1 alpha = a x b; its colour portion does nothing when unusedRgb.
void SetSpecularStage(int stage, Input a, Input b, bool unusedRgb)
{
    SetStage(stage, GL_ALPHA, a, b, ZERO_ALPHA, ZERO_ALPHA, GL_SPARE1_NV, GL_DISCARD_NV, GL_DISCARD_NV);
    if (unusedRgb)
        SetStage(stage, GL_RGB, ZERO_RGB, ZERO_RGB, ZERO_RGB, ZERO_RGB, GL_DISCARD_NV, GL_DISCARD_NV, GL_DISCARD_NV);
}

void SetUpCombiners()
{
    static const GLfloat LIGHT[4] = {1.0f, 0.85f, 0.65f, 1.0f};
    static const GLfloat AMBIENT[4] = {0.12f, 0.13f, 0.18f, 1.0f};
    static const GLfloat SPECULAR_COLOUR[4] = {0.9f, 0.8f, 0.65f, 1.0f};
    const Input normal{GL_TEXTURE0_ARB, GL_EXPAND_NORMAL_NV, GL_RGB};
    const Input toLight{GL_TEXTURE2_ARB, GL_EXPAND_NORMAL_NV, GL_RGB};
    const Input halfVector{GL_PRIMARY_COLOR_NV, GL_EXPAND_NORMAL_NV, GL_RGB};
    const Input dotProduct{GL_SPARE1_NV, GL_UNSIGNED_IDENTITY_NV, GL_BLUE};
    glCombinerParameteriNV(GL_NUM_GENERAL_COMBINERS_NV, 8);
    glEnable(GL_PER_STAGE_CONSTANTS_NV);
    SetStage(0, GL_RGB, normal, toLight, normal, halfVector, GL_SPARE0_NV, GL_SPARE1_NV, GL_DISCARD_NV, true);
    SetStage(0, GL_ALPHA, ZERO_ALPHA, ZERO_ALPHA, ZERO_ALPHA, ZERO_ALPHA, GL_DISCARD_NV, GL_DISCARD_NV, GL_DISCARD_NV);
    SetStage(1, GL_RGB, DIFFUSE, STAGE_CONSTANT, ZERO_RGB, ZERO_RGB, GL_SPARE0_NV, GL_DISCARD_NV, GL_DISCARD_NV, false, LIGHT);
    SetSpecularStage(1, dotProduct, dotProduct, false);
    SetStage(2, GL_RGB, DIFFUSE, FALLOFF, STAGE_CONSTANT, ONE_RGB, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, false, AMBIENT);
    SetSpecularStage(2, SPECULAR, SPECULAR, false);
    SetStage(3, GL_RGB, DIFFUSE, {GL_TEXTURE1_ARB, GL_UNSIGNED_IDENTITY_NV, GL_RGB}, ZERO_RGB, ZERO_RGB, GL_SPARE0_NV, GL_DISCARD_NV, GL_DISCARD_NV);
    SetSpecularStage(3, SPECULAR, SPECULAR, false);
    SetSpecularStage(4, SPECULAR, SPECULAR, true);
    SetSpecularStage(5, SPECULAR, FALLOFF, true);
    SetSpecularStage(6, SPECULAR, {GL_TEXTURE0_ARB, GL_UNSIGNED_IDENTITY_NV, GL_ALPHA}, true);
    SetStage(7, GL_RGB, DIFFUSE, ONE_RGB, SPECULAR, STAGE_CONSTANT, GL_DISCARD_NV, GL_DISCARD_NV, GL_SPARE0_NV, false, SPECULAR_COLOUR);
    SetStage(7, GL_ALPHA, ZERO_ALPHA, ZERO_ALPHA, ZERO_ALPHA, ZERO_ALPHA, GL_DISCARD_NV, GL_DISCARD_NV, GL_DISCARD_NV);
    // The final combiner: A x B + (1 - A) x C + D = spare 0, alpha 1.
    for (GLenum variable : {GL_VARIABLE_A_NV, GL_VARIABLE_B_NV, GL_VARIABLE_C_NV, GL_VARIABLE_E_NV, GL_VARIABLE_F_NV})
        glFinalCombinerInputNV(variable, GL_ZERO, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_D_NV, GL_SPARE0_NV, GL_UNSIGNED_IDENTITY_NV, GL_RGB);
    glFinalCombinerInputNV(GL_VARIABLE_G_NV, GL_ZERO, GL_UNSIGNED_INVERT_NV, GL_ALPHA);
}

// --- The frame

// 720p when the console's video settings offer it, else 640 x 480.
SDL_Point PickVideoSize()
{
    int count = 0;
    SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(SDL_GetPrimaryDisplay(), &count);
    SDL_Point size{640, 480};
    for (int mode = 0; mode < count; mode++) {
        if (modes[mode]->w == 1280 && modes[mode]->h == 720)
            size = SDL_Point{1280, 720};
    }
    SDL_free(modes);
    return size;
}

bool IsQuit(const SDL_Event &event)
{
    if (event.type == SDL_EVENT_QUIT)
        return true;
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK)
        return true;
    return event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE;
}

// Draws mesh placed by model under view, its colours on unit 1, the light and the eye given to the program in the
// mesh's own space.
void DrawLit(const Mesh &mesh, const Matrix4 &view, const Matrix4 &model, Vector3 light, Vector3 eye, GLuint colours)
{
    Matrix4 toObject = xodk::math::Invert(model);
    Vector3 localLight = xodk::math::TransformPoint(toObject, light);
    Vector3 localEye = xodk::math::TransformPoint(toObject, eye);
    glProgramEnvParameter4fARB(GL_VERTEX_PROGRAM_ARB, 0, localLight.x, localLight.y, localLight.z, 1.0f);
    glProgramEnvParameter4fARB(GL_VERTEX_PROGRAM_ARB, 1, localEye.x, localEye.y, localEye.z, 1.0f);
    glLoadMatrixf((view * model).Data());
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, colours);
    glActiveTexture(GL_TEXTURE0);
    DrawMesh(mesh);
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::printf("gl_per_pixel_lighting: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    // 16-bit colour (dithered) with 24-bit depth and stencil, which Z-cull works on (16-bit depth turns it off).
    const SDL_GLAttr attributes[6] = {SDL_GL_RED_SIZE, SDL_GL_GREEN_SIZE, SDL_GL_BLUE_SIZE, SDL_GL_ALPHA_SIZE, SDL_GL_DEPTH_SIZE, SDL_GL_STENCIL_SIZE};
    const int bits[6] = {5, 6, 5, 0, 24, 8};
    for (int attribute = 0; attribute < 6; attribute++)
        SDL_GL_SetAttribute(attributes[attribute], bits[attribute]);
    SDL_Point size = PickVideoSize();
    SDL_Window *window = SDL_CreateWindow("GL Per-Pixel Lighting", size.x, size.y, SDL_WINDOW_OPENGL);
    SDL_GLContext context = window != nullptr ? SDL_GL_CreateContext(window) : nullptr;
    if (context == nullptr) {
        std::printf("gl_per_pixel_lighting: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(1);
    const GLuint textures[4] = {MakeNormalMap(), MakeColours(0.8f, 0.45f, 0.3f), MakeColours(0.55f, 0.62f, 0.75f), MakeNormalizationCubeMap()};
    const Mesh meshes[2] = {MakeTorus(), MakeFloor()};
    GLuint program = LoadProgram();
    gl::FrameStatistics *statistics = gl::CreateFrameStatistics({.reportSeconds = 1.0f, .name = "gl_per_pixel_lighting"});

    // The state stays for the whole title: unit 0 the normal map, 1 the colours, 2 the normalization cube map.
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textures[0]);
    glEnable(GL_TEXTURE_2D);
    glActiveTexture(GL_TEXTURE1);
    glEnable(GL_TEXTURE_2D);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_CUBE_MAP, textures[3]);
    glEnable(GL_TEXTURE_CUBE_MAP);
    glActiveTexture(GL_TEXTURE0);
    SetUpCombiners();
    glEnable(GL_REGISTER_COMBINERS_NV);
    glEnable(GL_VERTEX_PROGRAM_ARB);
    constexpr float RANGE = 7.0f;
    glProgramEnvParameter4fARB(GL_VERTEX_PROGRAM_ARB, 2, 1.0f / (RANGE * RANGE), 1.0f, 0.5f, 0.0f);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glClearColor(0.02f, 0.02f, 0.04f, 1.0f);
    glMatrixMode(GL_PROJECTION);
    double aspect = static_cast<double>(size.x) / size.y;
    glFrustum(-0.5 * aspect, 0.5 * aspect, -0.5, 0.5, 1.0, 30.0);
    glMatrixMode(GL_MODELVIEW);

    Uint64 start = SDL_GetTicksNS();
    bool running = true;
    while (running) {
        gl::BeginFrame(statistics);
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (IsQuit(event))
                running = false;
        }
        float time = static_cast<float>(SDL_GetTicksNS() - start) / 1e9f;
        Vector3 eye{0.0f, 2.2f, 5.5f};
        Vector3 light{2.4f * std::cos(time * 0.8f), 0.4f + 0.6f * std::sin(time * 0.5f), 2.4f * std::sin(time * 0.8f)};
        Matrix4 view = xodk::math::MakeLookAt(eye, Vector3{0.0f, -0.4f, 0.0f}, Vector3{0.0f, 1.0f, 0.0f});
        Matrix4 spin = xodk::math::MakeRotationY(time * 0.5f) * xodk::math::MakeRotationX(1.1f + 0.25f * std::sin(time * 0.4f));

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        // The torus first: it hides part of the floor, whose pixels Z-cull then skips.
        gl::BeginPass(statistics, "torus");
        DrawLit(meshes[0], view, spin, light, eye, textures[2]);
        gl::EndPass(statistics);
        gl::BeginPass(statistics, "floor");
        DrawLit(meshes[1], view, xodk::math::MakeIdentity(), light, eye, textures[1]);
        gl::EndPass(statistics);
        if (gl::EndFrame(statistics)) {
            GLenum error = glGetError();
            if (error != GL_NO_ERROR)
                std::printf("gl_per_pixel_lighting: GL error 0x%04X\n", error);
        }
        SDL_GL_SwapWindow(window);
    }
    gl::DestroyFrameStatistics(statistics);
    glDeleteProgramsARB(1, &program);
    glDeleteTextures(4, textures);
    for (const Mesh &mesh : meshes)
        glDeleteBuffers(1, &mesh.buffer);
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
