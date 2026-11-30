// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2018-2025 Stefan Schmidt
// SPDX-FileCopyrightText: 2018 Matt Borgerson
// SPDX-FileCopyrightText: 2018-2019 Lucas Eriksson
// SPDX-FileCopyrightText: 2019-2020 Jannik Vogel
// SPDX-FileCopyrightText: 2026 XODK contributors

// GPU Mesh: a textured, lit 3D "XODK" (verts.h, made by gen_text_mesh.py) tumbling about its X and Y axes at speeds that
// drift towards new random targets every three seconds. A vertex program in NV_vertex_program text lights it per
// vertex and a ps.1.1 pixel shader textures it (xodk::graphics::shader); the matrices come from xodk::math; the frame
// count and rate are in the text overlay. For its first ten seconds the logo holds a fixed pose (gl_mesh holds the same
// one), so that captures of the two samples compare.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <xodk.hpp>
#include <random>
#include <thread>

using namespace xodk::graphics;
using namespace xodk::math;
using Clock = std::chrono::steady_clock;

namespace {

struct [[gnu::packed]] Vertex {
    float position[3];
    float normal[3];
    float textureCoordinates[2];
};

#include "texture.h"
#include "verts.h"

// Per-vertex lighting of one point light in world space: diffuse, ambient and a specular highlight (its power through
// LIT), clamped to 0..1 and times the light's colour; the position goes out in clip space.
constexpr const char *VERTEX_PROGRAM = R"(!!VP1.1
# constant model c0 4
# constant view c4 4
# constant projection c8 4
# constant cameraPosition c12
# constant lightPosition c13
# constant lightColor c14
# constant ambient c15
# const c[16] = 0 2 64 1
# The world position (model times the vertex) in R0, the view position in R1, the clip position out.
MUL R0, v[OPOS].y, c[1];
MAD R0, v[OPOS].x, c[0], R0;
MAD R0, v[OPOS].z, c[2], R0;
ADD R0, R0, c[3];
MUL R1, R0.y, c[5];
MAD R1, R0.x, c[4], R1;
MAD R1, R0.z, c[6], R1;
MAD R1, R0.w, c[7], R1;
MUL R2, R1.y, c[9];
MAD R2, R1.x, c[8], R2;
MAD R2, R1.z, c[10], R2;
MAD o[HPOS], R1.w, c[11], R2;
# The normal in world space, normalised: N in R2.
MUL R2.xyz, v[NRML].y, c[1];
MAD R2.xyz, v[NRML].x, c[0], R2;
MAD R2.xyz, v[NRML].z, c[2], R2;
DP3 R2.w, R2, R2;
RSQ R2.w, R2.w;
MUL R2.xyz, R2, R2.w;
# The directions to the light (L, R3) and to the camera (V, R4).
ADD R3.xyz, c[13], -R0;
DP3 R3.w, R3, R3;
RSQ R3.w, R3.w;
MUL R3.xyz, R3, R3.w;
ADD R4.xyz, c[12], -R0;
DP3 R4.w, R4, R4;
RSQ R4.w, R4.w;
MUL R4.xyz, R4, R4.w;
# Diffuse max(N.L, 0); the reflection of the light 2 (N.L) N - L, and specular max(V.R, 0) to the power 64.
DP3 R5.x, R2, R3;
MUL R6.xyz, R2, R5.x;
MAD R6.xyz, R6, c[16].y, -R3;
DP3 R6.w, R4, R6;
MAX R7.xy, R6.w, c[16].x;
MOV R7.w, c[16].z;
LIT R7.z, R7;
MAX R5.x, R5.x, c[16].x;
# Ambient + diffuse + specular, clamped to 0..1, times the light's colour.
ADD R5.x, R5.x, c[15].x;
ADD R5.x, R5.x, R7.z;
MIN R5.x, R5.x, c[16].w;
MAX R5.x, R5.x, c[16].x;
MUL o[COL0], R5.x, c[14];
MOV o[TEX0], v[TEX0];
END
)";

