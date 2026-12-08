// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The OpenGL texture tests on the native context API: every internal format the hardware has, uploaded from the pixel
// formats and types that keep it a copy and from ones that are converted; textures whose sides are not powers of two
// and rectangle textures; glTexSubImage into a swizzled texture; mipmap generation; the wrap modes and filters; the
// texture environment's modes and GL_COMBINE functions on two units; palettes; glCopyTexImage2D and glGetTexImage; cube
// maps and 3D textures; DXT1, DXT3 and DXT5 blocks, their GPU memory, and S3TC compression on upload from
// glTexImage2D's pixels; DDS files (quadrants.dds, which the build makes from quadrants.png through XODK_TEXTURES) and
// compressed cube maps through gl::UploadCompressedImage and its C twin; textures deleted giving their GPU memory back
// (gpu::GetMemoryStatistics and the system's free memory return to where they were once a fence has passed); non-square
// mipmapped textures given level by level (DXT5 blocks read back and given again, RGBA levels); the errors of bad
// arguments; and running out of memory (textures until GPU memory and the C heap are gone, then a texture, a list and a
// buffer: GL_OUT_OF_MEMORY each, and the context draws on once they are freed). Each check draws textured quads into
// the back buffer, reads the pixels back with glReadPixels and prints "gl_textures: PASS ..." or "gl_textures: FAIL
// ..." to the debug output; the title then keeps showing the last scene. While the checks run the display shows the
// status screen (tests/common/test_status.hpp) in place of the GPU's frames; the frames drawn afterwards carry the
// status's name, counts and verdict at the top.

#include <GL/gl.h>
#include <GL/glext.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <xodk.h>
#include <xodk.hpp>
#include <vector>

#include "test_status.hpp"

namespace status = tests::status;
using namespace xodk::graphics;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;

int passed = 0;
int failed = 0;

void Report(bool ok, const char *check, const char *detail = "")
{
    if (ok)
        passed++;
    else
        failed++;
    status::Report(ok ? status::Verdict::PASS : status::Verdict::FAIL, "gl_textures: %s %s (%s)\n", ok ? "PASS" : "FAIL", check, detail);
}

// --- Drawing and reading back

struct Color {
    int red;
    int green;
    int blue;
    int alpha;
};

// The colour at GL window coordinates (x, y), once the GPU has drawn everything (glReadPixels waits for it).
Color PixelAt(int x, int y)
{
    uint8_t pixel[4] = {0, 0, 0, 0};
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    return Color{pixel[0], pixel[1], pixel[2], pixel[3]};
}

// Checks the pixel at (x, y) against red, green and blue within tolerance.
void CheckPixel(const char *check, int x, int y, int red, int green, int blue, int tolerance = 4)
{
    Color pixel = PixelAt(x, y);
    bool ok = std::abs(pixel.red - red) <= tolerance && std::abs(pixel.green - green) <= tolerance && std::abs(pixel.blue - blue) <= tolerance;
    char detail[96];
    std::snprintf(detail, sizeof(detail), "(%d, %d) is %d %d %d, expected %d %d %d", x, y, pixel.red, pixel.green, pixel.blue, red, green, blue);
    Report(ok, check, detail);
}

void CheckNoError(const char *check)
{
    GLenum error = glGetError();
    char detail[32];
    std::snprintf(detail, sizeof(detail), "glGetError 0x%04X", error);
    Report(error == GL_NO_ERROR, check, detail);
}

// GL's state for a test: a window projection (x 0 to 640, y 0 to 480 up), white vertices, no blending, texturing off on
// every unit, the default environment.
void ResetState()
{
    glViewport(0, 0, WIDTH, HEIGHT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, WIDTH, 0.0, HEIGHT, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    for (int unit = 3; unit >= 0; unit--) {
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
        glDisable(GL_TEXTURE_1D);
        glDisable(GL_TEXTURE_2D);
        glDisable(GL_TEXTURE_3D);
        glDisable(GL_TEXTURE_CUBE_MAP);
        glDisable(GL_TEXTURE_RECTANGLE_ARB);
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity();
        glMatrixMode(GL_MODELVIEW);
    }
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

// A quad from (x, y) to (x + size, y + size) with texture coordinates s0..s1, t0..t1 on unit 0 (and unit 1 alike).
void Quad(float x, float y, float size, float s0 = 0.0f, float t0 = 0.0f, float s1 = 1.0f, float t1 = 1.0f)
{
    glBegin(GL_QUADS);
    glMultiTexCoord2f(GL_TEXTURE1, s0, t0);
    glTexCoord2f(s0, t0);
    glVertex2f(x, y);
    glMultiTexCoord2f(GL_TEXTURE1, s1, t0);
    glTexCoord2f(s1, t0);
    glVertex2f(x + size, y);
    glMultiTexCoord2f(GL_TEXTURE1, s1, t1);
    glTexCoord2f(s1, t1);
    glVertex2f(x + size, y + size);
    glMultiTexCoord2f(GL_TEXTURE1, s0, t1);
    glTexCoord2f(s0, t1);
    glVertex2f(x, y + size);
    glEnd();
}

// A new texture object bound to target on the active unit with nearest filtering and clamping.
GLuint NewTexture(GLenum target)
{
    GLuint name = 0;
    glGenTextures(1, &name);
    glBindTexture(target, name);
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return name;
}

// The four quadrant colours of the test images (bottom left, bottom right, top left, top right), as RGBA bytes.
constexpr uint8_t QUADRANTS[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 128}, {0, 0, 255, 64}, {255, 255, 255, 0}};

// A size x size RGBA image of the four quadrants (rows bottom up).
std::vector<uint8_t> QuadrantImage(int size)
{
    std::vector<uint8_t> image(static_cast<size_t>(size) * size * 4);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int quadrant = (y >= size / 2 ? 2 : 0) + (x >= size / 2 ? 1 : 0);
            std::memcpy(&image[(static_cast<size_t>(y) * size + x) * 4], QUADRANTS[quadrant], 4);
        }
    }
    return image;
}

// Draws the bound 2D texture on a 64-pixel quad at (x, y) and checks its quadrants against expected (RGB per quadrant).
void CheckQuadrants(const char *check, float x, float y, const int (&expected)[4][3], int tolerance)
{
    Quad(x, y, 64.0f);
    const int offsets[4][2] = {{16, 16}, {48, 16}, {16, 48}, {48, 48}};
    for (int quadrant = 0; quadrant < 4; quadrant++) {
        char name[96];
        std::snprintf(name, sizeof(name), "%s quadrant %d", check, quadrant);
        CheckPixel(name, static_cast<int>(x) + offsets[quadrant][0], static_cast<int>(y) + offsets[quadrant][1], expected[quadrant][0],
                   expected[quadrant][1], expected[quadrant][2], tolerance);
    }
}

constexpr int RGB_EXPECTED[4][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}};

// --- Internal formats

// A 2D texture of internalFormat from the quadrant image converted to format and type by convert, drawn and checked.
template <typename Convert>
void CheckFormat(const char *check, GLint internalFormat, GLenum format, GLenum type, Convert convert, const int (&expected)[4][3], int tolerance,
                 float x, float y)
{
    std::vector<uint8_t> rgba = QuadrantImage(8);
    std::vector<uint8_t> pixels = convert(rgba);
    GLuint texture = NewTexture(GL_TEXTURE_2D);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, 8, 8, 0, format, type, pixels.data());
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    CheckQuadrants(check, x, y, expected, tolerance);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

std::vector<uint8_t> AsIs(const std::vector<uint8_t> &rgba)
{
    return rgba;
}

std::vector<uint8_t> AsBgra(const std::vector<uint8_t> &rgba)
{
    std::vector<uint8_t> pixels(rgba);
    for (size_t pixel = 0; pixel < pixels.size(); pixel += 4)
        std::swap(pixels[pixel], pixels[pixel + 2]);
    return pixels;
}

std::vector<uint8_t> AsRgb(const std::vector<uint8_t> &rgba)
{
    std::vector<uint8_t> pixels;
    for (size_t pixel = 0; pixel < rgba.size(); pixel += 4)
        pixels.insert(pixels.end(), rgba.begin() + static_cast<ptrdiff_t>(pixel), rgba.begin() + static_cast<ptrdiff_t>(pixel) + 3);
    return pixels;
}

std::vector<uint8_t> As565(const std::vector<uint8_t> &rgba)
{
    std::vector<uint8_t> pixels;
    for (size_t pixel = 0; pixel < rgba.size(); pixel += 4) {
        auto value = static_cast<uint16_t>(((rgba[pixel] >> 3) << 11) | ((rgba[pixel + 1] >> 2) << 5) | (rgba[pixel + 2] >> 3));
        pixels.push_back(static_cast<uint8_t>(value));
        pixels.push_back(static_cast<uint8_t>(value >> 8));
    }
    return pixels;
}

std::vector<uint8_t> AsFloats(const std::vector<uint8_t> &rgba)
{
    std::vector<uint8_t> pixels(rgba.size() * sizeof(float));
    for (size_t component = 0; component < rgba.size(); component++) {
        float value = static_cast<float>(rgba[component]) / 255.0f;
        std::memcpy(&pixels[component * sizeof(float)], &value, sizeof(value));
    }
    return pixels;
}

// One channel of each pixel (0 red ... 3 alpha).
template <int CHANNEL>
std::vector<uint8_t> Channel(const std::vector<uint8_t> &rgba)
{
    std::vector<uint8_t> pixels;
    for (size_t pixel = 0; pixel < rgba.size(); pixel += 4)
        pixels.push_back(rgba[pixel + CHANNEL]);
    return pixels;
}

std::vector<uint8_t> RedAndAlpha(const std::vector<uint8_t> &rgba)
{
    std::vector<uint8_t> pixels;
    for (size_t pixel = 0; pixel < rgba.size(); pixel += 4) {
        pixels.push_back(rgba[pixel]);
        pixels.push_back(rgba[pixel + 3]);
    }
    return pixels;
}

