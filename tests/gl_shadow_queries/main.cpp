// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The OpenGL shadow, query, fence and multisampling tests on the native context API:
//   - ARB_depth_texture and ARB_shadow: a depth texture drawn as a framebuffer object's depth buffer, then sampled
//     with GL_COMPARE_R_TO_TEXTURE under every compare function, for 24- and 16-bit depth, swizzled and linear textures,
//     projective coordinates and a texture matrix (r scaled to the depth buffer's units by the GL);
//   - ARB_occlusion_query and NV_occlusion_query: pixel counts of visible, hidden, partly visible and offscreen
//     quads against the counts they must have, a counting-only draw (nothing written, which the NV2A refuses on its own),
//     a query inside a framebuffer object, more queries than report slots, availability without waiting, the errors;
//   - NV_fence: set, test, finish, its status;
//   - ARB_multisample: contexts with 4 and 2 samples a pixel, their memory, the antialiased edges of a triangle in the
//     multisampled buffers and in the back buffer after the swap's reduction (the right way up), GL_MULTISAMPLE off, the
//     convolution filter (NV_multisample_filter_hint).
// Each check prints "gl_shadow_queries: PASS ..." or "gl_shadow_queries: FAIL ..." to the debug output; the one check
// xemu cannot pass (it ignores GL_MULTISAMPLE off and keeps antialiasing) prints DEVIATION instead of FAIL there, and
// must print PASS on a console. "running ..." comes before each first use of a hardware feature, so a check that stops
// the GPU on a console is named. The title then keeps showing a 4x multisampled scene.

#include <GL/gl.h>
#include <GL/glext.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <xodk.hpp>
#include <vector>

using namespace xodk::graphics;

namespace {

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;

int passed = 0;
int failed = 0;
int deviations = 0;

void Report(bool ok, const char *check, const char *detail = "")
{
    if (ok)
        passed++;
    else
        failed++;
    std::printf("gl_shadow_queries: %s %s (%s)\n", ok ? "PASS" : "FAIL", check, detail);
}

// A check xemu gets wrong: a failure is a deviation, not a failure (gap names what xemu lacks). Only for a failure that
// is xemu's known behaviour, which a console does not show.
void ReportXemuGap(bool ok, const char *check, const char *detail, const char *gap)
{
    if (ok) {
        passed++;
        std::printf("gl_shadow_queries: PASS %s (%s)\n", check, detail);
        return;
    }
    deviations++;
    std::printf("gl_shadow_queries: DEVIATION %s (%s; xemu %s)\n", check, detail, gap);
}

void Running(const char *check)
{
    std::printf("gl_shadow_queries: running %s\n", check);
}

void CheckError(const char *check, GLenum expected)
{
    GLenum error = glGetError();
    char detail[64];
    std::snprintf(detail, sizeof(detail), "glGetError 0x%04X, expected 0x%04X", error, expected);
    Report(error == expected, check, detail);
}

// The red channel at GL window coordinates (x, y) of the read surface.
int RedAt(int x, int y)
{
    uint8_t pixel[4] = {0, 0, 0, 0};
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    return pixel[0];
}

void CheckRed(const char *check, int x, int y, int expected, int tolerance = 4)
{
    int red = RedAt(x, y);
    char detail[64];
    std::snprintf(detail, sizeof(detail), "red %d, expected %d", red, expected);
    Report(std::abs(red - expected) <= tolerance, check, detail);
}

// GL's state for a width x height surface: a window projection (glOrtho with near -1 and far 1, so z 0 is depth 0.5 and
// z 0.5 is depth 0.25), white vertices, everything off.
void ResetState(int width, int height)
{
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, width, 0.0, height, -1.0, 1.0);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_TEXTURE_RECTANGLE_ARB);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClearDepth(1.0);
}

