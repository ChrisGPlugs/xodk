// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Pictures on the GPU: a frame's Y, Cb and Cr planes are three linear Y8 textures, and a quad samples them in texture
// stages 0-2 while the register combiners convert them to RGB with BT.601's matrix. The renderer has three sets of
// textures. The decoder writes its pictures straight into them as it decodes (PictureStorageProvider); a frame of the
// title's own is copied into one. A set is reused once the GPU has drawn from it (a fence), the one used longest ago
// first, never the one the decoder still holds a picture in.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <xodk/graphics/shader.hpp>
#include <xodk/media/video.hpp>

#include "media/video/video_decoder.h"

namespace xodk::media::video {

// A rectangle of the picture in pixels of its Y plane (fractions allowed).
struct PictureArea {
    float x;
    float y;
    float width;
    float height;
};

// The register combiner setup that converts the three planes (texture stages 0-2: Y, Cb, Cr) to RGB, as Draw uses it
// (and the colour probe of tests/video_playback, stage by stage).
void MakeYCbCrConversion(graphics::shader::PixelSetup &setup);

class PictureRenderer final : public PictureStorageProvider {
public:
    PictureRenderer() = default;
    PictureRenderer(const PictureRenderer &) = delete;
    PictureRenderer &operator=(const PictureRenderer &) = delete;
    ~PictureRenderer();

    // A set of textures for the decoder to write a picture into (PictureStorageProvider).
    [[nodiscard]] bool ProvideStorage(uint32_t lumaWidth, uint32_t lumaRows, int heldIdentifier, PictureStorage *storage) override;

    // Makes frame the picture Draw draws: the set storageIdentifier names when the decoder wrote it there (from
    // ProvideStorage), otherwise its planes copied into a set, waiting for the GPU to be done with it; false when there
    // is no GPU memory for them (or the shaders could not be made).
    [[nodiscard]] bool Upload(const Frame &frame, int storageIdentifier);

    // Draws source of the last uploaded picture onto target of the current render target (targetWidth x targetHeight
    // pixels), in a push buffer block of its own.
    void Draw(const PictureArea &source, const Rectangle &target, uint32_t targetWidth, uint32_t targetHeight);

    // Waits until the GPU is done with the textures and frees them.
    void Free();

private:
    // A picture's three planes in GPU memory, their pitches (multiples of 64 bytes), the picture's size,
    // the fence after the last draw that read them, and when the set was last given out or drawn.
    struct TextureSet {
        std::array<uint8_t *, 3> planes{};
        std::array<uint32_t, 3> pitches{};
        std::array<size_t, 3> capacities{};
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t fence = 0;
        uint32_t lastUse = 0;
    };

    [[nodiscard]] bool MakeShaders();
    // The set used longest ago other than the two named (-1 for none), once the GPU is done with it.
    [[nodiscard]] int TakeSet(int excluded, int alsoExcluded);
    // Makes plane planeIndex of set at least pitch x rows bytes; false without GPU memory.
    [[nodiscard]] bool ReservePlane(TextureSet &set, uint32_t planeIndex, uint32_t pitch, uint32_t rows);

    std::array<TextureSet, 3> sets;
    int lastUploaded = -1;
    // The set the decoder was given last and the one it held then: neither may be copied into.
    int lastProvided = -1;
    int lastHeld = -1;
    uint32_t useCount = 0;
    graphics::shader::VertexProgram program;
    graphics::shader::PixelSetup conversion;
    bool shadersMade = false;
};

// The renderer of a video, which DrawFrame and DrawFrameToTexture draw with (player.cpp).
[[nodiscard]] PictureRenderer &GetRenderer(Video &video);

}  // namespace xodk::media::video