void TestFormats()
{
    ResetState();
    CheckFormat("GL_RGBA8 from RGBA bytes", GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, AsIs, RGB_EXPECTED, 3, 16, 400);
    CheckFormat("GL_RGBA8 from BGRA bytes", GL_RGBA8, GL_BGRA, GL_UNSIGNED_BYTE, AsBgra, RGB_EXPECTED, 3, 96, 400);
    CheckFormat("GL_RGB8 from RGB bytes", GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE, AsRgb, RGB_EXPECTED, 3, 176, 400);
    CheckFormat("GL_RGB5 from 5-6-5 shorts", GL_RGB5, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, As565, RGB_EXPECTED, 8, 256, 400);
    CheckFormat("GL_RGBA4 from RGBA bytes", GL_RGBA4, GL_RGBA, GL_UNSIGNED_BYTE, AsIs, RGB_EXPECTED, 18, 336, 400);
    CheckFormat("GL_RGB5_A1 from RGBA bytes", GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_BYTE, AsIs, RGB_EXPECTED, 9, 416, 400);
    CheckFormat("GL_RGBA from RGBA floats", GL_RGBA, GL_RGBA, GL_FLOAT, AsFloats, RGB_EXPECTED, 3, 496, 400);
    // Luminance and intensity take red: 255, 0, 0, 255 by quadrant.
    constexpr int RED_AS_GRAY[4][3] = {{255, 255, 255}, {0, 0, 0}, {0, 0, 0}, {255, 255, 255}};
    CheckFormat("GL_LUMINANCE8", GL_LUMINANCE8, GL_LUMINANCE, GL_UNSIGNED_BYTE, Channel<0>, RED_AS_GRAY, 3, 16, 320);
    CheckFormat("GL_INTENSITY8", GL_INTENSITY8, GL_LUMINANCE, GL_UNSIGNED_BYTE, Channel<0>, RED_AS_GRAY, 3, 96, 320);
    CheckFormat("GL_LUMINANCE8_ALPHA8", GL_LUMINANCE8_ALPHA8, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, RedAndAlpha, RED_AS_GRAY, 3, 176, 320);

    // Alpha shows through blending over black: alpha 255, 128, 64, 0 by quadrant (GL_REPLACE keeps the white colour).
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    constexpr int ALPHA_AS_GRAY[4][3] = {{255, 255, 255}, {128, 128, 128}, {64, 64, 64}, {0, 0, 0}};
    CheckFormat("GL_ALPHA8 (blended)", GL_ALPHA8, GL_ALPHA, GL_UNSIGNED_BYTE, Channel<3>, ALPHA_AS_GRAY, 4, 256, 320);
    constexpr int LUMINANCE_ALPHA[4][3] = {{255, 255, 255}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    CheckFormat("GL_LUMINANCE_ALPHA (blended)", GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, RedAndAlpha, LUMINANCE_ALPHA, 4, 336, 320);
    constexpr int RGBA_BLENDED[4][3] = {{255, 0, 0}, {0, 128, 0}, {0, 0, 64}, {0, 0, 0}};
    CheckFormat("GL_RGBA8 alpha (blended)", GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, AsIs, RGBA_BLENDED, 4, 416, 320);
    glDisable(GL_BLEND);
    CheckNoError("formats leave no error");
}

// --- Sizes that are not powers of two, rectangles, sub-images, mipmaps

void TestSizesAndUpdates()
{
    ResetState();
    // 6 x 6, kept linearly: GL's 0 to 1 coordinates still cover it.
    std::vector<uint8_t> image = QuadrantImage(6);
    GLuint npot = NewTexture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 6, 6, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    CheckQuadrants("6 x 6 texture", 16, 400, RGB_EXPECTED, 3);
    glDeleteTextures(1, &npot);

    // A rectangle texture of 10 x 10 texels at texel coordinates.
    image = QuadrantImage(10);
    glDisable(GL_TEXTURE_2D);
    GLuint rectangle = NewTexture(GL_TEXTURE_RECTANGLE_ARB);
    glTexImage2D(GL_TEXTURE_RECTANGLE_ARB, 0, GL_RGBA8, 10, 10, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    glEnable(GL_TEXTURE_RECTANGLE_ARB);
    Quad(96, 400, 64, 0, 0, 10, 10);
    CheckPixel("rectangle texture bottom left", 96 + 16, 400 + 16, 255, 0, 0);
    CheckPixel("rectangle texture top right", 96 + 48, 400 + 48, 255, 255, 255);
    glDisable(GL_TEXTURE_RECTANGLE_ARB);
    glDeleteTextures(1, &rectangle);

    // glTexSubImage2D into a swizzled 16 x 16 texture: a 4 x 4 yellow block at texels (8, 4).
    image = QuadrantImage(16);
    GLuint swizzled = NewTexture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    std::vector<uint8_t> yellow(4 * 4 * 4);
    for (size_t pixel = 0; pixel < yellow.size(); pixel += 4) {
        yellow[pixel] = 255;
        yellow[pixel + 1] = 255;
        yellow[pixel + 2] = 0;
        yellow[pixel + 3] = 255;
    }
    glTexSubImage2D(GL_TEXTURE_2D, 0, 8, 4, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, yellow.data());
    glEnable(GL_TEXTURE_2D);
    Quad(176, 400, 64);
    // Texel (8..11, 4..7) is pixels 32..47, 16..31 of the quad; the rest of the bottom right quadrant stays green.
    CheckPixel("glTexSubImage2D block", 176 + 40, 400 + 24, 255, 255, 0);
    CheckPixel("glTexSubImage2D leaves the rest", 176 + 56, 400 + 8, 0, 255, 0);
    CheckPixel("glTexSubImage2D leaves other quadrants", 176 + 8, 400 + 8, 255, 0, 0);

    // glGetTexImage reads the texture back with the block in it.
    std::vector<uint8_t> read(16 * 16 * 4, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, read.data());
    const uint8_t *texel = &read[(5 * 16 + 9) * 4];
    Report(texel[0] == 255 && texel[1] == 255 && texel[2] == 0, "glGetTexImage reads the sub-image back");
    glDeleteTextures(1, &swizzled);

    // Mipmaps from GL_GENERATE_MIPMAP: a 64 x 64 black and white checkerboard, drawn 8 pixels wide, averages to grey.
    std::vector<uint8_t> checkers(64 * 64 * 4);
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 64; x++) {
            uint8_t value = ((x ^ y) & 1) != 0 ? 255 : 0;
            uint8_t *pixel = &checkers[(static_cast<size_t>(y) * 64 + x) * 4];
            pixel[0] = pixel[1] = pixel[2] = value;
            pixel[3] = 255;
        }
    }
    GLuint mipmapped = NewTexture(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, checkers.data());
    GLint level3 = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 3, GL_TEXTURE_WIDTH, &level3);
    Report(level3 == 8, "GL_GENERATE_MIPMAP defines level 3 (8 x 8)");
    Quad(256, 400, 8);
    CheckPixel("mipmapped checkerboard averages to grey", 260, 404, 128, 128, 128, 24);
    // Each level uploaded by hand: level 0 red, level 1 green, level 2 blue (64 x 64, 32 x 32, 16 x 16; GL_TEXTURE_MAX_LEVEL
    // 2), minified to level 2. A base level starts on a 128-byte boundary only from 8 x 8 texels of 4 bytes up.
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_FALSE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 2);
    const uint8_t levelColors[3][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}};
    for (int level = 0; level < 3; level++) {
        int side = 64 >> level;
        std::vector<uint8_t> pixels(static_cast<size_t>(side) * side * 4);
        for (size_t pixel = 0; pixel < pixels.size(); pixel += 4)
            std::memcpy(&pixels[pixel], levelColors[level], 4);
        glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA8, side, side, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    Quad(336, 400, 64);
    CheckPixel("level 0 magnified", 336 + 32, 400 + 32, 255, 0, 0);
    Quad(416, 400, 4);
    CheckPixel("level 2 minified", 417, 401, 0, 0, 255, 8);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 1);
    Quad(436, 400, 64);
    CheckPixel("GL_TEXTURE_BASE_LEVEL 1", 436 + 32, 400 + 32, 0, 255, 0);
    glDeleteTextures(1, &mipmapped);
    CheckNoError("sizes and updates leave no error");
}

// --- Wrap modes and filters

void TestWrapAndFilter()
{
    ResetState();
    // 2 x 2: red, green / blue, white.
    const uint8_t texels[16] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
    GLuint texture = NewTexture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    struct Wrap {
        GLenum mode;
        const char *name;
        int expected[3];  // the texel at s = 1.25, t = 0.25
    };
    const Wrap wraps[] = {{GL_REPEAT, "GL_REPEAT", {255, 0, 0}},
                          {GL_MIRRORED_REPEAT, "GL_MIRRORED_REPEAT", {0, 255, 0}},
                          {GL_CLAMP_TO_EDGE, "GL_CLAMP_TO_EDGE", {0, 255, 0}},
                          {GL_CLAMP_TO_BORDER, "GL_CLAMP_TO_BORDER", {255, 0, 255}}};
    const GLfloat border[4] = {1.0f, 0.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    float x = 16;
    for (const Wrap &wrap : wraps) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, static_cast<GLint>(wrap.mode));
        // s from 0 to 2 across 64 pixels: pixel 40 is s = 1.25.
        Quad(x, 320, 64, 0.0f, 0.0f, 2.0f, 1.0f);
        char check[64];
        std::snprintf(check, sizeof(check), "%s at s = 1.25", wrap.name);
        CheckPixel(check, static_cast<int>(x) + 40, 320 + 16, wrap.expected[0], wrap.expected[1], wrap.expected[2], 6);
        x += 80;
    }
    // GL_LINEAR halfway between the four texels: their average.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    Quad(336, 320, 64);
    CheckPixel("GL_LINEAR blends the texels", 336 + 32, 320 + 32, 128, 128, 128, 12);
    CheckPixel("GL_LINEAR keeps a corner", 336 + 2, 320 + 2, 255, 0, 0, 24);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 8.0f);
    GLfloat anisotropy = 0.0f;
    glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, &anisotropy);
    Report(anisotropy == 8.0f, "GL_TEXTURE_MAX_ANISOTROPY_EXT 8 kept");
    Quad(416, 320, 64);
    CheckPixel("anisotropic filtering draws", 416 + 8, 320 + 8, 255, 0, 0, 24);
    glDeleteTextures(1, &texture);
    CheckNoError("wrap and filter leave no error");
}