// A quad from (x0, y0) to (x1, y1) at depth z with texture coordinates (s, t) over 0..s1, 0..t1, and r and q.
void Quad(float x0, float y0, float x1, float y1, float z = 0.0f, float s1 = 1.0f, float t1 = 1.0f, float r = 0.0f, float q = 1.0f)
{
    glBegin(GL_QUADS);
    glTexCoord4f(0.0f, 0.0f, r, q);
    glVertex3f(x0, y0, z);
    glTexCoord4f(s1, 0.0f, r, q);
    glVertex3f(x1, y0, z);
    glTexCoord4f(s1, t1, r, q);
    glVertex3f(x1, y1, z);
    glTexCoord4f(0.0f, t1, r, q);
    glVertex3f(x0, y1, z);
    glEnd();
}

// --- Shadow maps

// What a shadow map test uses: the depth texture's format, size and target.
struct ShadowMap {
    const char *name;
    GLenum internalFormat;
    GLenum target;
    int width;
    int height;
};

// A depth texture of map drawn through a depth-only framebuffer object: its left half at depth 0.25, the rest 1.
GLuint DrawShadowMap(const ShadowMap &map)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(map.target, texture);
    glTexParameteri(map.target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(map.target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(map.target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(map.target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(map.target, 0, static_cast<GLint>(map.internalFormat), map.width, map.height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    GLuint framebuffer = 0;
    glGenFramebuffersEXT(1, &framebuffer);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, framebuffer);
    glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, map.target, texture, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    char check[96];
    std::snprintf(check, sizeof(check), "%s: depth-only framebuffer complete", map.name);
    Report(glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT) == GL_FRAMEBUFFER_COMPLETE_EXT, check);
    ResetState(map.width, map.height);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    // A polygon offset pushes the occluder back a little, as shadow maps are drawn (it moves depth 0.25 by a few units).
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0f, 2.0f);
    Quad(0.0f, 0.0f, static_cast<float>(map.width) / 2.0f, static_cast<float>(map.height), 0.5f);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_DEPTH_TEST);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    glDeleteFramebuffersEXT(1, &framebuffer);
    return texture;
}

struct CompareCase {
    GLenum function;
    const char *name;
    // The result of r = 0.5 against the depths 0.25 (left) and 1 (right).
    int left;
    int right;
};

constexpr CompareCase COMPARE_CASES[] = {
    {GL_NEVER, "GL_NEVER", 0, 0},       {GL_LESS, "GL_LESS", 0, 255},         {GL_EQUAL, "GL_EQUAL", 0, 0},     {GL_LEQUAL, "GL_LEQUAL", 0, 255},
    {GL_GREATER, "GL_GREATER", 255, 0}, {GL_NOTEQUAL, "GL_NOTEQUAL", 255, 255}, {GL_GEQUAL, "GL_GEQUAL", 255, 0}, {GL_ALWAYS, "GL_ALWAYS", 255, 255},
};

