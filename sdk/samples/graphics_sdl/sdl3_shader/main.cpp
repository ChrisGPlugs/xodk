// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL3 with xodk::graphics::shader: SDL's renderer draws a scene into a render target texture; the title flushes the
// renderer (SDL_FlushRenderer) and draws that texture itself as a waving flag, a vs.1.1 vertex program moving the
// vertices and a ps.1.1 pixel shader toning the troughs sepia; then SDL draws text over it, as if nothing had happened.
// The texture's GPU address, pitch and format come from the properties the NV2A renderer publishes (docs/shaders.md).
// At frame 60 it checks the result and prints PASS or FAIL lines to the debug output ("sdl3_shader: PASS ...").

#include <SDL3/SDL.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <xodk.hpp>
#include <vector>

using namespace xodk::graphics;
using namespace xodk::math;

namespace {

constexpr int SCREEN_WIDTH = 640;
constexpr int SCREEN_HEIGHT = 480;
constexpr int SCENE_SIZE = 256;
constexpr uint32_t CHECK_FRAME = 60;

// The flag: GRID x GRID quads of two triangles over -1..1, texture coordinates 0..1.
constexpr int GRID = 24;

struct [[gnu::packed]] FlagVertex {
    float position[3];
    float textureCoordinates[2];
};

// A triangle wave runs along the flag (z = amplitude * (4 |frac(x frequency + time) - 1/2| - 1)), the flag goes to clip
// space, and the wave's height (0 in a trough, 1 on a crest) goes out as the colour the pixel shader blends by. Linear
// textures take texel coordinates: 0..1 times the texture's size.
constexpr const char *VERTEX_PROGRAM = R"(vs.1.1
; constant modelViewProjection c0 4
; constant wave c4          ; frequency, time, amplitude, 1/2
; constant textureSize c5
def c6, 1, 4, 0, 0
mad r0.x, v0.x, c4.x, c4.y
frc r0.y, r0.x
add r0.y, r0.y, -c4.w
max r0.y, r0.y, -r0.y
mad r0.y, r0.y, c6.y, -c6.x
mov r1, v0
mul r1.z, r0.y, c4.z
m4x4 oPos, r1, c0
mad oD0, r0.y, c4.w, c4.w
mul oT0.xy, v9, c5
)";

// The scene in colour on the crests, sepia in the troughs.
constexpr const char *PIXEL_SHADER = R"(ps.1.1
def c0, 0.30, 0.59, 0.11, 0    ; luminance
def c1, 1.0, 0.8, 0.55, 1      ; sepia
tex t0
dp3 r1, t0, c0
mul r1.rgb, r1, c1
lrp r0.rgb, v0, t0, r1
+mov r0.a, t0
)";

constexpr SDL_Color BACKGROUND = {16, 24, 48, 255};
constexpr SDL_Color MARKER = {255, 0, 255, 255};

int failures = 0;

void Report(bool passed, const char *check)
{
    if (!passed)
        failures++;
    std::printf("sdl3_shader: %s %s\n", passed ? "PASS" : "FAIL", check);
}

// What the title needs of SDL's texture to draw it with the GPU.
struct GpuTexture {
    uint32_t address;
    uint32_t pitch;
    gpu::TextureFormat format;
    float width;
    float height;
};

std::vector<FlagVertex> MakeFlag()
{
    std::vector<FlagVertex> vertices;
    auto corner = [&](int column, int row) {
        float u = static_cast<float>(column) / GRID;
        float v = static_cast<float>(row) / GRID;
        vertices.push_back(FlagVertex{{u * 2.0f - 1.0f, 1.0f - v * 2.0f, 0.0f}, {u, v}});
    };
    for (int row = 0; row < GRID; row++) {
        for (int column = 0; column < GRID; column++) {
            corner(column, row);
            corner(column + 1, row);
            corner(column + 1, row + 1);
            corner(column, row);
            corner(column + 1, row + 1);
            corner(column, row + 1);
        }
    }
    return vertices;
}

// The scene SDL draws into its render target: bars sliding with the frame count, and a caption.
void DrawScene(SDL_Renderer *renderer, SDL_Texture *scene, uint32_t frame)
{
    SDL_SetRenderTarget(renderer, scene);
    SDL_SetRenderDrawColor(renderer, 30, 30, 30, 255);
    SDL_RenderClear(renderer);
    for (int bar = 0; bar < 6; bar++) {
        SDL_SetRenderDrawColor(renderer, static_cast<Uint8>(255 - bar * 40), static_cast<Uint8>(bar * 45), static_cast<Uint8>(80 + bar * 30), 255);
        float x = std::fmod(static_cast<float>(frame * 2 + bar * 50), static_cast<float>(SCENE_SIZE + 40)) - 40.0f;
        SDL_FRect rectangle = {x, static_cast<float>(16 + bar * 36), 40.0f, 28.0f};
        SDL_RenderFillRect(renderer, &rectangle);
    }
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    SDL_RenderDebugText(renderer, 64.0f, 236.0f, "SDL SCENE");
    SDL_SetRenderTarget(renderer, nullptr);
}