// --- Texture environments

// A texture of one colour on the active unit.
GLuint SolidTexture(uint8_t red, uint8_t green, uint8_t blue, uint8_t alpha)
{
    const uint8_t texels[16] = {red, green, blue, alpha, red, green, blue, alpha, red, green, blue, alpha, red, green, blue, alpha};
    GLuint texture = NewTexture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glEnable(GL_TEXTURE_2D);
    return texture;
}

void TestEnvironments()
{
    ResetState();
    // Texture (200, 100, 50, 128) under the vertex colour (128, 255, 64).
    GLuint texture = SolidTexture(200, 100, 50, 128);
    glColor4ub(128, 255, 64, 255);
    struct Mode {
        GLenum mode;
        const char *name;
        int expected[3];
    };
    const GLfloat constant[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, constant);
    // GL 1.5 tables 3.22 and 3.23 for an RGBA texture.
    const Mode modes[] = {
        {GL_REPLACE, "GL_REPLACE", {200, 100, 50}},
        {GL_MODULATE, "GL_MODULATE", {100, 100, 13}},
        {GL_DECAL, "GL_DECAL", {164, 177, 57}},
        {GL_BLEND, "GL_BLEND", {28, 155, 101}},
        {GL_ADD, "GL_ADD", {255, 255, 114}},
    };
    float x = 16;
    for (const Mode &mode : modes) {
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, static_cast<GLint>(mode.mode));
        Quad(x, 240, 48);
        CheckPixel(mode.name, static_cast<int>(x) + 24, 240 + 24, mode.expected[0], mode.expected[1], mode.expected[2], 6);
        x += 64;
    }
    // GL_COMBINE: INTERPOLATE(texture, primary, constant alpha 0.25 -> via env colour alpha).
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE);
    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_SUBTRACT);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB, GL_TEXTURE);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB, GL_PRIMARY_COLOR);
    Quad(x, 240, 48);
    CheckPixel("GL_COMBINE GL_SUBTRACT", static_cast<int>(x) + 24, 240 + 24, 72, 0, 0, 6);
    x += 64;
    const GLfloat quarter[4] = {0.0f, 0.0f, 0.0f, 0.25f};
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, quarter);
    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_INTERPOLATE);
    glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE2_RGB, GL_CONSTANT);
    glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND2_RGB, GL_SRC_ALPHA);
    Quad(x, 240, 48);
    CheckPixel("GL_COMBINE GL_INTERPOLATE", static_cast<int>(x) + 24, 240 + 24, 146, 216, 60, 6);
    x += 64;
    // DOT3: (2 x 0.5 - 1, ...) . (...) with texture (255, 128, 128) and primary (255, 128, 128): 4 x 0.5 x 0.5 = 1.
    glDeleteTextures(1, &texture);
    texture = SolidTexture(255, 128, 128, 255);
    glColor4ub(255, 128, 128, 255);
    glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB, GL_DOT3_RGB);
    glTexEnvi(GL_TEXTURE_ENV, GL_OPERAND2_RGB, GL_SRC_COLOR);
    Quad(x, 240, 48);
    CheckPixel("GL_COMBINE GL_DOT3_RGB", static_cast<int>(x) + 24, 240 + 24, 255, 255, 255, 10);
    glDeleteTextures(1, &texture);

    // Two units: unit 0 replaces with red-ish, unit 1 modulates with a grey 50% texture.
    ResetState();
    glActiveTexture(GL_TEXTURE0);
    GLuint first = SolidTexture(255, 128, 0, 255);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glActiveTexture(GL_TEXTURE1);
    GLuint second = SolidTexture(128, 128, 128, 255);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    Quad(16, 160, 48);
    CheckPixel("two units: replace then modulate", 16 + 24, 160 + 24, 128, 64, 0, 6);
    GLint active = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    Report(active == GL_TEXTURE1, "GL_ACTIVE_TEXTURE is unit 1");
    GLint bound = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    Report(static_cast<GLuint>(bound) == second, "GL_TEXTURE_BINDING_2D of unit 1");
    glDisable(GL_TEXTURE_2D);
    glActiveTexture(GL_TEXTURE0);
    glDeleteTextures(1, &first);
    glDeleteTextures(1, &second);
    CheckNoError("environments leave no error");
}

// --- Palettes and copies

void TestPalettesAndCopies()
{
    ResetState();
    // An 8 x 8 paletted texture: indices 0 to 3 by quadrant into a palette of the quadrant colours.
    std::vector<uint8_t> indices(64);
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++)
            indices[static_cast<size_t>(y) * 8 + x] = static_cast<uint8_t>((y >= 4 ? 2 : 0) + (x >= 4 ? 1 : 0));
    }
    GLuint paletted = NewTexture(GL_TEXTURE_2D);
    std::vector<uint8_t> palette(256 * 4, 0);
    std::memcpy(palette.data(), QUADRANTS, sizeof(QUADRANTS));
    glColorTableEXT(GL_TEXTURE_2D, GL_RGBA8, 256, GL_RGBA, GL_UNSIGNED_BYTE, palette.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_COLOR_INDEX8_EXT, 8, 8, 0, GL_COLOR_INDEX, GL_UNSIGNED_BYTE, indices.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    CheckQuadrants("paletted texture", 16, 400, RGB_EXPECTED, 3);
    // A palette entry changed: quadrant 0 turns yellow.
    const uint8_t yellow[4] = {255, 255, 0, 255};
    glColorSubTableEXT(GL_TEXTURE_2D, 0, 1, GL_RGBA, GL_UNSIGNED_BYTE, yellow);
    Quad(96, 400, 64);
    CheckPixel("glColorSubTableEXT", 96 + 16, 400 + 16, 255, 255, 0);
    // The shared palette replaces the texture's while it is on.
    std::vector<uint8_t> shared(256 * 4, 0);
    shared[0] = 0;
    shared[1] = 255;
    shared[2] = 255;
    shared[3] = 255;
    glColorTableEXT(GL_SHARED_TEXTURE_PALETTE_EXT, GL_RGBA8, 256, GL_RGBA, GL_UNSIGNED_BYTE, shared.data());
    glEnable(GL_SHARED_TEXTURE_PALETTE_EXT);
    Quad(176, 400, 64);
    CheckPixel("shared palette", 176 + 16, 400 + 16, 0, 255, 255);
    glDisable(GL_SHARED_TEXTURE_PALETTE_EXT);
    glDeleteTextures(1, &paletted);

    // glCopyTexImage2D from a drawn rectangle: a 16 x 16 texture of the red quad and the blue one above it.
    ResetState();
    glDisable(GL_TEXTURE_2D);
    glColor3ub(255, 0, 0);
    glRectf(300, 100, 316, 108);
    glColor3ub(0, 0, 255);
    glRectf(300, 108, 316, 116);
    glColor3ub(255, 255, 255);
    GLuint copied = NewTexture(GL_TEXTURE_2D);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 300, 100, 16, 16, 0);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    Quad(400, 100, 64);
    CheckPixel("glCopyTexImage2D bottom", 400 + 32, 100 + 8, 255, 0, 0);
    CheckPixel("glCopyTexImage2D top", 400 + 32, 100 + 56, 0, 0, 255);
    // glCopyTexSubImage2D: the bottom half again from the blue rectangle.
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 300, 108, 16, 8);
    Quad(480, 100, 64);
    CheckPixel("glCopyTexSubImage2D", 480 + 32, 100 + 8, 0, 0, 255);
    glDeleteTextures(1, &copied);
    CheckNoError("palettes and copies leave no error");
}

// --- Cube maps and 3D textures

void TestCubeAnd3D()
{
    ResetState();
    const uint8_t faces[6][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 0, 255}, {0, 255, 255, 255}, {255, 0, 255, 255}};
    GLuint cube = NewTexture(GL_TEXTURE_CUBE_MAP);
    for (int face = 0; face < 6; face++) {
        std::vector<uint8_t> pixels(4 * 4 * 4);
        for (size_t pixel = 0; pixel < pixels.size(); pixel += 4)
            std::memcpy(&pixels[pixel], faces[face], 4);
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(face), 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    }
    glEnable(GL_TEXTURE_CUBE_MAP);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    // Each face by a direction along its axis.
    const float directions[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (int face = 0; face < 6; face++) {
        float x = 16.0f + static_cast<float>(face) * 64.0f;
        glTexCoord3fv(directions[face]);
        glBegin(GL_QUADS);
        glVertex2f(x, 300);
        glVertex2f(x + 48, 300);
        glVertex2f(x + 48, 348);
        glVertex2f(x, 348);
        glEnd();
        char check[48];
        std::snprintf(check, sizeof(check), "cube map face %d", face);
        CheckPixel(check, static_cast<int>(x) + 24, 324, faces[face][0], faces[face][1], faces[face][2]);
    }
    glDisable(GL_TEXTURE_CUBE_MAP);
    glDeleteTextures(1, &cube);

    // A 4 x 4 x 4 3D texture: slice z red, green, blue, white.
    const uint8_t slices[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 255, 255}};
    std::vector<uint8_t> volume(4 * 4 * 4 * 4);
    for (int z = 0; z < 4; z++) {
        for (int texel = 0; texel < 16; texel++)
            std::memcpy(&volume[(static_cast<size_t>(z) * 16 + texel) * 4], slices[z], 4);
    }
    GLuint volumeTexture = NewTexture(GL_TEXTURE_3D);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, 4, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, volume.data());
    glEnable(GL_TEXTURE_3D);
    for (int z = 0; z < 4; z++) {
        float x = 16.0f + static_cast<float>(z) * 64.0f;
        glTexCoord3f(0.5f, 0.5f, (static_cast<float>(z) + 0.5f) / 4.0f);
        glBegin(GL_QUADS);
        glVertex2f(x, 200);
        glVertex2f(x + 48, 200);
        glVertex2f(x + 48, 248);
        glVertex2f(x, 248);
        glEnd();
        char check[48];
        std::snprintf(check, sizeof(check), "3D texture slice %d", z);
        CheckPixel(check, static_cast<int>(x) + 24, 224, slices[z][0], slices[z][1], slices[z][2]);
    }
    glDisable(GL_TEXTURE_3D);
    glDeleteTextures(1, &volumeTexture);
    CheckNoError("cube and 3D textures leave no error");
}