// The texture times the lit colour.
constexpr const char *PIXEL_SHADER = R"(ps.1.1
tex t0
mul r0, t0, v0
)";

// The camera, the light and the ambient level; the vertex program's constants after the three matrices.
constexpr Vector4 CAMERA_POSITION = {0, 0, 165, 1};
constexpr Vector4 LIGHT_POSITION = {60, 120, 200, 1};  // above, to the right and in front, towards the camera
constexpr Vector4 LIGHT_COLOR = {1, 1, 1, 1};
constexpr float AMBIENT_LIGHT = 0.4f;

constexpr uint32_t BACKGROUND = 0xFF303848;  // a dark slate blue

// A copy of data in memory the GPU reads.
template <typename Data>
void *CopyForGpu(const Data &data)
{
    void *copy = gpu::AllocateMemory(sizeof(data));
    memcpy(copy, &data, sizeof(data));
    return copy;
}

// Assembles the shaders and binds them; false (with the reason printed) when one does not assemble.
bool LoadShaders(shader::VertexProgram &program, shader::PixelSetup &pixels)
{
    if (program.Assemble(VERTEX_PROGRAM) != shader::AssembleResult::SUCCESS) {
        std::printf("gpu_mesh: vertex program: %s\n", program.GetDiagnostic().message);
        return false;
    }
    if (pixels.Assemble(PIXEL_SHADER) != shader::AssembleResult::SUCCESS) {
        std::printf("gpu_mesh: pixel shader: %s\n", pixels.GetDiagnostic().message);
        return false;
    }
    if (!program.Load())
        return false;
    program.Bind();
    pixels.Bind();
    return true;
}

// Texture stage 0 samples the logo's texture (linear A8R8G8B8, clamped); stages 1-3 are off.
void SetTextureStages(const void *texture)
{
    // Format: DMA object B, colour border, 2D, linear A8R8G8B8, one mipmap level.
    constexpr uint32_t FORMAT = 0x0001122A;
    // Filters: Gaussian 3 convolution, 2D convolution minification, convolution magnification.
    constexpr uint32_t FILTERED = 0x04074000;
    constexpr uint32_t UNUSED_FILTER = 0x02022000;
    constexpr uint32_t ALL_LEVELS = 0xFFF;
    gpu::PushBuffer push = gpu::BeginPush();
    push.Method(NV097_SET_TEXTURE_OFFSET, {gpu::PhysicalAddressOf(texture), FORMAT})
        .SetTexturePitch(0, texture_pitch)
        .SetTextureImageRectangle(0, texture_width, texture_height)
        .SetTextureAddress(0, gpu::TextureAddress::CLAMP_TO_EDGE, false, gpu::TextureAddress::CLAMP_TO_EDGE, false,
                           gpu::TextureAddress::CLAMP_TO_EDGE, false, false)
        .SetTextureControl0(0, true, 0, ALL_LEVELS)
        .Method(NV097_SET_TEXTURE_FILTER, FILTERED);
    for (uint32_t stage = 1; stage < gpu::TEXTURE_STAGES; stage++) {
        push.SetTextureControl0(stage, false, 0, ALL_LEVELS)
            .SetTextureAddress(stage, gpu::TextureAddress::CLAMP_TO_EDGE, false, gpu::TextureAddress::CLAMP_TO_EDGE, false,
                               gpu::TextureAddress::CLAMP_TO_EDGE, false, false)
            .Method(NV097_SET_TEXTURE_FILTER + stage * 64, UNUSED_FILTER);
    }
    gpu::EndPush(push);
}