// Samples a shadow map on the window with each compare function: r 0.5 against the left half's 0.25 and the right's 1.
void TestShadowMap(const ShadowMap &map)
{
    char check[128];
    std::snprintf(check, sizeof(check), "%s: drawing the shadow map", map.name);
    Running(check);
    GLuint texture = DrawShadowMap(map);
    ResetState(WIDTH, HEIGHT);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindTexture(map.target, texture);
    float s1 = map.target == GL_TEXTURE_RECTANGLE_ARB ? static_cast<float>(map.width) : 1.0f;
    float t1 = map.target == GL_TEXTURE_RECTANGLE_ARB ? static_cast<float>(map.height) : 1.0f;
    // The depths themselves first (no compare: their top 8 bits as luminance).
    glEnable(map.target);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    Quad(560.0f, 300.0f, 624.0f, 364.0f, 0.0f, s1, t1);
    std::snprintf(check, sizeof(check), "%s: the shadow map's occluder depth", map.name);
    CheckRed(check, 576, 332, 64, 3);
    std::snprintf(check, sizeof(check), "%s: the shadow map's cleared depth", map.name);
    CheckRed(check, 608, 332, 255, 3);
    glTexParameteri(map.target, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE);
    glTexParameteri(map.target, GL_DEPTH_TEXTURE_MODE, GL_LUMINANCE);
    std::snprintf(check, sizeof(check), "%s: sampling with the compare", map.name);
    Running(check);
    int column = 0;
    for (const CompareCase &compare : COMPARE_CASES) {
        glTexParameteri(map.target, GL_TEXTURE_COMPARE_FUNC, static_cast<GLint>(compare.function));
        float x = 8.0f + static_cast<float>(column) * 78.0f;
        Quad(x, 300.0f, x + 64.0f, 364.0f, 0.0f, s1, t1, 0.5f);
        std::snprintf(check, sizeof(check), "%s: %s, the occluded half", map.name, compare.name);
        CheckRed(check, static_cast<int>(x) + 16, 332, compare.left);
        std::snprintf(check, sizeof(check), "%s: %s, the lit half", map.name, compare.name);
        CheckRed(check, static_cast<int>(x) + 48, 332, compare.right);
        column++;
    }
    // Projective: s, t and r divided by q.
    glTexParameteri(map.target, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    Quad(8.0f, 200.0f, 72.0f, 264.0f, 0.0f, s1 * 2.0f, t1 * 2.0f, 1.0f, 2.0f);
    std::snprintf(check, sizeof(check), "%s: projective coordinates, the occluded half", map.name);
    CheckRed(check, 24, 232, 0);
    std::snprintf(check, sizeof(check), "%s: projective coordinates, the lit half", map.name);
    CheckRed(check, 56, 232, 255);
    // The title's texture matrix applies before the GL's scale of r: r 1 halved is 0.5 again.
    glMatrixMode(GL_TEXTURE);
    glScalef(1.0f, 1.0f, 0.5f);
    glMatrixMode(GL_MODELVIEW);
    Quad(86.0f, 200.0f, 150.0f, 264.0f, 0.0f, s1, t1, 1.0f);
    std::snprintf(check, sizeof(check), "%s: texture matrix on r, the occluded half", map.name);
    CheckRed(check, 102, 232, 0);
    std::snprintf(check, sizeof(check), "%s: texture matrix on r, the lit half", map.name);
    CheckRed(check, 134, 232, 255);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    // r beyond the occluder's depth but nearer than 1 (0.3, past the polygon offset): only the lit half passes GL_LEQUAL.
    Quad(164.0f, 200.0f, 228.0f, 264.0f, 0.0f, s1, t1, 0.3f);
    std::snprintf(check, sizeof(check), "%s: r 0.3 behind the occluder's 0.25", map.name);
    CheckRed(check, 180, 232, 0);
    glDisable(map.target);
    glTexParameteri(map.target, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    glDeleteTextures(1, &texture);
    CheckError("no error left", GL_NO_ERROR);
}

// --- Occlusion queries

// The count of query name, waiting for it.
GLuint ResultOf(GLuint name)
{
    GLuint count = 0;
    glGetQueryObjectuiv(name, GL_QUERY_RESULT, &count);
    return count;
}

void CheckCount(const char *check, GLuint name, GLuint expected)
{
    GLuint count = ResultOf(name);
    char detail[64];
    std::snprintf(detail, sizeof(detail), "%u pixels, expected %u", count, expected);
    Report(count == expected, check, detail);
}

void TestOcclusionQueries()
{
    ResetState(WIDTH, HEIGHT);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const char *extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
    Report(extensions != nullptr && std::strstr(extensions, "GL_ARB_occlusion_query") != nullptr, "GL_EXTENSIONS lists GL_ARB_occlusion_query");
    GLint bits = 0;
    glGetQueryiv(GL_SAMPLES_PASSED, GL_QUERY_COUNTER_BITS, &bits);
    Report(bits == 32, "GL_QUERY_COUNTER_BITS is 32");
    GLuint queries[6] = {};
    glGenQueries(6, queries);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);

    Running("occlusion query: a visible quad");
    glBeginQuery(GL_SAMPLES_PASSED, queries[0]);
    GLint current = 0;
    glGetQueryiv(GL_SAMPLES_PASSED, GL_CURRENT_QUERY, &current);
    Report(current == static_cast<GLint>(queries[0]), "GL_CURRENT_QUERY is the active query");
    glBeginQuery(GL_SAMPLES_PASSED, queries[1]);
    CheckError("glBeginQuery while one is active: GL_INVALID_OPERATION", GL_INVALID_OPERATION);
    GLuint value = 0;
    glGetQueryObjectuiv(queries[0], GL_QUERY_RESULT, &value);
    CheckError("the result of the active query: GL_INVALID_OPERATION", GL_INVALID_OPERATION);
    glColor3f(1.0f, 0.5f, 0.0f);
    Quad(100.0f, 100.0f, 164.0f, 164.0f, 0.0f);
    glEndQuery(GL_SAMPLES_PASSED);
    glEndQuery(GL_SAMPLES_PASSED);
    CheckError("glEndQuery without an active query: GL_INVALID_OPERATION", GL_INVALID_OPERATION);
    // Availability never waits: poll until it comes (the GPU runs the block the query's end sent).
    int polls = 0;
    GLuint available = GL_FALSE;
    while (available == GL_FALSE && polls < 1000000) {
        glGetQueryObjectuiv(queries[0], GL_QUERY_RESULT_AVAILABLE, &available);
        polls++;
    }
    char detail[64];
    std::snprintf(detail, sizeof(detail), "after %d polls", polls);
    Report(available == GL_TRUE, "GL_QUERY_RESULT_AVAILABLE comes without waiting", detail);
    CheckCount("a visible 64 x 64 quad", queries[0], 64 * 64);

    glBeginQuery(GL_SAMPLES_PASSED, queries[1]);
    glColor3f(0.0f, 0.0f, 1.0f);
    Quad(100.0f, 100.0f, 164.0f, 164.0f, -0.5f);
    glEndQuery(GL_SAMPLES_PASSED);
    CheckCount("the same quad behind it", queries[1], 0);

    Running("occlusion query: a draw that writes nothing");
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glBeginQuery(GL_SAMPLES_PASSED, queries[2]);
    Quad(132.0f, 100.0f, 196.0f, 164.0f, 0.5f);
    glEndQuery(GL_SAMPLES_PASSED);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    CheckCount("a nearer quad with every write off counts", queries[2], 64 * 64);
    CheckRed("the counting draw left the first quad's colour", 140, 132, 255);
    CheckRed("the counting draw left the cleared colour", 180, 132, 0);

    glBeginQuery(GL_SAMPLES_PASSED, queries[3]);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    Quad(132.0f, 100.0f, 196.0f, 164.0f, -0.5f);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glEndQuery(GL_SAMPLES_PASSED);
    CheckCount("a farther quad half behind the first counts its other half", queries[3], 32 * 64);

    glBeginQuery(GL_SAMPLES_PASSED, queries[4]);
    Quad(608.0f, 300.0f, 672.0f, 364.0f, 0.0f);
    glEndQuery(GL_SAMPLES_PASSED);
    CheckCount("a quad half off the window", queries[4], 32 * 64);

    glDisable(GL_DEPTH_TEST);
    glBeginOcclusionQueryNV(queries[5]);
    GLint currentNV = 0;
    glGetIntegerv(GL_CURRENT_OCCLUSION_QUERY_ID_NV, &currentNV);
    Report(currentNV == static_cast<GLint>(queries[5]), "GL_CURRENT_OCCLUSION_QUERY_ID_NV");
    Quad(300.0f, 100.0f, 320.0f, 110.0f);
    glEndOcclusionQueryNV();
    GLuint pixels = 0;
    glGetOcclusionQueryuivNV(queries[5], GL_PIXEL_COUNT_NV, &pixels);
    std::snprintf(detail, sizeof(detail), "%u pixels, expected 200", pixels);
    Report(pixels == 200, "NV_occlusion_query: a 20 x 10 quad without the depth test", detail);

    // A framebuffer object's pixels.
    GLuint color = 0;
    glGenTextures(1, &color);
    glBindTexture(GL_TEXTURE_2D, color);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    GLuint framebuffer = 0;
    glGenFramebuffersEXT(1, &framebuffer);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, framebuffer);
    glFramebufferTexture2DEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_TEXTURE_2D, color, 0);
    ResetState(64, 64);
    glBeginQuery(GL_SAMPLES_PASSED, queries[0]);
    Quad(0.0f, 0.0f, 64.0f, 32.0f);
    glEndQuery(GL_SAMPLES_PASSED);
    CheckCount("a framebuffer object's 64 x 32 quad", queries[0], 64 * 32);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
    glDeleteFramebuffersEXT(1, &framebuffer);
    glDeleteTextures(1, &color);

    // More queries than report slots, read after all of them.
    ResetState(WIDTH, HEIGHT);
    constexpr int MANY = 300;
    std::vector<GLuint> many(MANY);
    glGenQueries(MANY, many.data());
    for (int index = 0; index < MANY; index++) {
        glBeginQuery(GL_SAMPLES_PASSED, many[static_cast<size_t>(index)]);
        float size = static_cast<float>(1 + index % 16);
        Quad(400.0f, 20.0f, 400.0f + size, 20.0f + size);
        glEndQuery(GL_SAMPLES_PASSED);
    }
    int right = 0;
    for (int index = 0; index < MANY; index++) {
        GLuint size = static_cast<GLuint>(1 + index % 16);
        if (ResultOf(many[static_cast<size_t>(index)]) == size * size)
            right++;
    }
    std::snprintf(detail, sizeof(detail), "%d of %d counts right", right, MANY);
    Report(right == MANY, "300 queries, more than the 256 report slots", detail);
    glDeleteQueries(MANY, many.data());
    glDeleteQueries(6, queries);
    Report(glIsQuery(queries[0]) == GL_FALSE, "glIsQuery after glDeleteQueries");
    CheckError("no error left", GL_NO_ERROR);
}

