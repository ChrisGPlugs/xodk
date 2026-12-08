// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// texture_compressor: pictures (PNG, JPEG, BMP, TGA) into DDS files of DXT blocks with their mipmap levels, on the build
// machine, for titles to load with image::LoadDDS and gl::UploadCompressedImage (<xodk/graphics/image.hpp>). It is the
// image module's own compressor (src/graphics/image) built for this machine, in its best mode. xodk.mk runs it for
// XODK_TEXTURES.
//
//     texture_compressor [options] PICTURE OUTPUT.dds
//     texture_compressor [options] --cube-map +X -X +Y -Y +Z -Z OUTPUT.dds
//
//     --format auto|dxt1|dxt1a|dxt3|dxt5   auto (the default): DXT1 for opaque pictures, DXT1 with one-bit alpha (dxt1a)
//                                          for pictures whose pixels are opaque or fully transparent, else DXT5
//     --no-mipmaps                         the picture alone, without its smaller levels
//     --fast                               the compressor's fast mode
//     --any-size                           allow sides that are not powers of two (the GPU takes compressed textures
//                                          with power-of-two sides only)

#include "graphics/image/image_private.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#include <stb_image.h>

using namespace xodk::graphics;

namespace {

constexpr size_t CUBE_MAP_FACES = 6;
constexpr int BYTES_PER_PIXEL = 4;

// What the command line asks for.
struct Options {
    std::string format = "auto";
    image::Mipmaps mipmaps = image::Mipmaps::ALL;
    image::CompressionQuality quality = image::CompressionQuality::BEST;
    bool anySize = false;
    bool cubeMap = false;
    std::vector<std::string> pictures;
    std::string output;
};

struct DecodedPixelsFreer {
    void operator()(stbi_uc *pixels) const
    {
        stbi_image_free(pixels);
    }
};

void PrintUsage()
{
    std::fprintf(stderr, "usage: texture_compressor [options] PICTURE OUTPUT.dds\n"
                         "       texture_compressor [options] --cube-map +X -X +Y -Y +Z -Z OUTPUT.dds\n"
                         "Compresses PNG, JPEG, BMP or TGA pictures into a DDS file of DXT blocks with their mipmap levels.\n"
                         "  --format auto|dxt1|dxt1a|dxt3|dxt5  auto: DXT1, DXT1 with one-bit alpha or DXT5, by the picture's alpha\n"
                         "  --no-mipmaps                        the picture alone, without its smaller levels\n"
                         "  --fast                              the compressor's fast mode\n"
                         "  --any-size                          allow sides that are not powers of two\n");
}

// The options, or false (with the reason printed) when the command line is not one.
bool ReadOptions(int argc, char **argv, Options *options)
{
    std::vector<std::string> files;
    for (int index = 1; index < argc; index++) {
        std::string_view argument = argv[index];
        if (argument == "--format" && index + 1 < argc) {
            options->format = argv[++index];
        } else if (argument == "--no-mipmaps") {
            options->mipmaps = image::Mipmaps::NONE;
        } else if (argument == "--fast") {
            options->quality = image::CompressionQuality::FAST;
        } else if (argument == "--any-size") {
            options->anySize = true;
        } else if (argument == "--cube-map") {
            options->cubeMap = true;
        } else if (argument == "--help" || argument == "-h") {
            return false;
        } else if (argument.starts_with("--")) {
            std::fprintf(stderr, "texture_compressor: unknown option %s\n", argv[index]);
            return false;
        } else {
            files.emplace_back(argument);
        }
    }
    size_t pictureCount = options->cubeMap ? CUBE_MAP_FACES : 1;
    if (files.size() != pictureCount + 1)
        return false;
    options->output = files.back();
    files.pop_back();
    options->pictures = std::move(files);
    return true;
}

// The picture at path as A8R8G8B8 pixels, or false with the reason printed.
bool LoadPicture(const std::string &path, image::Image *picture)
{
    int width = 0;
    int height = 0;
    int channels = 0;
    std::unique_ptr<stbi_uc, DecodedPixelsFreer> rgba(stbi_load(path.c_str(), &width, &height, &channels, BYTES_PER_PIXEL));
    if (rgba == nullptr) {
        std::fprintf(stderr, "texture_compressor: %s: %s\n", path.c_str(), stbi_failure_reason());
        return false;
    }
    picture->width = static_cast<uint32_t>(width);
    picture->height = static_cast<uint32_t>(height);
    picture->pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
    for (size_t pixel = 0; pixel < picture->pixels.size(); pixel++) {
        const stbi_uc *texel = rgba.get() + pixel * BYTES_PER_PIXEL;
        picture->pixels[pixel] = static_cast<uint32_t>(texel[3]) << 24 | static_cast<uint32_t>(texel[0]) << 16 | static_cast<uint32_t>(texel[1]) << 8
                                 | texel[2];
    }
    return true;
}

// The format the options name, or auto's choice for the pictures; false for a name that is not one.
bool ChooseFormat(const Options &options, const std::vector<image::Image> &pictures, image::CompressedFormat *format)
{
    if (options.format == "dxt1") {
        *format = image::CompressedFormat::DXT1;
    } else if (options.format == "dxt1a") {
        *format = image::CompressedFormat::DXT1_WITH_ALPHA;
    } else if (options.format == "dxt3") {
        *format = image::CompressedFormat::DXT3;
    } else if (options.format == "dxt5") {
        *format = image::CompressedFormat::DXT5;
    } else if (options.format == "auto") {
        *format = image::CompressedFormat::DXT1;
        for (const image::Image &picture : pictures)
            *format = std::max(*format, image::ChooseCompressedFormat(picture));
    } else {
        std::fprintf(stderr, "texture_compressor: unknown format %s (auto, dxt1, dxt1a, dxt3 or dxt5)\n", options.format.c_str());
        return false;
    }
    return true;
}


}  // namespace