// The vertex program's constants by name: the matrices (the program multiplies by their columns, so their floats go as
// they are), the camera, the light and the ambient level.
void SetConstants(const shader::VertexProgram &program, const Matrix4 &model, const Matrix4 &view, const Matrix4 &projection)
{
    constexpr Vector4 AMBIENT = {AMBIENT_LIGHT, 0, 0, 0};
    bool set = program.SetConstant("model", model.Data(), 4) && program.SetConstant("view", view.Data(), 4)
               && program.SetConstant("projection", projection.Data(), 4) && program.SetConstant("cameraPosition", &CAMERA_POSITION.x)
               && program.SetConstant("lightPosition", &LIGHT_POSITION.x) && program.SetConstant("lightColor", &LIGHT_COLOR.x)
               && program.SetConstant("ambient", &AMBIENT.x);
    if (!set)
        std::printf("gpu_mesh: a constant name is missing from the vertex program\n");
}

// Position (3 floats), normal (3) and texture coordinates (2) from the vertices; every other attribute off.
void SetVertexArrays(const Vertex *vertices)
{
    gpu::PushBuffer push = gpu::BeginPush();
    push.Header(NV097_SET_VERTEX_DATA_ARRAY_FORMAT, 16);
    for (int attribute = 0; attribute < 16; attribute++)
        push.Word(NV097_SET_VERTEX_DATA_ARRAY_FORMAT_TYPE_F);
    push.SetVertexArrayFormat(gpu::VertexAttribute::POSITION, gpu::VertexFormat::FLOAT, 3, sizeof(Vertex))
        .SetVertexArrayOffset(gpu::VertexAttribute::POSITION, gpu::PhysicalAddressOf(&vertices->position))
        .SetVertexArrayFormat(gpu::VertexAttribute::NORMAL, gpu::VertexFormat::FLOAT, 3, sizeof(Vertex))
        .SetVertexArrayOffset(gpu::VertexAttribute::NORMAL, gpu::PhysicalAddressOf(&vertices->normal))
        .SetVertexArrayFormat(gpu::VertexAttribute::TEXTURE0, gpu::VertexFormat::FLOAT, 2, sizeof(Vertex))
        .SetVertexArrayOffset(gpu::VertexAttribute::TEXTURE0, gpu::PhysicalAddressOf(&vertices->textureCoordinates));
    gpu::EndPush(push);
}

// The pose (rotations about X and Y, in radians) the logo holds for the first seconds.
constexpr float FIXED_POSE[2] = {0.35f, 0.6f};
constexpr auto POSE_HOLD = std::chrono::seconds(10);

std::minstd_rand randomNumbers(static_cast<std::minstd_rand::result_type>(Clock::now().time_since_epoch().count()));

// A random spin speed in radians a second, 0.3 to 1.2 either way.
float RandomSpinSpeed()
{
    float speed = std::uniform_real_distribution<float>(0.3f, 1.2f)(randomNumbers);
    return std::bernoulli_distribution(0.5)(randomNumbers) ? speed : -speed;
}

float SecondsBetween(Clock::time_point earlier, Clock::time_point later)
{
    return std::chrono::duration<float>(later - earlier).count();
}

void WaitUntilIdle()
{
    while (gpu::IsBusy()) {
        // Waits for the GPU to finish the frame's methods.
    }
}

}  // namespace