// --- NV_fence

void TestFences()
{
    GLuint fences[2] = {};
    glGenFencesNV(2, fences);
    Report(glIsFenceNV(fences[0]) == GL_FALSE, "glIsFenceNV of a fence never set");
    ResetState(WIDTH, HEIGHT);
    Quad(0.0f, 0.0f, 640.0f, 480.0f);
    glSetFenceNV(fences[0], GL_ALL_COMPLETED_NV);
    Report(glIsFenceNV(fences[0]) == GL_TRUE, "glIsFenceNV of a set fence");
    int polls = 0;
    while (glTestFenceNV(fences[0]) == GL_FALSE && polls < 10000000)
        polls++;
    char detail[64];
    std::snprintf(detail, sizeof(detail), "after %d polls", polls);
    Report(glTestFenceNV(fences[0]) == GL_TRUE, "glTestFenceNV passes", detail);
    Quad(0.0f, 0.0f, 640.0f, 480.0f);
    glSetFenceNV(fences[1], GL_ALL_COMPLETED_NV);
    glFinishFenceNV(fences[1]);
    GLint status = GL_FALSE;
    glGetFenceivNV(fences[1], GL_FENCE_STATUS_NV, &status);
    Report(status == GL_TRUE, "glFinishFenceNV, then GL_FENCE_STATUS_NV is GL_TRUE");
    glSetFenceNV(fences[1], GL_NONE);
    CheckError("glSetFenceNV with another condition: GL_INVALID_ENUM", GL_INVALID_ENUM);
    glDeleteFencesNV(2, fences);
    glTestFenceNV(fences[0]);
    CheckError("glTestFenceNV of a deleted fence: GL_INVALID_OPERATION", GL_INVALID_OPERATION);
}