// --- Cube maps, 2D and 3D textures sampled after their filters or levels change
//
// The GPU finds a cube map's faces from the level count it is told: each face is that many levels long. A cube map laid
// out for its mipmaps must be sampled with all of them counted, whatever its filter and GL_TEXTURE_MAX_LEVEL say, or the
// faces after the first are read from the wrong place (2026-11-27, gl_envmap: -Z showed +Z). Each check gives every face (and level)
// its own colour and reads each face back through a magnified quad (level 0, or the base level) and a minified one.

constexpr int CUBE_SIDE = 32;
constexpr int CUBE_LEVELS = 6;  // 32 x 32 down to 1 x 1
constexpr uint8_t CUBE_FACE_COLORS[6][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 0}, {0, 255, 255}, {255, 0, 255}};

// Which colour a level of a face has: level 0 the face's colour, the levels below it the colour at half brightness.
enum class LevelShade : uint8_t { FULL, HALF };

LevelShade ShadeOfLevel(int level)
{
    return level == 0 ? LevelShade::FULL : LevelShade::HALF;
}

int ShadedChannel(uint8_t channel, LevelShade shade)
{
    return shade == LevelShade::FULL ? channel : channel / 2;
}

// An image of one colour: side x side texels of a face's colour in shade.
std::vector<uint8_t> FaceLevelImage(int face, int side, LevelShade shade)
{
    std::vector<uint8_t> image(static_cast<size_t>(side) * side * 4);
    for (size_t texel = 0; texel < image.size(); texel += 4) {
        for (int channel = 0; channel < 3; channel++)
            image[texel + static_cast<size_t>(channel)] = static_cast<uint8_t>(ShadedChannel(CUBE_FACE_COLORS[face][channel], shade));
        image[texel + 3] = 255;
    }
    return image;
}

// A new cube map bound to GL_TEXTURE_CUBE_MAP, its filters left at GL's defaults.
GLuint NewCubeMap()
{
    GLuint name = 0;
    glGenTextures(1, &name);
    glBindTexture(GL_TEXTURE_CUBE_MAP, name);
    return name;
}

// Gives levels first to last of every face of the bound cube map.
void UploadCubeLevels(int first, int last)
{
    for (int level = first; level <= last; level++) {
        int side = CUBE_SIDE >> level;
        for (int face = 0; face < 6; face++) {
            std::vector<uint8_t> image = FaceLevelImage(face, side, ShadeOfLevel(level));
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(face), level, GL_RGBA8, side, side, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                         image.data());
        }
    }
}

// A quad from (x, y), size pixels wide, whose texture coordinates are directions into face across most of it (0.9 of the
// way to its edges): the major axis, and the two other axes from -0.9 to 0.9.
void CubeFaceQuad(int face, float x, float y, float size)
{
    int axis = face / 2;
    float sign = face % 2 == 0 ? 1.0f : -1.0f;
    const float corners[4][2] = {{-0.9f, -0.9f}, {0.9f, -0.9f}, {0.9f, 0.9f}, {-0.9f, 0.9f}};
    const float positions[4][2] = {{x, y}, {x + size, y}, {x + size, y + size}, {x, y + size}};
    glBegin(GL_QUADS);
    for (int corner = 0; corner < 4; corner++) {
        float direction[3];
        direction[axis] = sign;
        direction[(axis + 1) % 3] = corners[corner][0];
        direction[(axis + 2) % 3] = corners[corner][1];
        glTexCoord3fv(direction);
        glVertex2f(positions[corner][0], positions[corner][1]);
    }
    glEnd();
}

// Draws every face of the bound, enabled cube map magnified (48 pixels: five points read, so a face partly read from
// another's memory shows) and minified (4 pixels for 29 texels: level 2 or so), and checks them against the shades.
void CheckCubeFaces(const char *check, LevelShade magnified, LevelShade minified)
{
    glClear(GL_COLOR_BUFFER_BIT);
    const int points[5][2] = {{24, 24}, {6, 6}, {42, 6}, {6, 42}, {42, 42}};
    for (int face = 0; face < 6; face++) {
        float x = 16.0f + static_cast<float>(face) * 96.0f;
        CubeFaceQuad(face, x, 300.0f, 48.0f);
        CubeFaceQuad(face, x + 64.0f, 300.0f, 4.0f);
        const uint8_t *color = CUBE_FACE_COLORS[face];
        bool magnifiedRight = true;
        Color wrong{0, 0, 0, 0};
        for (const auto &point : points) {
            Color pixel = PixelAt(static_cast<int>(x) + point[0], 300 + point[1]);
            bool right = std::abs(pixel.red - ShadedChannel(color[0], magnified)) <= 12 && std::abs(pixel.green - ShadedChannel(color[1], magnified)) <= 12
                         && std::abs(pixel.blue - ShadedChannel(color[2], magnified)) <= 12;
            if (!right && magnifiedRight)
                wrong = pixel;
            magnifiedRight = magnifiedRight && right;
        }
        char name[128];
        char detail[96];
        std::snprintf(name, sizeof(name), "%s: face %d magnified", check, face);
        std::snprintf(detail, sizeof(detail), "first wrong pixel %d %d %d, expected %d %d %d", wrong.red, wrong.green, wrong.blue,
                      ShadedChannel(color[0], magnified), ShadedChannel(color[1], magnified), ShadedChannel(color[2], magnified));
        Report(magnifiedRight, name, magnifiedRight ? "five points" : detail);
        std::snprintf(name, sizeof(name), "%s: face %d minified", check, face);
        CheckPixel(name, static_cast<int>(x) + 66, 302, ShadedChannel(color[0], minified), ShadedChannel(color[1], minified),
                   ShadedChannel(color[2], minified), 16);
    }
}

// Gives levels first to last of the bound 2D or 3D texture (16 texels a side at level 0): level 0 red, the levels below
// it half red.
void Upload2DAnd3DLevels(GLenum target, int first, int last)
{
    for (int level = first; level <= last; level++) {
        int side = 16 >> level;
        int depth = target == GL_TEXTURE_3D ? side : 1;
        std::vector<uint8_t> image = FaceLevelImage(0, side, ShadeOfLevel(level));
        std::vector<uint8_t> volume;
        for (int slice = 0; slice < depth; slice++)
            volume.insert(volume.end(), image.begin(), image.end());
        if (target == GL_TEXTURE_3D)
            glTexImage3D(GL_TEXTURE_3D, level, GL_RGBA8, side, side, side, 0, GL_RGBA, GL_UNSIGNED_BYTE, volume.data());
        else
            glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA8, side, side, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    }
}

// Draws the bound, enabled 2D or 3D texture magnified (a 32-pixel quad: level 0, or the base level) and minified (2
// pixels for 16 texels: level 3), and checks them against the shades.
void Check2DOr3D(const char *check, GLenum target, LevelShade magnified, LevelShade minified)
{
    glClear(GL_COLOR_BUFFER_BIT);
    float r = 0.5f;
    glBegin(GL_QUADS);
    glTexCoord3f(0, 0, r);
    glVertex2f(16, 200);
    glTexCoord3f(1, 0, r);
    glVertex2f(48, 200);
    glTexCoord3f(1, 1, r);
    glVertex2f(48, 232);
    glTexCoord3f(0, 1, r);
    glVertex2f(16, 232);
    glTexCoord3f(0, 0, r);
    glVertex2f(64, 200);
    glTexCoord3f(1, 0, r);
    glVertex2f(66, 200);
    glTexCoord3f(1, 1, r);
    glVertex2f(66, 202);
    glTexCoord3f(0, 1, r);
    glVertex2f(64, 202);
    glEnd();
    char name[128];
    std::snprintf(name, sizeof(name), "%s %s: magnified", target == GL_TEXTURE_3D ? "3D" : "2D", check);
    CheckPixel(name, 32, 216, ShadedChannel(255, magnified), 0, 0, 12);
    std::snprintf(name, sizeof(name), "%s %s: minified", target == GL_TEXTURE_3D ? "3D" : "2D", check);
    CheckPixel(name, 65, 201, ShadedChannel(255, minified), 0, 0, 16);
}

