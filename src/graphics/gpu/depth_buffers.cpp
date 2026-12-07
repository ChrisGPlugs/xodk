// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Render targets' depth-stencil buffers (<xodk/graphics/gpu.hpp>, AllocateDepthBuffer) in the GPU's spare tiles. The 3D
// engine's early depth rejection (Z-cull) works on a depth buffer only while the buffer lies in a depth tile: on a 1.6
// sixteen full-screen layers drawn front to back took 6.3 ms in the tiled window depth buffer and 71 ms in an untiled
// one, the same as back to front (tests/gl_depth_culling, 2026-12-06). A tile with compression tags also stores its
// depth compressed (less bandwidth, and the fast clear of depth with stencil); the tags left after the window's depth
// buffer (DriverState::depthTagsEnd) are shared out in non-overlapping ranges. A 24-bit buffer without tags left still
// gets a tile (it is culled uncompressed); a 16-bit one only with tags, as nothing culls 16-bit depth (the OpenGL engine
// turns depth culling off for it: it rejects pixels of equal depth). The culling itself is on from the start
// (start_and_stop.cpp), and the hardware keeps it right across clears, depth function and mask changes, polygon offset,
// stencil and render target switches (the same test checks each).
//
// Changing a tile while the GPU draws is not safe, so both giving out and taking back a tile wait for the GPU to go idle
// first: render targets are made and freed between scenes, not every frame.

#include "graphics/gpu/driver.h"

#include <array>
#include <xodk/debug/output.hpp>
#include <mutex>

namespace xodk::graphics::gpu {

namespace {

// How long freeing a tiled depth buffer waits for its fence.
constexpr uint32_t FENCE_TIMEOUT_MILLISECONDS = 2000;

// A spare tile's depth buffer (its address, 0 when the tile is free) and its compression tags (count 0: none).
struct TiledBuffer {
    uintptr_t address = 0;
    uint32_t firstTag = 0;
    uint32_t tagCount = 0;
};

// The spare tiles, and the lock over them.
std::array<TiledBuffer, TILE_COUNT - FIRST_DEPTH_BUFFER_TILE> tiledBuffers{};
std::mutex tilesLock;

// The tile holding the buffer at address, or -1.
int TileOf(uintptr_t address)
{
    for (size_t slot = 0; slot < tiledBuffers.size(); slot++) {
        if (tiledBuffers[slot].address == address)
            return static_cast<int>(slot) + FIRST_DEPTH_BUFFER_TILE;
    }
    return -1;
}

// The first tag of a free range of count tags after the window's, or COMPRESSION_TAGS when there is none.
uint32_t FindTags(uint32_t count)
{
    uint32_t candidate = driver.depthTagsEnd;
    bool moved = true;
    while (moved) {
        moved = false;
        for (const TiledBuffer &buffer : tiledBuffers) {
            bool overlaps = buffer.tagCount != 0 && candidate < buffer.firstTag + buffer.tagCount && buffer.firstTag < candidate + count;
            if (overlaps) {
                candidate = buffer.firstTag + buffer.tagCount;
                moved = true;
            }
        }
    }
    return candidate + count <= COMPRESSION_TAGS ? candidate : COMPRESSION_TAGS;
}

}  // namespace

DepthBufferMemory AllocateDepthBuffer(uint32_t depthFormat, uint32_t width, uint32_t height)
{
    bool depth16 = depthFormat == NV097_SET_SURFACE_FORMAT_ZETA_Z16;
    uint32_t lineBytes = width * (depth16 ? 2 : 4);
    SurfaceLayout layout = LayoutFor(lineBytes);
    // Memory a tile would not take, freed once the lock is let go (freeing looks for a tile under it).
    void *refused = nullptr;
    if (layout.tiled && height > 0) {
        std::lock_guard guard(tilesLock);
        int tile = TileOf(0);
        uint32_t bytes = TileAligned(layout.pitch * height);
        uint32_t tagCount = CompressionTagsFor(bytes);
        uint32_t firstTag = FindTags(tagCount);
        bool compressed = firstTag < COMPRESSION_TAGS;
        void *memory = tile >= 0 && (compressed || !depth16) ? AllocateMemory(bytes, TILE_ALIGNMENT) : nullptr;
        if (memory != nullptr) {
            uint32_t flags = TILE_DEPTH | (compressed ? TILE_COMPRESSED | (depth16 ? 0 : TILE_DEPTH_32_BITS) : 0);
            WaitForIdle();
            if (AssignTile(tile, PhysicalAddressOf(memory), bytes, layout.pitch, compressed ? firstTag : 0, 0, flags)) {
                tiledBuffers[static_cast<size_t>(tile - FIRST_DEPTH_BUFFER_TILE)] =
                    TiledBuffer{reinterpret_cast<uintptr_t>(memory), firstTag, compressed ? tagCount : 0};
                return DepthBufferMemory{memory, layout.pitch, !depth16};
            }
            ReleaseTile(tile, false);
            refused = memory;
        }
    }
    FreeMemory(refused);
    uint32_t pitch = (lineBytes + 0x3F) & ~0x3Fu;
    void *memory = AllocateMemory(size_t{pitch} * height, 128);
    if (memory == nullptr)
        return DepthBufferMemory{};
    return DepthBufferMemory{memory, pitch, false};
}

bool ReleaseDepthBufferTile(const void *memory, uint32_t fence)
{
    std::lock_guard guard(tilesLock);
    int tile = TileOf(reinterpret_cast<uintptr_t>(memory));
    if (tile < 0)
        return false;
    if (fence != 0 && !WaitForFence(fence, FENCE_TIMEOUT_MILLISECONDS))
        debug::output::Print("GPU: a depth buffer's fence did not pass; its tile is released anyway\n");
    WaitForIdle();
    ReleaseTile(tile, false);
    tiledBuffers[static_cast<size_t>(tile - FIRST_DEPTH_BUFFER_TILE)] = TiledBuffer{};
    return true;
}

void ForgetDepthBufferTiles()
{
    std::lock_guard guard(tilesLock);
    tiledBuffers.fill(TiledBuffer{});
}

}  // namespace xodk::graphics::gpu