// --- Multisampling

// Waits for the GPU through a fence (xemu writes its surfaces back to memory then, so the CPU reads them).
void WaitForGpu()
{
    GLuint fence = 0;
    glGenFencesNV(1, &fence);
    glSetFenceNV(fence, GL_ALL_COMPLETED_NV);
    glFinishFenceNV(fence);
    glDeleteFencesNV(1, &fence);
}

// A white triangle on black with an apex: its left edge slants one way, its right edge the other. The NV2A's two samples
// (CENTER_CORNER_2) lie half a pixel apart on a diagonal, so an edge along that diagonal is rarely split between them (a
// console found 3 edge pixels at 2 samples on such an edge, 22 at 4): with both slants, one edge crosses the diagonal and
// the 10 edge pixels the checks ask for hold at 2 samples too. xemu stores 2 samples side by side and splits both edges.
// The apex sits right of the middle, so the image upside down puts the inside point outside and the outside point inside.
void DrawEdgeTriangle()
{
    ResetState(WIDTH, HEIGHT);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glBegin(GL_TRIANGLES);
    glVertex2f(100.0f, 100.0f);
    glVertex2f(500.0f, 100.0f);
    glVertex2f(300.0f, 333.0f);
    glEnd();
}

// A point inside the triangle and one outside it (GL window coordinates), each at least 40 pixels from its edges; turned
// upside down (y to HEIGHT - 1 - y), the first is outside and the second inside.
constexpr int INSIDE_X = 200;
constexpr int INSIDE_Y = 150;
constexpr int OUTSIDE_X = 420;
constexpr int OUTSIDE_Y = 300;