void TestFilterAndLevelChanges()
{
    ResetState();
    glEnable(GL_TEXTURE_CUBE_MAP);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);

    // The faces given while the filter is still GL_NEAREST_MIPMAP_LINEAR (laid out for mipmaps), then GL_LINEAR.
    GLuint cube = NewCubeMap();
    UploadCubeLevels(0, 0);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    CheckCubeFaces("cube map given at the default filter, then GL_LINEAR", LevelShade::FULL, LevelShade::FULL);
    glDeleteTextures(1, &cube);

    // GL_LINEAR before the faces (one level), then the levels given and a mipmap filter.
    cube = NewCubeMap();
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    UploadCubeLevels(0, 0);
    CheckCubeFaces("cube map given at GL_LINEAR", LevelShade::FULL, LevelShade::FULL);
    UploadCubeLevels(1, CUBE_LEVELS - 1);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    CheckCubeFaces("cube map at GL_LINEAR, then levels and GL_LINEAR_MIPMAP_LINEAR", LevelShade::FULL, LevelShade::HALF);
    glDeleteTextures(1, &cube);

    // Every level, sampled with a mipmap filter, then GL_LINEAR, GL_NEAREST and a mipmap filter again.
    cube = NewCubeMap();
    UploadCubeLevels(0, CUBE_LEVELS - 1);
    CheckCubeFaces("mipmapped cube map", LevelShade::FULL, LevelShade::HALF);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    CheckCubeFaces("mipmapped cube map, then GL_LINEAR", LevelShade::FULL, LevelShade::FULL);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    CheckCubeFaces("mipmapped cube map, then GL_NEAREST", LevelShade::FULL, LevelShade::FULL);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    CheckCubeFaces("mipmapped cube map, then GL_NEAREST_MIPMAP_NEAREST", LevelShade::FULL, LevelShade::HALF);

    // GL_TEXTURE_BASE_LEVEL 1 samples level 1 and below.
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL, 1);
    CheckCubeFaces("cube map at GL_TEXTURE_BASE_LEVEL 1", LevelShade::HALF, LevelShade::HALF);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    CheckCubeFaces("cube map at GL_TEXTURE_BASE_LEVEL 1 and GL_LINEAR", LevelShade::HALF, LevelShade::HALF);
    glDeleteTextures(1, &cube);

    // Only some levels given at the default filter (laid out for all of them), complete with GL_TEXTURE_MAX_LEVEL.
    cube = NewCubeMap();
    UploadCubeLevels(0, 0);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, 0);
    CheckCubeFaces("cube map of level 0 at GL_TEXTURE_MAX_LEVEL 0", LevelShade::FULL, LevelShade::FULL);
    glDeleteTextures(1, &cube);
    cube = NewCubeMap();
    UploadCubeLevels(0, 1);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, 1);
    CheckCubeFaces("cube map of levels 0 and 1 at GL_TEXTURE_MAX_LEVEL 1", LevelShade::FULL, LevelShade::HALF);
    // The other levels given later: the faces are laid out for them again.
    UploadCubeLevels(2, CUBE_LEVELS - 1);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, 1000);
    CheckCubeFaces("cube map of levels 0 and 1, then the others", LevelShade::FULL, LevelShade::HALF);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    CheckCubeFaces("cube map of levels 0 and 1, then the others and GL_NEAREST", LevelShade::FULL, LevelShade::FULL);
    glDeleteTextures(1, &cube);

    // Faces given at GL_LINEAR (one level), then glGenerateMipmapEXT, which lays the faces out again for every level.
    cube = NewCubeMap();
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    UploadCubeLevels(0, 0);
    glGenerateMipmapEXT(GL_TEXTURE_CUBE_MAP);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    CheckCubeFaces("cube map given at GL_LINEAR, then glGenerateMipmapEXT", LevelShade::FULL, LevelShade::FULL);
    glDeleteTextures(1, &cube);
    glDisable(GL_TEXTURE_CUBE_MAP);

    // 2D and 3D textures given at the default filter, then the same changes.
    for (GLenum target : {GL_TEXTURE_2D, GL_TEXTURE_3D}) {
        GLuint texture = 0;
        glGenTextures(1, &texture);
        glBindTexture(target, texture);
        glEnable(target);
        Upload2DAnd3DLevels(target, 0, 0);
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        Check2DOr3D("given at the default filter, then GL_LINEAR", target, LevelShade::FULL, LevelShade::FULL);
        Upload2DAnd3DLevels(target, 1, 4);
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
        Check2DOr3D("mipmapped", target, LevelShade::FULL, LevelShade::HALF);
        glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, 0);
        Check2DOr3D("at GL_TEXTURE_MAX_LEVEL 0", target, LevelShade::FULL, LevelShade::FULL);
        glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, 1000);
        glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 1);
        Check2DOr3D("at GL_TEXTURE_BASE_LEVEL 1", target, LevelShade::HALF, LevelShade::HALF);
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        Check2DOr3D("at GL_TEXTURE_BASE_LEVEL 1 and GL_LINEAR", target, LevelShade::HALF, LevelShade::HALF);
        glDisable(target);
        glDeleteTextures(1, &texture);
    }
    CheckNoError("filter and level changes leave no error");
}

// --- DXT

// A 4 x 4 DXT colour block of one colour (565, index 0 everywhere).
void ColorBlock(uint8_t *block, uint16_t color)
{
    block[0] = static_cast<uint8_t>(color);
    block[1] = static_cast<uint8_t>(color >> 8);
    // colour 1 below colour 0 keeps the four-colour mode (DXT1 without transparency).
    block[2] = 0;
    block[3] = 0;
    std::memset(block + 4, 0, 4);
}

void TestCompressed()
{
    ResetState();
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    // DXT1, 8 x 4: a red block, then a green one.
    uint8_t dxt1[16];
    ColorBlock(dxt1, 0xF800);
    ColorBlock(dxt1 + 8, 0x07E0);
    GLuint first = NewTexture(GL_TEXTURE_2D);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, 8, 4, 0, sizeof(dxt1), dxt1);
    glEnable(GL_TEXTURE_2D);
    Quad(16, 100, 64);
    CheckPixel("DXT1 first block", 16 + 16, 100 + 32, 255, 0, 0, 8);
    CheckPixel("DXT1 second block", 16 + 48, 100 + 32, 0, 255, 0, 8);
    GLint compressed = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED, &compressed);
    Report(compressed == GL_TRUE, "GL_TEXTURE_COMPRESSED of DXT1");
    // glCompressedTexSubImage2D: the second block becomes blue.
    uint8_t blue[8];
    ColorBlock(blue, 0x001F);
    glCompressedTexSubImage2D(GL_TEXTURE_2D, 0, 4, 0, 4, 4, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, sizeof(blue), blue);
    Quad(96, 100, 64);
    CheckPixel("DXT1 sub-image", 96 + 48, 100 + 32, 0, 0, 255, 8);
    glDeleteTextures(1, &first);

    // DXT3, 4 x 4: white with explicit alpha 8 (of 15) everywhere, blended over black.
    uint8_t dxt3[16];
    std::memset(dxt3, 0x88, 8);
    ColorBlock(dxt3 + 8, 0xFFFF);
    GLuint second = NewTexture(GL_TEXTURE_2D);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT, 4, 4, 0, sizeof(dxt3), dxt3);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    Quad(176, 100, 64);
    CheckPixel("DXT3 alpha 8/15", 176 + 32, 100 + 32, 136, 136, 136, 10);
    glDeleteTextures(1, &second);

    // DXT5, 4 x 4: white with alpha endpoints 255 and 0, every index 1 (the second endpoint): alpha 0.
    uint8_t dxt5[16] = {255, 0, 0x49, 0x92, 0x24, 0x49, 0x92, 0x24};
    ColorBlock(dxt5 + 8, 0xFFFF);
    GLuint third = NewTexture(GL_TEXTURE_2D);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, 4, 4, 0, sizeof(dxt5), dxt5);
    Quad(256, 100, 64);
    CheckPixel("DXT5 interpolated alpha 0", 256 + 32, 100 + 32, 0, 0, 0, 10);
    glDisable(GL_BLEND);
    glDeleteTextures(1, &third);
    GLint formats = 0;
    glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &formats);
    Report(formats == 4, "four compressed formats");
    CheckNoError("compressed textures leave no error");
}

// --- S3TC's GPU memory, and compression on upload

size_t UsedGpuBytes()
{
    return gpu::GetMemoryStatistics().usedBytes;
}

void ReportBytes(const char *check, size_t bytes, size_t expected)
{
    char detail[64];
    std::snprintf(detail, sizeof(detail), "%zu bytes, expected %zu", bytes, expected);
    Report(bytes == expected, check, detail);
}

// A 256 x 256 DXT1 level: 64 x 64 blocks of 8 bytes. DXT5's full mipmap chain: 64 KB, then 128 x 128 down to 1 x 1 (the
// last three levels a block each), 87408 bytes, rounded to the heap's 128-byte blocks.
constexpr int DXT_SIDE = 256;
constexpr size_t DXT1_LEVEL0_BYTES = 32 * 1024;
constexpr size_t DXT5_CHAIN_BYTES = 87424;

