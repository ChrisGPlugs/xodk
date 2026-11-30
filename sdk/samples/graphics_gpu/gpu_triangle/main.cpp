// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2017 espes
// SPDX-FileCopyrightText: 2017 Matt Borgerson
// SPDX-FileCopyrightText: 2017-2025 Stefan Schmidt
// SPDX-FileCopyrightText: 2018-2019 Lucas Eriksson
// SPDX-FileCopyrightText: 2019 Jannik Vogel
// SPDX-FileCopyrightText: 2026 XODK contributors

// Triangle: the GPU at its lowest level. A vertex program and a pixel shader, assembled from text when the title starts
// (xodk::graphics::shader), draw a background of two triangles and a colour triangle from a vertex array in contiguous
// memory, one frame per vertical blank, with the frame count and rate in the text overlay.

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <xodk.hpp>
#include <thread>

using namespace xodk::graphics;
using Clock = std::chrono::steady_clock;

namespace {

struct [[gnu::packed]] ColoredVertex {
    float position[3];
    float color[3];
};

constexpr ColoredVertex VERTICES[] = {
    // The background: two triangles, dark blue at the bottom fading to black at the top.
    {{-1.0f, -1.0f, 1.0f}, {0.1f, 0.1f, 0.6f}},
    {{-1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}},
    {{1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}},
    {{-1.0f, -1.0f, 1.0f}, {0.1f, 0.1f, 0.6f}},
    {{1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}},
    {{1.0f, -1.0f, 1.0f}, {0.1f, 0.1f, 0.6f}},
    // The triangle: red, green and blue corners.
    {{-1.0f, -1.0f, 1.0f}, {1.0f, 0.0f, 0.0f}},
    {{0.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 0.0f}},
    {{1.0f, -1.0f, 1.0f}, {0.0f, 0.0f, 1.0f}},
};

constexpr uint32_t VERTEX_COUNT = sizeof(VERTICES) / sizeof(VERTICES[0]);

// The vertices are already in clip space (x and y -1 to 1, w 1), so the program passes them on; the viewport transform
// the assembler appends maps them onto the screen.
constexpr const char *VERTEX_PROGRAM = R"(vs.1.1
mov oPos, v0    ; position
mov oD0, v3     ; diffuse colour
)";

// Each pixel takes the colour interpolated between the corners.
constexpr const char *PIXEL_SHADER = R"(ps.1.1
mov r0, v0
)";

// Assembles the shaders and binds them; false (with the reason printed) when one does not assemble.
bool LoadShaders(shader::VertexProgram &program, shader::PixelSetup &pixels)
{
    if (program.Assemble(VERTEX_PROGRAM) != shader::AssembleResult::SUCCESS) {
        std::printf("gpu_triangle: vertex program: %s\n", program.GetDiagnostic().message);
        return false;
    }
    if (pixels.Assemble(PIXEL_SHADER) != shader::AssembleResult::SUCCESS) {
        std::printf("gpu_triangle: pixel shader: %s\n", pixels.GetDiagnostic().message);
        return false;
    }
    if (!program.Load())
        return false;
    program.Bind();
    pixels.Bind();
    return true;
}

// Points attribute at vertices' component offset (in floats), three floats each.
void SetAttribute(gpu::VertexAttribute attribute, const ColoredVertex *vertices, uint32_t floatOffset)
{
    uint32_t physicalAddress = gpu::PhysicalAddressOf(reinterpret_cast<const float *>(vertices) + floatOffset);
    gpu::PushBuffer push = gpu::BeginPush();
    push.SetVertexArrayFormat(attribute, gpu::VertexFormat::FLOAT, 3, sizeof(ColoredVertex)).SetVertexArrayOffset(attribute, physicalAddress);
    gpu::EndPush(push);
}

// Every vertex attribute off (no components), before the ones the draw uses are set.
void ClearAttributes()
{
    gpu::PushBuffer push = gpu::BeginPush();
    for (uint32_t attribute = 0; attribute < 16; attribute++)
        push.SetVertexArrayFormat(static_cast<gpu::VertexAttribute>(attribute), gpu::VertexFormat::FLOAT, 0, 0);
    gpu::EndPush(push);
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
    int width = static_cast<int>(gpu::GetFramebufferWidth());
    int height = static_cast<int>(gpu::GetFramebufferHeight());

    static shader::VertexProgram program;
    static shader::PixelSetup pixels;
    if (!LoadShaders(program, pixels)) {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        return 1;
    }
    std::printf("gpu_triangle: shaders assembled (%u vertex program slots)\n", program.GetSlotCount());
    // The GPU reads the vertices from contiguous memory.
    auto *vertices = static_cast<ColoredVertex *>(gpu::AllocateMemory(sizeof(VERTICES)));
    memcpy(vertices, VERTICES, sizeof(VERTICES));

    Clock::time_point lastSecond = Clock::now();
    int framesThisSecond = 0;
    int framesTotal = 0;
    int framesPerSecond = 0;
    for (;;) {
        gpu::WaitForVerticalBlank();
        gpu::RewindPushBuffer();
        gpu::TargetBackBuffer();
        gpu::ClearDepthStencil(0, 0, width, height);
        gpu::Fill(0, 0, width, height, 0x00000000);
        gpu::ClearOverlay();
        WaitUntilIdle();

        ClearAttributes();
        SetAttribute(gpu::VertexAttribute::POSITION, vertices, 0);
        SetAttribute(gpu::VertexAttribute::DIFFUSE, vertices, 3);
        gpu::DrawArrays(gpu::Primitive::TRIANGLES, 0, VERTEX_COUNT);

        gpu::PrintOverlay("Triangle Demo\n");
        gpu::PrintOverlay("Frames: %d\n", framesTotal);
        if (framesPerSecond > 0)
            gpu::PrintOverlay("FPS: %d", framesPerSecond);
        gpu::DrawOverlay();
        WaitUntilIdle();
        while (!gpu::FinishFrame()) {
            // Both back buffers are still queued; the next vertical blank frees one.
        }

        framesThisSecond++;
        framesTotal++;
        Clock::time_point now = Clock::now();
        if (now - lastSecond > std::chrono::seconds(1)) {
            framesPerSecond = framesThisSecond;
            framesThisSecond = 0;
            lastSecond = now;
        }
    }
}