// The antialiased edge pixels (neither black nor white) of rows 120 to 320, on each side of the apex.
struct EdgePixels {
    int left = 0;
    int right = 0;
};

// The x of the triangle's apex: edge pixels left of it are the left edge's.
constexpr int APEX_X = 300;

// Adds the edge pixels of a row of red values stride bytes apart (bottom-up GL rows, or a back buffer's top-down lines).
void CountEdgePixels(const uint8_t *red, int stride, EdgePixels &edges)
{
    for (int pixel = 0; pixel < WIDTH; pixel++) {
        int value = red[static_cast<size_t>(pixel) * static_cast<size_t>(stride)];
        if (value <= 24 || value >= 231)
            continue;
        if (pixel < APEX_X)
            edges.left++;
        else
            edges.right++;
    }
}

// The window's edge pixels, from glReadPixels.
EdgePixels EdgePixelsRead()
{
    std::vector<uint8_t> pixels(WIDTH * 4);
    EdgePixels edges;
    for (int row = 120; row < 320; row += 10) {
        glReadPixels(0, row, WIDTH, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        CountEdgePixels(pixels.data(), 4, edges);
    }
    return edges;
}

// The back buffer's red at GL window coordinates (x, y): its lines go down from the top, its pixels are B, G, R, A.
int BackBufferRed(const uint8_t *backBuffer, uint32_t pitch, int x, int y)
{
    return backBuffer[static_cast<size_t>(HEIGHT - 1 - y) * pitch + static_cast<size_t>(x) * 4 + 2];
}

// The back buffer's edge pixels.
EdgePixels EdgePixelsInBackBuffer(const uint8_t *backBuffer, uint32_t pitch)
{
    EdgePixels edges;
    for (int row = 120; row < 320; row += 10)
        CountEdgePixels(backBuffer + static_cast<size_t>(HEIGHT - 1 - row) * pitch + 2, 4, edges);
    return edges;
}

void TestMultisampling(int samples)
{
    char check[128];
    gpu::MemoryStatistics before = gpu::GetMemoryStatistics();
    // One colour buffer: the swap reduces the samples into the buffer drawn into, which a fence then makes xemu write back
    // to memory (it writes back only the render target of the moment).
    gl::ContextAttributes attributes;
    attributes.samples = samples;
    attributes.framebufferCount = 1;
    gl::ContextResult result = gl::ContextResult::SUCCESS;
    gl::Context *context = gl::CreateContext(attributes, &result);
    std::snprintf(check, sizeof(check), "a context with %d samples a pixel", samples);
    Report(context != nullptr && gl::MakeCurrent(context), check, gl::DescribeContextResult(result));
    if (context == nullptr)
        return;
    gpu::MemoryStatistics after = gpu::GetMemoryStatistics();
    size_t expected = static_cast<size_t>(WIDTH) * HEIGHT * 4 * static_cast<size_t>(samples) * 2;
    // The GPU started again with one colour buffer: the drawing goes on in it.
    char detail[96];
    std::snprintf(detail, sizeof(detail), "%u KiB more GPU memory, the buffers take %u KiB", static_cast<unsigned>((after.usedBytes - before.usedBytes) / 1024),
                  static_cast<unsigned>(expected / 1024));
    std::snprintf(check, sizeof(check), "%d samples: memory reported", samples);
    Report(after.usedBytes - before.usedBytes >= expected, check, detail);
    GLint value = 0;
    glGetIntegerv(GL_SAMPLE_BUFFERS, &value);
    std::snprintf(check, sizeof(check), "%d samples: GL_SAMPLE_BUFFERS is 1", samples);
    Report(value == 1, check);
    glGetIntegerv(GL_SAMPLES, &value);
    std::snprintf(check, sizeof(check), "%d samples: GL_SAMPLES", samples);
    Report(value == samples, check);
    Report(gl::GetAttributes(context).samples == samples, "the context's attributes say its samples");

    std::snprintf(check, sizeof(check), "%d samples: drawing into the multisampled buffers", samples);
    Running(check);
    DrawEdgeTriangle();
    EdgePixels edges = EdgePixelsRead();
    std::snprintf(detail, sizeof(detail), "%d edge pixels between black and white: %d left, %d right", edges.left + edges.right, edges.left, edges.right);
    std::snprintf(check, sizeof(check), "%d samples: the edge is antialiased in the multisampled buffers", samples);
    Report(edges.left + edges.right >= 10, check, detail);
    std::snprintf(check, sizeof(check), "%d samples: the inside is white", samples);
    CheckRed(check, INSIDE_X, INSIDE_Y, 255);
    std::snprintf(check, sizeof(check), "%d samples: the outside is black", samples);
    CheckRed(check, OUTSIDE_X, OUTSIDE_Y, 0);

    // The swap reduces the samples into the back buffer, the right way up: read it as memory once the GPU is done (xemu
    // writes it back for the fence too).
    std::snprintf(check, sizeof(check), "%d samples: the swap's reduction", samples);
    Running(check);
    const auto *backBuffer = reinterpret_cast<const uint8_t *>(gpu::GetBackBuffer());
    uint32_t pitch = gpu::GetFramebufferPitch();
    gl::SwapBuffers();
    WaitForGpu();
    edges = EdgePixelsInBackBuffer(backBuffer, pitch);
    int inside = BackBufferRed(backBuffer, pitch, INSIDE_X, INSIDE_Y);
    int outside = BackBufferRed(backBuffer, pitch, OUTSIDE_X, OUTSIDE_Y);
    std::snprintf(detail, sizeof(detail), "%d edge pixels between black and white, inside red %d, outside red %d", edges.left + edges.right, inside,
                  outside);
    std::snprintf(check, sizeof(check), "%d samples: the back buffer has the antialiased edge", samples);
    Report(edges.left + edges.right >= 10 && inside > 230 && outside < 25, check, detail);

    // GL_MULTISAMPLE off: every sample of a pixel takes the pixel's coverage, so no edge pixel is between black and white
    // (as a console draws it); xemu ignores the antialiasing control and keeps the edge antialiased.
    glDisable(GL_MULTISAMPLE);
    DrawEdgeTriangle();
    edges = EdgePixelsRead();
    std::snprintf(detail, sizeof(detail), "%d edge pixels between black and white", edges.left + edges.right);
    std::snprintf(check, sizeof(check), "%d samples: GL_MULTISAMPLE off leaves the edge aliased", samples);
    ReportXemuGap(edges.left + edges.right == 0, check, detail, "ignores the antialiasing control");
    glEnable(GL_MULTISAMPLE);

    // The convolution filter keeps a flat area as it is, and the edge antialiased.
    glHint(GL_MULTISAMPLE_FILTER_HINT_NV, GL_NICEST);
    std::snprintf(check, sizeof(check), "%d samples: the convolution filter", samples);
    Running(check);
    DrawEdgeTriangle();
    backBuffer = reinterpret_cast<const uint8_t *>(gpu::GetBackBuffer());
    gl::SwapBuffers();
    WaitForGpu();
    inside = BackBufferRed(backBuffer, pitch, INSIDE_X, INSIDE_Y);
    outside = BackBufferRed(backBuffer, pitch, OUTSIDE_X, OUTSIDE_Y);
    edges = EdgePixelsInBackBuffer(backBuffer, pitch);
    std::snprintf(detail, sizeof(detail), "inside red %d, outside red %d, %d edge pixels", inside, outside, edges.left + edges.right);
    std::snprintf(check, sizeof(check), "%d samples: the convolution filter keeps the inside and outside", samples);
    Report(inside > 230 && outside < 25 && edges.left + edges.right >= 10, check, detail);
    glHint(GL_MULTISAMPLE_FILTER_HINT_NV, GL_DONT_CARE);
    CheckError("no error left", GL_NO_ERROR);
    gl::DestroyContext(context);
}

}  // namespace