void TestCompressedMemory()
{
    ResetState();
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnable(GL_TEXTURE_2D);
    // glCompressedTexImage2D: the blocks as they are, the left half red and the right half green.
    std::vector<uint8_t> blocks(DXT1_LEVEL0_BYTES);
    for (size_t block = 0; block < blocks.size() / 8; block++)
        ColorBlock(blocks.data() + block * 8, block % 64 < 32 ? 0xF800 : 0x07E0);
    GLuint given = NewTexture(GL_TEXTURE_2D);
    size_t before = UsedGpuBytes();
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, DXT_SIDE, DXT_SIDE, 0, static_cast<GLsizei>(blocks.size()), blocks.data());
    ReportBytes("glCompressedTexImage2D DXT1 256 x 256 takes 32 KB of GPU memory", UsedGpuBytes() - before, DXT1_LEVEL0_BYTES);
    Quad(16, 100, 64);
    CheckPixel("DXT1 256 x 256 left half", 16 + 16, 100 + 32, 255, 0, 0, 8);
    CheckPixel("DXT1 256 x 256 right half", 16 + 48, 100 + 32, 0, 255, 0, 8);
    glDeleteTextures(1, &given);

    // glTexImage2D with an S3TC internal format: the pixels are compressed on upload.
    std::vector<uint8_t> quadrants = QuadrantImage(DXT_SIDE);
    GLuint compressed = NewTexture(GL_TEXTURE_2D);
    before = UsedGpuBytes();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, DXT_SIDE, DXT_SIDE, 0, GL_RGBA, GL_UNSIGNED_BYTE, quadrants.data());
    ReportBytes("glTexImage2D GL_COMPRESSED_RGB_S3TC_DXT1_EXT 256 x 256 takes 32 KB", UsedGpuBytes() - before, DXT1_LEVEL0_BYTES);
    GLint isCompressed = 0;
    GLint imageSize = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED, &isCompressed);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &imageSize);
    Report(isCompressed == GL_TRUE && imageSize == static_cast<GLint>(DXT1_LEVEL0_BYTES), "compressed on upload: GL_TEXTURE_COMPRESSED, 32 KB image");
    constexpr int OPAQUE_EXPECTED[4][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}};
    CheckQuadrants("DXT1 compressed on upload", 96, 100, OPAQUE_EXPECTED, 8);
    // glTexSubImage2D into it, in whole blocks: the bottom left quadrant turns blue; a region off the blocks is an error.
    std::vector<uint8_t> blue(static_cast<size_t>(DXT_SIDE / 2) * (DXT_SIDE / 2) * 4);
    for (size_t texel = 0; texel < blue.size() / 4; texel++) {
        blue[texel * 4 + 2] = 255;
        blue[texel * 4 + 3] = 255;
    }
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, DXT_SIDE / 2, DXT_SIDE / 2, GL_RGBA, GL_UNSIGNED_BYTE, blue.data());
    CheckNoError("glTexSubImage2D into a compressed level in whole blocks");
    Quad(176, 100, 64);
    CheckPixel("compressed sub-image", 176 + 16, 100 + 16, 0, 0, 255, 8);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 2, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, blue.data());
    Report(glGetError() == GL_INVALID_OPERATION, "compressed sub-image off the blocks: GL_INVALID_OPERATION");
    glDeleteTextures(1, &compressed);

    // DXT5 with GL_GENERATE_MIPMAP: every level compressed from the pixels; alpha blended over black.
    GLuint mipmapped = NewTexture(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    before = UsedGpuBytes();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, DXT_SIDE, DXT_SIDE, 0, GL_RGBA, GL_UNSIGNED_BYTE, quadrants.data());
    ReportBytes("DXT5 256 x 256 with its mipmaps compressed on upload", UsedGpuBytes() - before, DXT5_CHAIN_BYTES);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    constexpr int BLENDED_EXPECTED[4][3] = {{255, 0, 0}, {0, 128, 0}, {0, 0, 64}, {0, 0, 0}};
    // 64 pixels for 256 texels: level 2 is sampled.
    CheckQuadrants("DXT5 mipmapped, blended", 256, 100, BLENDED_EXPECTED, 8);
    glDeleteTextures(1, &mipmapped);

    // DXT1 with one-bit alpha: alpha 128 and above opaque, below transparent; a block with both (a 4 x 4 image, its left
    // half opaque red) keeps them apart.
    GLuint punchThrough = NewTexture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, DXT_SIDE, DXT_SIDE, 0, GL_RGBA, GL_UNSIGNED_BYTE, quadrants.data());
    constexpr int PUNCH_THROUGH_EXPECTED[4][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 0}, {0, 0, 0}};
    CheckQuadrants("DXT1 one-bit alpha, blended", 336, 100, PUNCH_THROUGH_EXPECTED, 8);
    uint8_t mixed[4 * 4 * 4] = {};
    for (int texel = 0; texel < 16; texel++) {
        if (texel % 4 < 2) {
            mixed[texel * 4] = 255;
            mixed[texel * 4 + 3] = 255;
        }
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, mixed);
    Quad(416, 100, 64);
    CheckPixel("DXT1 block with opaque and transparent texels: opaque", 416 + 16, 100 + 32, 255, 0, 0, 8);
    CheckPixel("DXT1 block with opaque and transparent texels: transparent", 416 + 48, 100 + 32, 0, 0, 0, 8);
    glDisable(GL_BLEND);
    glDeleteTextures(1, &punchThrough);

    // A side that is not a power of two stays uncompressed (the NV2A keeps DXT in power-of-two levels only).
    GLuint uneven = NewTexture(GL_TEXTURE_2D);
    std::vector<uint8_t> unevenPixels(12 * 12 * 4, 255);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, 12, 12, 0, GL_RGBA, GL_UNSIGNED_BYTE, unevenPixels.data());
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED, &isCompressed);
    Report(isCompressed == GL_FALSE, "a 12 x 12 S3TC image stays uncompressed");
    glDeleteTextures(1, &uneven);
    CheckNoError("compression on upload leaves no error");
}

// --- Compressed images (image::LoadDDS, image::Compress, gl::UploadCompressedImage)

// The DDS file texture_compressor made of quadrants.png (64 x 64, opaque red, green, blue and white quadrants) at build time.
constexpr const char *QUADRANTS_DDS = "D:\\quadrants.dds";
constexpr uint32_t QUADRANTS_DDS_LEVELS = 7;

void TestCompressedImages()
{
    ResetState();
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnable(GL_TEXTURE_2D);
    image::CompressedImage quadrants;
    image::LoadResult loaded = image::LoadDDS(QUADRANTS_DDS, &quadrants);
    Report(loaded == image::LoadResult::SUCCESS && quadrants.width == 64 && quadrants.format == image::CompressedFormat::DXT1
               && quadrants.levelCount == QUADRANTS_DDS_LEVELS,
           "the build's quadrants.dds: 64 x 64 DXT1 with 7 levels", image::DescribeLoadResult(loaded));
    GLuint texture = NewTexture(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    size_t before = UsedGpuBytes();
    Report(gl::UploadCompressedImage(quadrants), "UploadCompressedImage of quadrants.dds");
    // 2 KB, then 512, 128 and four levels of one 8-byte block: 2720 bytes, rounded to the heap's 128-byte blocks.
    ReportBytes("its GPU memory is its blocks", UsedGpuBytes() - before, 2816);
    CheckQuadrants("quadrants.dds", 16, 100, RGB_EXPECTED, 8);
    // The smallest level (1 x 1, drawn on one pixel) is the average of the four quadrants.
    Quad(96, 100, 1);
    CheckPixel("quadrants.dds minified to its last level", 96, 100, 128, 128, 128, 12);
    GLint maximumLevel = 0;
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, &maximumLevel);
    Report(maximumLevel == static_cast<GLint>(QUADRANTS_DDS_LEVELS - 1), "GL_TEXTURE_MAX_LEVEL is the last level");
    std::vector<uint8_t> blocks(image::FindLevel(quadrants, 0, 1).bytes);
    glGetCompressedTexImage(GL_TEXTURE_2D, 1, blocks.data());
    Report(std::memcmp(blocks.data(), image::FindLevel(quadrants, 0, 1).blocks, blocks.size()) == 0, "level 1 reads back as the file's blocks");
    glDeleteTextures(1, &texture);

    // One level of RGBA pixels compressed here: GL_TEXTURE_MAX_LEVEL 0 makes it complete at the default minification filter.
    std::vector<uint8_t> rgba = QuadrantImage(32);
    image::Image pixels{32, 32, {}};
    for (size_t texel = 0; texel < rgba.size() / 4; texel++) {
        const uint8_t *bytes = &rgba[texel * 4];
        uint32_t pixel = static_cast<uint32_t>(bytes[3]) << 24 | static_cast<uint32_t>(bytes[0]) << 16 | static_cast<uint32_t>(bytes[1]) << 8 | bytes[2];
        pixels.pixels.push_back(pixel);
    }
    image::CompressedImage single;
    bool compressed = image::Compress(pixels, image::ChooseCompressedFormat(pixels), image::Mipmaps::NONE, image::CompressionQuality::FAST, &single);
    Report(compressed && single.format == image::CompressedFormat::DXT5 && single.levelCount == 1, "Compress of the quadrants' alpha chooses DXT5");
    texture = NewTexture(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
    Report(gl::UploadCompressedImage(single), "UploadCompressedImage of one level");
    CheckQuadrants("one compressed level at the default minification filter", 176, 100, RGB_EXPECTED, 8);
    glDeleteTextures(1, &texture);

    // A cube map of one colour a face, every level, as CheckCubeFaces draws it.
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_TEXTURE_CUBE_MAP);
    std::array<image::Image, 6> faces;
    for (size_t face = 0; face < faces.size(); face++) {
        const uint8_t *color = CUBE_FACE_COLORS[face];
        uint32_t pixel = 0xFF000000u | static_cast<uint32_t>(color[0]) << 16 | static_cast<uint32_t>(color[1]) << 8 | color[2];
        faces[face] = image::Image{16, 16, std::vector<uint32_t>(16 * 16, pixel)};
    }
    image::CompressedImage cube;
    compressed = image::CompressCubeMap(faces, image::CompressedFormat::DXT1, image::Mipmaps::ALL, image::CompressionQuality::FAST, &cube);
    GLuint cubeTexture = NewCubeMap();
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    Report(compressed && gl::UploadCompressedImage(cube), "UploadCompressedImage of a DXT1 cube map");
    CheckCubeFaces("compressed cube map", LevelShade::FULL, LevelShade::FULL);
    glDeleteTextures(1, &cubeTexture);
    glDisable(GL_TEXTURE_CUBE_MAP);
    glEnable(GL_TEXTURE_2D);

    // Sides that are not powers of two: refused with GL's error; an error the title had not read stays.
    pixels = image::Image{12, 8, std::vector<uint32_t>(12 * 8, 0xFFFFFFFFu)};
    compressed = image::Compress(pixels, image::CompressedFormat::DXT1, image::Mipmaps::NONE, image::CompressionQuality::FAST, &single);
    texture = NewTexture(GL_TEXTURE_2D);
    Report(compressed && !gl::UploadCompressedImage(single) && glGetError() == GL_INVALID_VALUE, "12 x 8 is refused with GL_INVALID_VALUE");
    glEnable(GL_INVALID_ENUM);
    Report(gl::UploadCompressedImage(quadrants) && glGetError() == GL_INVALID_ENUM, "an earlier error stays for glGetError");
    glDeleteTextures(1, &texture);

    // The C API: the same file, the same pixels.
    xodk_compressed_image file;
    texture = NewTexture(GL_TEXTURE_2D);
    bool uploaded = xodk_image_load_dds(QUADRANTS_DDS, &file) == XODK_IMAGE_LOAD_SUCCESS && file.level_count == QUADRANTS_DDS_LEVELS
                    && xodk_gl_upload_compressed_image(&file);
    Report(uploaded, "xodk_image_load_dds and xodk_gl_upload_compressed_image");
    CheckQuadrants("quadrants.dds through the C API", 256, 100, RGB_EXPECTED, 8);
    xodk_image_free_compressed(&file);
    Report(file.blocks == nullptr, "xodk_image_free_compressed empties the image");
    glDeleteTextures(1, &texture);
    CheckNoError("compressed images leave no error");
}