int main()
{
    if (!video::SetMode(640, 480, 32, video::DEFAULT_REFRESH_HZ))
        return 1;
    gpu::InitializeResult started = gpu::Initialize();
    if (started != gpu::InitializeResult::SUCCESS) {
        xodk::debug::screen::Print("GPU: %s\n", gpu::DescribeInitializeResult(started));
        std::this_thread::sleep_for(std::chrono::seconds(2));
        return 1;
    }
    gpu::ShowFrontBuffer();
    auto width = static_cast<float>(gpu::GetFramebufferWidth());
    auto height = static_cast<float>(gpu::GetFramebufferHeight());

    static shader::VertexProgram program;
    static shader::PixelSetup pixels;
    if (!LoadShaders(program, pixels)) {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        return 1;
    }
    std::printf("gpu_mesh: shaders assembled (%u vertex program slots)\n", program.GetSlotCount());
    const void *texture = CopyForGpu(texture_rgba);
    const auto *gpuVertices = static_cast<const Vertex *>(CopyForGpu(vertices));
    // Two 16-bit indices to a word.
    constexpr uint32_t INDEX_COUNT = sizeof(indices) / sizeof(indices[0]) * 2;

    // The camera looks down -Z from CAMERA_POSITION; the projection's depth runs 0 (near) to 1 (far), and the viewport
    // transform after the program maps it onto the framebuffer and the depth buffer (gpu::SetViewport's, as Initialize
    // set it).
    Matrix4 view = MakeTranslation({-CAMERA_POSITION.x, -CAMERA_POSITION.y, -CAMERA_POSITION.z});
    float aspect = width / height;
    Matrix4 projection = MakeFrustum(-aspect, aspect, -1, 1, 1, 10000);

    Clock::time_point now = Clock::now();
    Clock::time_point previousFrame = now;
    Clock::time_point lastSpinChange = now;
    Clock::time_point lastSecond = now;
    float spinSpeed[2] = {RandomSpinSpeed(), RandomSpinSpeed()};
    float spinTarget[2] = {spinSpeed[0], spinSpeed[1]};
    float angle[2] = {FIXED_POSE[0], FIXED_POSE[1]};
    Clock::time_point poseRelease = now + POSE_HOLD;
    int framesThisSecond = 0;
    int framesTotal = 0;
    int framesPerSecond = 0;
    for (;;) {
        gpu::WaitForVerticalBlank();
        gpu::RewindPushBuffer();
        gpu::TargetBackBuffer();
        gpu::ClearDepthStencil(0, 0, static_cast<int>(width), static_cast<int>(height));
        gpu::Fill(0, 0, static_cast<int>(width), static_cast<int>(height), BACKGROUND);
        gpu::ClearOverlay();

        // The spin speeds ease towards new random targets every three seconds.
        float elapsed = SecondsBetween(previousFrame, now);
        previousFrame = now;
        if (now - lastSpinChange > std::chrono::seconds(3)) {
            spinTarget[0] = RandomSpinSpeed();
            spinTarget[1] = RandomSpinSpeed();
            lastSpinChange = now;
        }
        bool poseHeld = now < poseRelease;
        for (int axis = 0; axis < 2; axis++) {
            spinSpeed[axis] += (spinTarget[axis] - spinSpeed[axis]) * std::min(elapsed * 0.8f, 1.0f);
            if (poseHeld)
                angle[axis] = FIXED_POSE[axis];
            else
                angle[axis] = std::fmod(angle[axis] + spinSpeed[axis] * elapsed, 2.0f * std::numbers::pi_v<float>);
        }
        Matrix4 model = MakeRotationX(angle[0]) * MakeRotationY(angle[1]);
        WaitUntilIdle();

        SetTextureStages(texture);
        SetConstants(program, model, view, projection);
        SetVertexArrays(gpuVertices);
        gpu::DrawElements16(gpu::Primitive::TRIANGLES, reinterpret_cast<const uint16_t *>(indices), INDEX_COUNT);

        gpu::PrintOverlay("Mesh Demo\n");
        gpu::PrintOverlay("Frames: %d\n", framesTotal);
        if (framesPerSecond > 0)
            gpu::PrintOverlay("FPS: %d\n", framesPerSecond);
        if (poseHeld)
            gpu::PrintOverlay("Fixed pose");
        gpu::DrawOverlay();
        WaitUntilIdle();
        while (!gpu::FinishFrame()) {
            // Both back buffers are still queued; the next vertical blank frees one.
        }

        framesThisSecond++;
        framesTotal++;
        now = Clock::now();
        if (now - lastSecond > std::chrono::seconds(1)) {
            framesPerSecond = framesThisSecond;
            framesThisSecond = 0;
            lastSecond = now;
        }
    }
}