int main()
{
    if (!video::SetMode(WIDTH, HEIGHT, 32, video::DEFAULT_REFRESH_HZ))
        return 1;
    gl::ContextAttributes attributes;
    gl::ContextResult result = gl::ContextResult::SUCCESS;
    gl::Context *context = gl::CreateContext(attributes, &result);
    if (context == nullptr || !gl::MakeCurrent(context)) {
        std::printf("gl_shadow_queries: no context: %s\n", gl::DescribeContextResult(result));
        return 1;
    }
    std::printf("gl_shadow_queries: start\n");
    const char *extensions = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
    Report(extensions != nullptr && std::strstr(extensions, "GL_ARB_shadow") != nullptr, "GL_EXTENSIONS lists GL_ARB_shadow");
    TestShadowMap(ShadowMap{"24-bit swizzled 128 x 128", GL_DEPTH_COMPONENT24, GL_TEXTURE_2D, 128, 128});
    TestShadowMap(ShadowMap{"16-bit swizzled 64 x 64", GL_DEPTH_COMPONENT16, GL_TEXTURE_2D, 64, 64});
    TestShadowMap(ShadowMap{"24-bit linear 96 x 64", GL_DEPTH_COMPONENT24, GL_TEXTURE_2D, 96, 64});
    TestShadowMap(ShadowMap{"16-bit rectangle 80 x 48", GL_DEPTH_COMPONENT16, GL_TEXTURE_RECTANGLE_ARB, 80, 48});
    TestOcclusionQueries();
    TestFences();
    gl::DestroyContext(context);
    TestMultisampling(4);
    TestMultisampling(2);
    std::printf("gl_shadow_queries: done, %d passed, %d failed, %d deviations\n", passed, failed, deviations);

    // The scene the title keeps showing: a spinning triangle, 4x multisampled.
    attributes.samples = 4;
    context = gl::CreateContext(attributes, &result);
    if (context == nullptr || !gl::MakeCurrent(context))
        return 1;
    for (int frame = 0;; frame++) {
        ResetState(WIDTH, HEIGHT);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glTranslatef(320.0f, 240.0f, 0.0f);
        glRotatef(static_cast<float>(frame) * 0.5f, 0.0f, 0.0f, 1.0f);
        glBegin(GL_TRIANGLES);
        glColor3f(1.0f, 0.3f, 0.2f);
        glVertex2f(0.0f, 200.0f);
        glColor3f(0.2f, 1.0f, 0.3f);
        glVertex2f(-173.0f, -100.0f);
        glColor3f(0.3f, 0.2f, 1.0f);
        glVertex2f(173.0f, -100.0f);
        glEnd();
        gl::SwapBuffers();
    }
}
