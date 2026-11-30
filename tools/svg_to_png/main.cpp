// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// svg_to_png: draws an SVG file at a size into a PNG file (RGBA, not premultiplied), as SDL_image's IMG_LoadSizedSVG_IO
// draws it: nanosvg at 96 DPI in pixels, scaled to fit width x height, the image's size rounded up. XODK Dash's logo
// is drawn this way at both screen sizes (make dash_logo), so the dash shows it without SDL_image.
//
//     svg_to_png INPUT.svg WIDTH HEIGHT OUTPUT.png

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

// SDL_image's copies of nanosvg name SDL's calling convention and isnan; on the host they are the plain ones.
#define SDLCALL
using std::isnan;
#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

int main(int argumentCount, char **arguments)
{
    if (argumentCount != 5) {
        std::fprintf(stderr, "usage: svg_to_png INPUT.svg WIDTH HEIGHT OUTPUT.png\n");
        return 2;
    }
    std::ifstream input(arguments[1], std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (text.empty()) {
        std::fprintf(stderr, "svg_to_png: cannot read %s\n", arguments[1]);
        return 1;
    }
    NSVGimage *image = nsvgParse(text.data(), "px", 96.0f);
    if (image == nullptr || image->width <= 0.0f || image->height <= 0.0f) {
        std::fprintf(stderr, "svg_to_png: %s is not an SVG image nanosvg reads\n", arguments[1]);
        return 1;
    }
    float scale = std::min(static_cast<float>(std::atoi(arguments[2])) / image->width, static_cast<float>(std::atoi(arguments[3])) / image->height);
    int width = static_cast<int>(std::ceil(image->width * scale));
    int height = static_cast<int>(std::ceil(image->height * scale));
    std::vector<unsigned char> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    NSVGrasterizer *rasterizer = nsvgCreateRasterizer();
    nsvgRasterize(rasterizer, image, 0.0f, 0.0f, scale, pixels.data(), width, height, width * 4);
    nsvgDeleteRasterizer(rasterizer);
    nsvgDelete(image);
    if (stbi_write_png(arguments[4], width, height, 4, pixels.data(), width * 4) == 0) {
        std::fprintf(stderr, "svg_to_png: cannot write %s\n", arguments[4]);
        return 1;
    }
    return 0;
}