// The flag, drawn with the GPU straight after SDL's commands (SDL_FlushRenderer before this).
void DrawFlag(const shader::VertexProgram &program, const shader::PixelSetup &pixels, const GpuTexture &texture, const FlagVertex *vertices,
              uint32_t vertexCount, float time)
{
    gpu::SetViewport(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0.0f, 1.0f);
    gpu::PushBuffer push = gpu::BeginPush();
    push.SetDepthTestEnabled(false).SetCullFaceEnabled(false).SetBlendEnabled(false);
    push.SetTextureOffset(0, texture.address)
        .SetTextureFormat(0, 2, false, gpu::BorderSource::COLOR, 2, texture.format, 1, 0, 0, 0)
        .SetTexturePitch(0, texture.pitch)
        .SetTextureImageRectangle(0, static_cast<uint32_t>(texture.width), static_cast<uint32_t>(texture.height))
        .SetTextureAddress(0, gpu::TextureAddress::CLAMP_TO_EDGE, false, gpu::TextureAddress::CLAMP_TO_EDGE, false,
                           gpu::TextureAddress::CLAMP_TO_EDGE, false, false)
        .SetTextureControl0(0, true, 0, 0xFFF)
        .SetTextureFilter(0, 0, gpu::ConvolutionKernel::GAUSSIAN_3, gpu::TextureFilter::LINEAR, gpu::TextureFilter::LINEAR, false, false, false, false);
    for (uint32_t attribute = 0; attribute < 16; attribute++)
        push.SetVertexArrayFormat(static_cast<gpu::VertexAttribute>(attribute), gpu::VertexFormat::FLOAT, 0, 0);
    push.SetVertexArrayFormat(gpu::VertexAttribute::POSITION, gpu::VertexFormat::FLOAT, 3, sizeof(FlagVertex))
        .SetVertexArrayOffset(gpu::VertexAttribute::POSITION, gpu::PhysicalAddressOf(&vertices->position))
        .SetVertexArrayFormat(gpu::VertexAttribute::TEXTURE0, gpu::VertexFormat::FLOAT, 2, sizeof(FlagVertex))
        .SetVertexArrayOffset(gpu::VertexAttribute::TEXTURE0, gpu::PhysicalAddressOf(&vertices->textureCoordinates));
    gpu::EndPush(push);

    program.Bind();
    pixels.Bind();
    Matrix4 modelViewProjection = MakePerspective(std::numbers::pi_v<float> / 3.0f, static_cast<float>(SCREEN_WIDTH) / SCREEN_HEIGHT, 0.5f, 100.0f)
                                  * MakeTranslation({0.0f, 0.0f, -2.6f}) * MakeRotationX(-0.35f) * MakeRotationY(0.25f);
    const float wave[4] = {1.25f, time, 0.18f, 0.5f};
    const float textureSize[4] = {texture.width, texture.height, 0.0f, 0.0f};
    bool set = program.SetConstantMatrix("modelViewProjection", modelViewProjection.Data()) && program.SetConstant("wave", wave)
               && program.SetConstant("textureSize", textureSize);
    if (!set)
        std::printf("sdl3_shader: a constant name is missing from the vertex program\n");
    gpu::DrawArrays(gpu::Primitive::TRIANGLES, 0, vertexCount);
}

// The texture's GPU handles from the renderer's properties; false when it publishes none.
bool FindGpuTexture(SDL_Texture *texture, GpuTexture *found)
{
    SDL_PropertiesID properties = SDL_GetTextureProperties(texture);
    found->address = static_cast<uint32_t>(SDL_GetNumberProperty(properties, "XODK.texture.gpu_address", 0));
    found->pitch = static_cast<uint32_t>(SDL_GetNumberProperty(properties, "XODK.texture.gpu_pitch", 0));
    found->format = static_cast<gpu::TextureFormat>(SDL_GetNumberProperty(properties, "XODK.texture.gpu_format", 0));
    SDL_GetTextureSize(texture, &found->width, &found->height);
    return found->address != 0 && found->pitch != 0 && SDL_GetPointerProperty(properties, "XODK.texture.gpu_memory", nullptr) != nullptr;
}