// --- Non-square mipmapped textures given level by level

// 512 x 256 has ten levels; from level 8 (2 x 1) on the narrow side stays 1.
constexpr int WIDE_WIDTH = 512;
constexpr int WIDE_HEIGHT = 256;
constexpr int WIDE_LEVELS = 10;

int LevelSide(int side, int level)
{
    return std::max(side >> level, 1);
}

// A width x height RGBA image of the four quadrants (rows bottom up).
std::vector<uint8_t> WideQuadrantImage(int width, int height)
{
    std::vector<uint8_t> image(static_cast<size_t>(width) * height * 4);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int quadrant = (y >= height / 2 ? 2 : 0) + (x >= width / 2 ? 1 : 0);
            std::memcpy(&image[(static_cast<size_t>(y) * width + x) * 4], QUADRANTS[quadrant], 4);
        }
    }
    return image;
}

// The bound texture drawn on a width x height quad at (x, y), and the colours at its quadrants' centres.
std::array<Color, 4> SampleWideQuad(float x, float y, float width, float height)
{
    glBegin(GL_QUADS);
    glTexCoord2f(0.0f, 0.0f);
    glVertex2f(x, y);
    glTexCoord2f(1.0f, 0.0f);
    glVertex2f(x + width, y);
    glTexCoord2f(1.0f, 1.0f);
    glVertex2f(x + width, y + height);
    glTexCoord2f(0.0f, 1.0f);
    glVertex2f(x, y + height);
    glEnd();
    std::array<Color, 4> colors;
    for (int quadrant = 0; quadrant < 4; quadrant++) {
        float centerX = x + width * (quadrant % 2 == 0 ? 0.25f : 0.75f);
        float centerY = y + height * (quadrant < 2 ? 0.25f : 0.75f);
        colors[static_cast<size_t>(quadrant)] = PixelAt(static_cast<int>(centerX), static_cast<int>(centerY));
    }
    return colors;
}

// The bound texture at 128 x 64 (level 2) and 8 x 4 pixels (level 6): eight colours.
std::array<Color, 8> SampleWideLevels(float x)
{
    std::array<Color, 4> large = SampleWideQuad(x, 300.0f, 128.0f, 64.0f);
    std::array<Color, 4> small = SampleWideQuad(x, 380.0f, 8.0f, 4.0f);
    return {large[0], large[1], large[2], large[3], small[0], small[1], small[2], small[3]};
}

bool SameColor(const Color &first, const Color &second)
{
    return first.red == second.red && first.green == second.green && first.blue == second.blue;
}

