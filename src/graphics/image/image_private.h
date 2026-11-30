// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What the image loading's C API shares with its C++ one (src/graphics/image/image_loading.cpp).

#pragma once

#include <cstdint>
#include <xodk/graphics/image.hpp>

namespace xodk::graphics::image {

// CreateTexture on pixels that are not in an Image (the C API's).
[[nodiscard]] void *CreateTextureFromPixels(uint32_t width, uint32_t height, const uint32_t *pixels, TextureLayout layout);

}  // namespace xodk::graphics::image