int main(int argc, char **argv)
{
    Options options;
    if (!ReadOptions(argc, argv, &options)) {
        PrintUsage();
        return 2;
    }
    std::vector<image::Image> pictures(options.pictures.size());
    for (size_t index = 0; index < pictures.size(); index++) {
        if (!LoadPicture(options.pictures[index], &pictures[index]))
            return 1;
        const image::Image &picture = pictures[index];
        if (!options.anySize && (!std::has_single_bit(picture.width) || !std::has_single_bit(picture.height))) {
            std::fprintf(stderr,
                         "texture_compressor: %s is %u x %u: the GPU takes compressed textures with power-of-two sides only "
                         "(resize it, or pass --any-size)\n",
                         options.pictures[index].c_str(), picture.width, picture.height);
            return 1;
        }
    }
    image::CompressedFormat format = image::CompressedFormat::DXT1;
    if (!ChooseFormat(options, pictures, &format))
        return 2;
    image::CompressedImage compressed;
    bool done = options.cubeMap
                    ? image::CompressCubeMap(std::span<const image::Image, CUBE_MAP_FACES>(pictures.data(), CUBE_MAP_FACES), format, options.mipmaps,
                                             options.quality, &compressed)
                    : image::Compress(pictures[0], format, options.mipmaps, options.quality, &compressed);
    if (!done) {
        std::fprintf(stderr, "texture_compressor: %s\n",
                     options.cubeMap ? "a cube map's six pictures must be square and of one size" : "the picture is empty");
        return 1;
    }
    if (!image::SaveDDS(compressed, options.output.c_str())) {
        std::fprintf(stderr, "texture_compressor: cannot write %s\n", options.output.c_str());
        return 1;
    }
    std::printf("%s: %u x %u%s, %s, %u level%s, %zu KB\n", options.output.c_str(), compressed.width, compressed.height, options.cubeMap ? " cube map" : "",
                image::DescribeCompressedFormat(format), compressed.levelCount, compressed.levelCount == 1 ? "" : "s", (compressed.blocks.size() + 1023) / 1024);
    return 0;
}