void TestWideLevelByLevel()
{
    ResetState();
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnable(GL_TEXTURE_2D);
    // A 512 x 256 DXT5 texture compressed on upload with its mipmaps, every level's blocks read back.
    std::vector<uint8_t> pixels = WideQuadrantImage(WIDE_WIDTH, WIDE_HEIGHT);
    GLuint original = NewTexture(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, WIDE_WIDTH, WIDE_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    std::vector<std::vector<uint8_t>> levels(WIDE_LEVELS);
    bool sizesRight = true;
    for (int level = 0; level < WIDE_LEVELS; level++) {
        GLint bytes = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &bytes);
        int expected = std::max(1, LevelSide(WIDE_WIDTH, level) / 4) * std::max(1, LevelSide(WIDE_HEIGHT, level) / 4) * 16;
        sizesRight = sizesRight && bytes == expected;
        levels[static_cast<size_t>(level)].resize(static_cast<size_t>(std::max(bytes, 0)));
        glGetCompressedTexImage(GL_TEXTURE_2D, level, levels[static_cast<size_t>(level)].data());
    }
    Report(sizesRight, "512 x 256 DXT5: every level's compressed size");
    std::array<Color, 8> drawn = SampleWideLevels(16.0f);
    glDeleteTextures(1, &original);

    // The blocks given again level by level, as a title that caches them does.
    GLuint again = NewTexture(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    for (int level = 0; level < WIDE_LEVELS; level++) {
        const std::vector<uint8_t> &blocks = levels[static_cast<size_t>(level)];
        glCompressedTexImage2D(GL_TEXTURE_2D, level, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, LevelSide(WIDE_WIDTH, level), LevelSide(WIDE_HEIGHT, level), 0,
                               static_cast<GLsizei>(blocks.size()), blocks.data());
    }
    CheckNoError("512 x 256 DXT5 levels given one by one");
    std::array<Color, 8> redrawn = SampleWideLevels(176.0f);
    for (size_t sample = 0; sample < drawn.size(); sample++) {
        char check[80];
        char detail[96];
        std::snprintf(check, sizeof(check), "512 x 256 DXT5 read back and given again, sample %zu", sample);
        std::snprintf(detail, sizeof(detail), "%d %d %d, first upload %d %d %d", redrawn[sample].red, redrawn[sample].green, redrawn[sample].blue,
                      drawn[sample].red, drawn[sample].green, drawn[sample].blue);
        Report(SameColor(drawn[sample], redrawn[sample]), check, detail);
    }
    glDeleteTextures(1, &again);

    // RGBA levels the title made itself, given one by one.
    GLuint own = NewTexture(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    for (int level = 0; level < WIDE_LEVELS; level++) {
        int width = LevelSide(WIDE_WIDTH, level);
        int height = LevelSide(WIDE_HEIGHT, level);
        std::vector<uint8_t> image = WideQuadrantImage(width, height);
        glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    }
    std::array<Color, 8> ownLevels = SampleWideLevels(336.0f);
    for (size_t sample = 0; sample < ownLevels.size(); sample++) {
        const uint8_t *expected = QUADRANTS[sample % 4];
        char check[80];
        char detail[96];
        std::snprintf(check, sizeof(check), "512 x 256 RGBA levels given one by one, sample %zu", sample);
        std::snprintf(detail, sizeof(detail), "%d %d %d, expected %d %d %d", ownLevels[sample].red, ownLevels[sample].green, ownLevels[sample].blue,
                      expected[0], expected[1], expected[2]);
        Report(SameColor(ownLevels[sample], Color{expected[0], expected[1], expected[2], expected[3]}), check, detail);
    }
    glDeleteTextures(1, &own);
    CheckNoError("non-square levels leave no error");
}

// --- Deleted textures give their GPU memory back

// One round: 16 textures of 256 x 256 RGBA texels made, each drawn once, then deleted.
void MakeDrawAndDeleteTextures(const std::vector<uint8_t> &pixels)
{
    constexpr int COUNT = 16;
    GLuint names[COUNT];
    glGenTextures(COUNT, names);
    for (GLuint name : names) {
        glBindTexture(GL_TEXTURE_2D, name);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, DXT_SIDE, DXT_SIDE, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        Quad(16, 300, 16);
    }
    glDeleteTextures(COUNT, names);
}

void TestDeletedTextureMemory()
{
    constexpr uint32_t FENCE_TIMEOUT_MILLISECONDS = 2000;
    // The C heap may keep a few blocks of the GL's tables between rounds.
    constexpr size_t SYSTEM_MEMORY_TOLERANCE = 128 * 1024;
    ResetState();
    glEnable(GL_TEXTURE_2D);
    std::vector<uint8_t> pixels = QuadrantImage(DXT_SIDE);
    // A first round, for the one-off allocations of the GL's tables.
    MakeDrawAndDeleteTextures(pixels);
    glFinish();
    gpu::MemoryStatistics before = gpu::GetMemoryStatistics();
    size_t availableBefore = xodk::runtime::memory::GetAvailableMemoryBytes();
    for (int round = 0; round < 3; round++)
        MakeDrawAndDeleteTextures(pixels);
    gpu::MemoryStatistics deleted = gpu::GetMemoryStatistics();
    char detail[192];
    std::snprintf(detail, sizeof(detail), "used %zu -> %zu", before.usedBytes, deleted.usedBytes);
    Report(deleted.usedBytes == before.usedBytes, "deleted textures are no longer used GPU memory", detail);
    bool passed = gpu::WaitForFence(gpu::InsertFence(), FENCE_TIMEOUT_MILLISECONDS);
    gpu::MemoryStatistics after = gpu::GetMemoryStatistics();
    size_t availableAfter = xodk::runtime::memory::GetAvailableMemoryBytes();
    std::snprintf(detail, sizeof(detail), "reserved %zu -> %zu, used %zu -> %zu, pending %zu -> %zu, blocks %u -> %u, regions %u -> %u",
                  before.reservedBytes, after.reservedBytes, before.usedBytes, after.usedBytes, before.pendingFreeBytes, after.pendingFreeBytes,
                  before.allocationCount, after.allocationCount, before.regionCount, after.regionCount);
    bool same = after.reservedBytes == before.reservedBytes && after.usedBytes == before.usedBytes && after.pendingFreeBytes == 0
                && after.allocationCount == before.allocationCount && after.regionCount == before.regionCount;
    Report(passed && same, "after a fence wait the GPU heap is back where it started", detail);
    std::snprintf(detail, sizeof(detail), "%zu KB -> %zu KB free", availableBefore / 1024, availableAfter / 1024);
    Report(availableAfter + SYSTEM_MEMORY_TOLERANCE >= availableBefore, "the system gets the deleted textures' memory back", detail);
}

// --- Running out of memory

// What the out-of-memory test holds while memory is short, in fixed arrays: the test allocates nothing of its own then.
constexpr int MAXIMUM_FILL_TEXTURES = 4096;
constexpr int MAXIMUM_HEAP_BLOCKS = 16384;
GLuint fillTextures[MAXIMUM_FILL_TEXTURES];
int fillTextureCount = 0;
void *heapBlocks[MAXIMUM_HEAP_BLOCKS];
int heapBlockCount = 0;

// Makes side x side textures converted from RGB bytes until an upload fails or the names run out; the failed upload's
// error (GL_NO_ERROR when none failed).
GLenum FillWithTextures(int side, const uint8_t *pixels)
{
    while (fillTextureCount < MAXIMUM_FILL_TEXTURES) {
        GLuint name = 0;
        glGenTextures(1, &name);
        glBindTexture(GL_TEXTURE_2D, name);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, side, side, 0, GL_RGB, GL_UNSIGNED_BYTE, pixels);
        GLenum error = glGetError();
        if (name != 0)
            fillTextures[fillTextureCount++] = name;
        if (error != GL_NO_ERROR)
            return error;
    }
    return GL_NO_ERROR;
}

// Takes the C heap's blocks from 1 MB down to 16 bytes until malloc finds none, so that the GL's own allocations fail.
void FillCHeap()
{
    for (size_t bytes : {size_t{1} << 20, size_t{64} << 10, size_t{4} << 10, size_t{256}, size_t{16}}) {
        while (heapBlockCount < MAXIMUM_HEAP_BLOCKS) {
            void *block = std::malloc(bytes);
            if (block == nullptr)
                break;
            heapBlocks[heapBlockCount++] = block;
        }
    }
}

// The GL's error after command (the error flag is cleared).
GLenum ErrorOf(void (*command)())
{
    command();
    return glGetError();
}

void TestOutOfMemory()
{
    constexpr int LARGE_SIDE = 1024;
    constexpr int SMALL_SIDE = 64;
    constexpr uint32_t FENCE_TIMEOUT_MILLISECONDS = 2000;
    ResetState();
    std::vector<uint8_t> pixels(size_t{LARGE_SIDE} * LARGE_SIDE * 3, 0x80);
    glFinish();
    gpu::MemoryStatistics before = gpu::GetMemoryStatistics();
    size_t availableBefore = xodk::runtime::memory::GetAvailableMemoryBytes();
    // Textures of falling sizes until each fails: the GPU memory and the C heap both run out on the way.
    GLenum largeError = FillWithTextures(LARGE_SIDE, pixels.data());
    for (int side : {256, 64, 16})
        static_cast<void>(FillWithTextures(side, pixels.data()));
    int textures = fillTextureCount;
    size_t availableFull = xodk::runtime::memory::GetAvailableMemoryBytes();
    FillCHeap();
    // With nothing left: a texture upload, a display list and a buffer object each end with GL_OUT_OF_MEMORY.
    GLenum textureError = ErrorOf([] {
        GLuint name = 0;
        glGenTextures(1, &name);
        glBindTexture(GL_TEXTURE_2D, name);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, SMALL_SIDE, SMALL_SIDE, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
        if (name != 0 && fillTextureCount < MAXIMUM_FILL_TEXTURES)
            fillTextures[fillTextureCount++] = name;
    });
    GLenum listError = ErrorOf([] {
        GLuint list = glGenLists(1);
        glNewList(list != 0 ? list : 1, GL_COMPILE);
        glBegin(GL_TRIANGLES);
        glVertex2f(0.0f, 0.0f);
        glVertex2f(1.0f, 0.0f);
        glVertex2f(0.0f, 1.0f);
        glEnd();
        glEndList();
        glDeleteLists(list != 0 ? list : 1, 1);
    });
    GLenum bufferError = ErrorOf([] {
        GLuint buffer = 0;
        glGenBuffers(1, &buffer);
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBufferData(GL_ARRAY_BUFFER, 64 * 1024, nullptr, GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glDeleteBuffers(1, &buffer);
    });
    int blocks = heapBlockCount;
    // Everything back: the C heap's blocks, then the textures.
    for (int block = 0; block < heapBlockCount; block++)
        std::free(heapBlocks[block]);
    heapBlockCount = 0;
    glDeleteTextures(fillTextureCount, fillTextures);
    fillTextureCount = 0;
    bool fenced = gpu::WaitForFence(gpu::InsertFence(), FENCE_TIMEOUT_MILLISECONDS);
    gpu::MemoryStatistics after = gpu::GetMemoryStatistics();
    size_t availableAfter = xodk::runtime::memory::GetAvailableMemoryBytes();

    char detail[224];
    std::snprintf(detail, sizeof(detail), "%d textures, error 0x%X at %d x %d; %zu KB free -> %zu KB with them", textures, static_cast<unsigned>(largeError),
                  LARGE_SIDE, LARGE_SIDE, availableBefore / 1024, availableFull / 1024);
    Report(largeError == GL_OUT_OF_MEMORY, "textures until the memory runs out: GL_OUT_OF_MEMORY", detail);
    std::snprintf(detail, sizeof(detail), "texture 0x%X, list 0x%X, buffer 0x%X; %d C heap blocks held", static_cast<unsigned>(textureError),
                  static_cast<unsigned>(listError), static_cast<unsigned>(bufferError), blocks);
    Report(textureError == GL_OUT_OF_MEMORY && listError == GL_OUT_OF_MEMORY && bufferError == GL_OUT_OF_MEMORY,
           "with no memory left a texture, a list and a buffer end with GL_OUT_OF_MEMORY", detail);
    std::snprintf(detail, sizeof(detail), "used %zu -> %zu, pending %zu, blocks %u -> %u, %zu KB -> %zu KB free", before.usedBytes, after.usedBytes,
                  after.pendingFreeBytes, before.allocationCount, after.allocationCount, availableBefore / 1024, availableAfter / 1024);
    Report(fenced && after.usedBytes == before.usedBytes && after.allocationCount == before.allocationCount,
           "the deleted textures give the GPU heap back after running out", detail);

    // The context goes on: a texture made and drawn after it.
    ResetState();
    std::vector<uint8_t> image = QuadrantImage(8);
    GLuint texture = NewTexture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    Quad(100, 100, 64);
    CheckPixel("a texture drawn after running out of memory", 116, 116, QUADRANTS[0][0], QUADRANTS[0][1], QUADRANTS[0][2]);
    CheckNoError("no error after running out of memory and back");
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &texture);
}

// --- Errors

void TestErrors()
{
    ResetState();
    GLuint texture = NewTexture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, -1, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    Report(glGetError() == GL_INVALID_VALUE, "negative width: GL_INVALID_VALUE");
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, 0x1234, nullptr);
    Report(glGetError() == GL_INVALID_ENUM, "bad type: GL_INVALID_ENUM");
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_REPEAT);
    Report(glGetError() == GL_INVALID_ENUM, "bad filter: GL_INVALID_ENUM");
    glTexSubImage2D(GL_TEXTURE_2D, 1, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, QUADRANTS);
    Report(glGetError() == GL_INVALID_OPERATION, "sub-image of an undefined level: GL_INVALID_OPERATION");
    glBindTexture(GL_TEXTURE_3D, texture);
    Report(glGetError() == GL_INVALID_OPERATION, "binding a 2D texture to GL_TEXTURE_3D: GL_INVALID_OPERATION");
    glTexImage2D(GL_PROXY_TEXTURE_2D, 0, GL_RGBA8, 8192, 8192, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGetError();
    GLint maximum = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum);
    Report(maximum == 4096, "GL_MAX_TEXTURE_SIZE 4096");
    Report(glIsTexture(texture) == GL_TRUE, "glIsTexture of a bound texture");
    glDeleteTextures(1, &texture);
    Report(glIsTexture(texture) == GL_FALSE, "glIsTexture after glDeleteTextures");
    const char *extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
    Report(extensions != nullptr && std::strstr(extensions, "GL_EXT_texture_compression_s3tc") != nullptr, "GL_EXTENSIONS lists S3TC");
    CheckNoError("errors are cleared");
}

// The scene the title keeps showing: the quadrant texture in every format test's place.
void DrawShowcase(GLuint texture)
{
    ResetState();
    glBindTexture(GL_TEXTURE_2D, texture);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 6; column++)
            Quad(48.0f + static_cast<float>(column) * 96.0f, 48.0f + static_cast<float>(row) * 104.0f, 80.0f);
    }
    status::DrawOverFrame();
    gl::SwapBuffers();
}

}  // namespace

int main()
{
    if (!video::SetMode(WIDTH, HEIGHT, 32, video::DEFAULT_REFRESH_HZ))
        return 1;
    gl::ContextAttributes attributes;
    attributes.alphaBits = 8;
    gl::ContextResult result = gl::ContextResult::SUCCESS;
    gl::Context *context = gl::CreateContext(attributes, &result);
    if (context == nullptr || !gl::MakeCurrent(context)) {
        std::printf("gl_textures: no context: %s\n", gl::DescribeContextResult(result));
        return 1;
    }
    std::printf("gl_textures: start\n");
    status::Start("gl_textures", 14, status::Display::OVER_GPU);
    status::Begin("formats");
    TestFormats();
    status::Begin("sizes and updates");
    TestSizesAndUpdates();
    status::Begin("wrap and filter");
    TestWrapAndFilter();
    status::Begin("environments");
    TestEnvironments();
    status::Begin("palettes and copies");
    TestPalettesAndCopies();
    status::Begin("cube and 3D textures");
    TestCubeAnd3D();
    status::Begin("filter and level changes");
    TestFilterAndLevelChanges();
    status::Begin("compressed textures");
    TestCompressed();
    status::Begin("compressed memory");
    TestCompressedMemory();
    status::Begin("compressed images");
    TestCompressedImages();
    status::Begin("non-square levels");
    TestWideLevelByLevel();
    status::Begin("deleted texture memory");
    TestDeletedTextureMemory();
    status::Begin("errors");
    TestErrors();
    status::Begin("out of memory");
    // The status draws nothing (and allocates nothing) while the memory runs out.
    status::Pause();
    TestOutOfMemory();
    status::Resume();
    std::printf("gl_textures: done, %d passed, %d failed\n", passed, failed);
    status::Finish();

    std::vector<uint8_t> image = QuadrantImage(8);
    GLuint showcase = NewTexture(GL_TEXTURE_2D);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.data());
    for (;;)
        DrawShowcase(showcase);
}
