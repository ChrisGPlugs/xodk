// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The HUD's glyph atlas and drawing (hud.hpp). Each glyph is rendered by SDL_ttf on its own (white, its coverage in
// alpha) and packed in rows into a 512 x 256 texture; text is one quad per glyph, all in one draw.

#include "hud.hpp"

#include <GL/glext.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_ttf.h>
#include <algorithm>
#include <cmath>
#include <vector>

#include "procedural_textures.hpp"

namespace neon_alley {

namespace {

constexpr int ATLAS_WIDTH = 512;
constexpr int ATLAS_HEIGHT = 256;
// The text's size: this many points at 720 lines, scaled with the screen's height.
constexpr float POINTS_AT_720 = 22.0f;

// Copies a glyph's coverage (its alpha) into the atlas at (left, top), white.
void CopyGlyph(std::vector<uint8_t> &texels, SDL_Surface *glyph, int left, int top)
{
    SDL_Surface *converted = SDL_ConvertSurface(glyph, SDL_PIXELFORMAT_RGBA32);
    if (converted == nullptr)
        return;
    for (int y = 0; y < converted->h && top + y < ATLAS_HEIGHT; y++) {
        const uint8_t *row = static_cast<const uint8_t *>(converted->pixels) + static_cast<ptrdiff_t>(y) * converted->pitch;
        for (int x = 0; x < converted->w && left + x < ATLAS_WIDTH; x++) {
            uint8_t *texel = &texels[static_cast<size_t>(((top + y) * ATLAS_WIDTH + left + x) * 4)];
            texel[0] = 255;
            texel[1] = 255;
            texel[2] = 255;
            texel[3] = row[x * 4 + 3];
        }
    }
    SDL_DestroySurface(converted);
}

}  // namespace

bool CreateHud(Hud &hud, int screenWidth, int screenHeight)
{
    hud = {};
    hud.screenWidth = screenWidth;
    hud.screenHeight = screenHeight;
    TTF_Font *font = OpenEmbeddedFont(std::round(POINTS_AT_720 * static_cast<float>(screenHeight) / 720.0f));
    if (font == nullptr)
        return false;
    std::vector<uint8_t> texels(static_cast<size_t>(ATLAS_WIDTH * ATLAS_HEIGHT * 4));
    hud.lineHeight = TTF_GetFontHeight(font);
    int penX = 0;
    int penY = 0;
    for (char character = FIRST_GLYPH; character <= LAST_GLYPH; character++) {
        Glyph &glyph = hud.glyphs[static_cast<size_t>(character - FIRST_GLYPH)];
        SDL_Surface *surface = TTF_RenderGlyph_Blended(font, static_cast<Uint32>(character), SDL_Color{255, 255, 255, 255});
        if (surface == nullptr)
            continue;
        if (penX + surface->w > ATLAS_WIDTH) {
            penX = 0;
            penY += hud.lineHeight + 1;
        }
        CopyGlyph(texels, surface, penX, penY);
        glyph = Glyph{penX, penY, surface->w, surface->h};
        penX += surface->w + 1;
        SDL_DestroySurface(surface);
    }
    TTF_CloseFont(font);

    glGenTextures(1, &hud.texture);
    glBindTexture(GL_TEXTURE_2D, hud.texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, ATLAS_WIDTH, ATLAS_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
    return true;
}

void DestroyHud(Hud &hud)
{
    glDeleteTextures(1, &hud.texture);
    hud = {};
}

void BeginOverlay(const Hud &hud)
{
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, hud.screenWidth, hud.screenHeight, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void EndOverlay()
{
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_TEXTURE_2D);
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
}

void DrawPanel(float x, float y, float width, float height, Vector3 color, float alpha)
{
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_TEXTURE_2D);
    glColor4f(color.x, color.y, color.z, alpha);
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x, y + height);
    glVertex2f(x + width, y + height);
    glVertex2f(x + width, y);
    glEnd();
}

float MeasureText(const Hud &hud, const char *text, float scale)
{
    float width = 0.0f;
    for (const char *character = text; *character != '\0'; character++) {
        if (*character >= FIRST_GLYPH && *character <= LAST_GLYPH)
            width += static_cast<float>(hud.glyphs[static_cast<size_t>(*character - FIRST_GLYPH)].width) * scale;
    }
    return width;
}

float DrawText(const Hud &hud, float x, float y, const char *text, Vector3 color, float scale)
{
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, hud.texture);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glColor4f(color.x, color.y, color.z, 1.0f);
    float penX = x;
    glBegin(GL_QUADS);
    for (const char *character = text; *character != '\0'; character++) {
        if (*character < FIRST_GLYPH || *character > LAST_GLYPH)
            continue;
        const Glyph &glyph = hud.glyphs[static_cast<size_t>(*character - FIRST_GLYPH)];
        float left = static_cast<float>(glyph.x) / ATLAS_WIDTH;
        float right = static_cast<float>(glyph.x + glyph.width) / ATLAS_WIDTH;
        float top = static_cast<float>(glyph.y) / ATLAS_HEIGHT;
        float bottom = static_cast<float>(glyph.y + glyph.height) / ATLAS_HEIGHT;
        float width = static_cast<float>(glyph.width) * scale;
        float height = static_cast<float>(glyph.height) * scale;
        glTexCoord2f(left, top);
        glVertex2f(penX, y);
        glTexCoord2f(left, bottom);
        glVertex2f(penX, y + height);
        glTexCoord2f(right, bottom);
        glVertex2f(penX + width, y + height);
        glTexCoord2f(right, top);
        glVertex2f(penX + width, y);
        penX += width;
    }
    glEnd();
    return penX - x;
}

}  // namespace neon_alley
