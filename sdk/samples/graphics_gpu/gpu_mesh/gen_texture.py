# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors

"""Generate the gpu_mesh sample's texture (texture.h): 256 x 256 RGBA brushed steel, made here from seeded noise, so the
sample carries no picture from elsewhere. Horizontal streaks of varying brightness over a fine grain, a slow vertical
sheen and a faint warm tint, the way brushed metal catches a light.

usage: python3 gen_texture.py [OUT]   (default "texture.h"; needs numpy)
"""
import sys
import numpy as np

OUT = sys.argv[1] if len(sys.argv) > 1 else "texture.h"
SIZE = 256
SEED = 2026


def smooth_noise(random, height, width, cells_down, cells_across):
    """Value noise: a coarse grid of random levels, bilinearly interpolated, repeating across the texture."""
    grid = random.random((cells_down, cells_across))
    y = np.linspace(0, cells_down, height, endpoint=False)
    x = np.linspace(0, cells_across, width, endpoint=False)
    y0, x0 = np.floor(y).astype(int), np.floor(x).astype(int)
    fy, fx = (y - y0)[:, None], (x - x0)[None, :]
    y1, x1 = (y0 + 1) % cells_down, (x0 + 1) % cells_across
    top = grid[y0][:, x0] * (1 - fx) + grid[y0][:, x1] * fx
    bottom = grid[y1][:, x0] * (1 - fx) + grid[y1][:, x1] * fx
    return top * (1 - fy) + bottom * fy


def main():
    random = np.random.default_rng(SEED)
    # Streaks: noise stretched along x (few cells across, many down), at two scales.
    streaks = 0.65 * smooth_noise(random, SIZE, SIZE, 128, 4) + 0.35 * smooth_noise(random, SIZE, SIZE, 48, 2)
    grain = random.random((SIZE, SIZE))
    sheen = 0.5 + 0.5 * np.cos(np.linspace(0, 2 * np.pi, SIZE))[:, None]
    level = 0.62 + 0.2 * streaks + 0.05 * grain + 0.1 * sheen
    level = np.clip(level, 0, 1)
    red = np.clip(level * 1.02 + 0.01, 0, 1)
    green = level
    blue = np.clip(level * 0.94, 0, 1)
    rgba = np.stack([red, green, blue, np.ones_like(level)], axis=-1)
    texels = (rgba * 255 + 0.5).astype(np.uint8).reshape(-1, 4)
    with open(OUT, "w") as out:
        out.write(f"const unsigned int texture_width = {SIZE};\nconst unsigned int texture_height = {SIZE};\n")
        out.write(f"const unsigned int texture_pitch = {SIZE * 4};\nconst unsigned char texture_rgba[] = {{\n")
        for r, g, b, a in texels:
            out.write(f"\t0x{r:02x}, 0x{g:02x}, 0x{b:02x}, 0x{a:02x},\n")
        out.write("};\n")
    print(f"{OUT}: {SIZE} x {SIZE} brushed steel, seed {SEED}")


main()