// The back buffer's pixel at (x, y), read through SDL.
SDL_Color ReadPixel(SDL_Renderer *renderer, int x, int y)
{
    SDL_Rect area = {x, y, 1, 1};
    SDL_Color color = {0, 0, 0, 0};
    SDL_Surface *surface = SDL_RenderReadPixels(renderer, &area);
    if (surface != nullptr) {
        SDL_ReadSurfacePixel(surface, 0, 0, &color.r, &color.g, &color.b, &color.a);
        SDL_DestroySurface(surface);
    }
    return color;
}

bool SameColor(SDL_Color a, SDL_Color b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

// After drawing frame CHECK_FRAME: the flag covers the middle of the screen, and SDL's own drawing after it is right.
void CheckFrame(SDL_Renderer *renderer)
{
    SDL_Color middle = ReadPixel(renderer, SCREEN_WIDTH / 2, SCREEN_HEIGHT / 2);
    Report(!SameColor(middle, BACKGROUND), "the flag covers the middle of the screen");
    SDL_Color marker = ReadPixel(renderer, SCREEN_WIDTH - 24, SCREEN_HEIGHT - 24);
    Report(SameColor(marker, MARKER), "SDL draws its own colours again after the shader");
    std::printf("sdl3_shader: middle %02X%02X%02X, marker %02X%02X%02X; %d failed\n", middle.r, middle.g, middle.b, marker.r, marker.g, marker.b, failures);
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("sdl3_shader: SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("SDL3 and shaders", SCREEN_WIDTH, SCREEN_HEIGHT, 0, &window, &renderer)) {
        std::printf("sdl3_shader: SDL_CreateWindowAndRenderer: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    SDL_Texture *scene = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, SCENE_SIZE, SCENE_SIZE);
    GpuTexture texture = {};
    bool published = scene != nullptr && FindGpuTexture(scene, &texture);
    Report(SDL_GetPointerProperty(SDL_GetRendererProperties(renderer), "XODK.renderer.gpu_state_owner", nullptr) != nullptr,
           "the renderer publishes its GPU state owner");
    Report(published && texture.pitch >= SCENE_SIZE * 4 && texture.format == gpu::TextureFormat::A8R8G8B8, "the render target publishes its GPU handles");

    static shader::VertexProgram program;
    static shader::PixelSetup pixels;
    bool assembled = program.Assemble(VERTEX_PROGRAM) == shader::AssembleResult::SUCCESS && pixels.Assemble(PIXEL_SHADER) == shader::AssembleResult::SUCCESS;
    if (!assembled)
        std::printf("sdl3_shader: %s %s\n", program.GetDiagnostic().message, pixels.GetDiagnostic().message);
    Report(assembled && program.Load(), "the shaders assemble and load");

    std::vector<FlagVertex> flag = MakeFlag();
    auto *vertices = static_cast<FlagVertex *>(gpu::AllocateMemory(flag.size() * sizeof(FlagVertex)));
    if (!published || !assembled || vertices == nullptr) {
        SDL_Quit();
        return 1;
    }
    memcpy(vertices, flag.data(), flag.size() * sizeof(FlagVertex));

    bool running = true;
    for (uint32_t frame = 0; running; frame++) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT)
                running = false;
        }
        DrawScene(renderer, scene, frame);
        SDL_SetRenderDrawColor(renderer, BACKGROUND.r, BACKGROUND.g, BACKGROUND.b, 255);
        SDL_RenderClear(renderer);
        // SDL's commands so far reach the GPU first; the title's own methods follow them.
        SDL_FlushRenderer(renderer);
        DrawFlag(program, pixels, texture, vertices, static_cast<uint32_t>(flag.size()), static_cast<float>(frame) / 90.0f);

        SDL_SetRenderDrawColor(renderer, MARKER.r, MARKER.g, MARKER.b, 255);
        SDL_FRect marker = {SCREEN_WIDTH - 32.0f, SCREEN_HEIGHT - 32.0f, 16.0f, 16.0f};
        SDL_RenderFillRect(renderer, &marker);
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        SDL_RenderDebugText(renderer, 40.0f, 32.0f, "SDL scene -> vertex program + combiners -> SDL text");
        char line[64];
        std::snprintf(line, sizeof(line), "frame %u", frame);
        SDL_RenderDebugText(renderer, 40.0f, 48.0f, line);
        if (frame == CHECK_FRAME)
            CheckFrame(renderer);
        SDL_RenderPresent(renderer);
    }
    SDL_DestroyTexture(scene);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
