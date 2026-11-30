#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors

# Writes the files tests/sdl_libraries embeds into data/: the test image (8 x 8, red, green, blue and white quarters) in
# every format SDL_image loads but cannot save (QOI, SVG, XPM, PCX, LBM, PNM, XCF, XV), and a one-second 440 Hz tone as
# WAV and Ogg Vorbis. Needs Pillow, ffmpeg (with libvorbis) and gimp-console (for XCF). Run it once; the files are kept.
#
#     python3 -I tests/sdl_libraries/make_test_data.py

import math
import os
import struct
import subprocess
import sys
import tempfile
import wave

from PIL import Image

SIZE = 8
RED = (255, 0, 0)
GREEN = (0, 255, 0)
BLUE = (0, 0, 255)
WHITE = (255, 255, 255)
PALETTE = [RED, GREEN, BLUE, WHITE]
TONE_HZ = 440
TONE_RATE = 22050
TIMEOUT_SECONDS = 120


def colour_index(x, y):
    """The palette index of pixel (x, y): red top left, green top right, blue bottom left, white bottom right."""
    return (1 if x >= SIZE // 2 else 0) + (2 if y >= SIZE // 2 else 0)


def pixels():
    return [PALETTE[colour_index(x, y)] for y in range(SIZE) for x in range(SIZE)]


def write_qoi(path):
    # QOI: header, then one QOI_OP_RGB chunk per pixel, then the end marker.
    data = bytearray(b'qoif' + struct.pack('>IIBB', SIZE, SIZE, 3, 0))
    for red, green, blue in pixels():
        data += bytes([0xFE, red, green, blue])
    data += bytes(7) + b'\x01'
    open(path, 'wb').write(data)


def write_svg(path):
    rectangles = ''.join(
        f'<rect x="{x}" y="{y}" width="4" height="4" fill="#{r:02x}{g:02x}{b:02x}"/>'
        for (x, y), (r, g, b) in zip([(0, 0), (4, 0), (0, 4), (4, 4)], PALETTE))
    open(path, 'w').write(f'<svg xmlns="http://www.w3.org/2000/svg" width="8" height="8" viewBox="0 0 8 8">{rectangles}</svg>\n')


def write_xpm(path):
    symbols = 'rgbw'
    lines = ['/* XPM */', 'static char *test[] = {', f'"{SIZE} {SIZE} 4 1",']
    lines += [f'"{symbol} c #{r:02X}{g:02X}{b:02X}",' for symbol, (r, g, b) in zip(symbols, PALETTE)]
    lines += ['"' + ''.join(symbols[colour_index(x, y)] for x in range(SIZE)) + '",' for y in range(SIZE)]
    lines[-1] = lines[-1].rstrip(',')
    lines.append('};')
    open(path, 'w').write('\n'.join(lines) + '\n')


def write_lbm(path):
    # IFF ILBM: two uncompressed bitplanes, each row padded to 16 bits.
    header = struct.pack('>HHhhBBBBHBBhh', SIZE, SIZE, 0, 0, 2, 0, 0, 0, 0, 1, 1, SIZE, SIZE)
    colours = b''.join(bytes(colour) for colour in PALETTE)
    body = bytearray()
    for y in range(SIZE):
        for plane in range(2):
            bits = 0
            for x in range(SIZE):
                bits = (bits << 1) | ((colour_index(x, y) >> plane) & 1)
            body += bytes([bits, 0])
    chunks = b'ILBM'
    for name, content in ((b'BMHD', header), (b'CMAP', colours), (b'BODY', bytes(body))):
        chunks += name + struct.pack('>I', len(content)) + content + (b'\x00' if len(content) % 2 else b'')
    open(path, 'wb').write(b'FORM' + struct.pack('>I', len(chunks)) + chunks)


def write_xv(path):
    # XV thumbnail: "P7 332", comments, the size, then one byte per pixel, RRRGGGBB.
    data = b'P7 332\n#XVVERSION:Version 2.28  Rev: 9/26/92\n#END_OF_COMMENTS\n8 8 255\n'
    data += bytes(((r >> 5) << 5) | ((g >> 5) << 2) | (b >> 6) for r, g, b in pixels())
    open(path, 'wb').write(data)


def write_xcf(path, png_path):
    script = (f'(let* ((image (car (file-png-load RUN-NONINTERACTIVE "{png_path}" "{png_path}")))'
              f' (drawable (car (gimp-image-get-active-layer image))))'
              f' (gimp-xcf-save RUN-NONINTERACTIVE image drawable "{path}" "{path}") (gimp-quit 0))')
    subprocess.run(['gimp-console', '-i', '-n', '-d', '-f', '-b', script], check=True, timeout=TIMEOUT_SECONDS,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def write_wav(path):
    samples = [int(12000 * math.sin(2 * math.pi * TONE_HZ * index / TONE_RATE)) for index in range(TONE_RATE)]
    with wave.open(path, 'wb') as tone:
        tone.setnchannels(1)
        tone.setsampwidth(2)
        tone.setframerate(TONE_RATE)
        tone.writeframes(struct.pack(f'<{len(samples)}h', *samples))


def main():
    data = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'data')
    os.makedirs(data, exist_ok=True)
    image = Image.new('RGB', (SIZE, SIZE))
    image.putdata(pixels())
    image.convert('P', palette=Image.ADAPTIVE, colors=4).save(os.path.join(data, 'test.pcx'))
    image.save(os.path.join(data, 'test.ppm'))
    write_qoi(os.path.join(data, 'test.qoi'))
    write_svg(os.path.join(data, 'test.svg'))
    write_xpm(os.path.join(data, 'test.xpm'))
    write_lbm(os.path.join(data, 'test.lbm'))
    write_xv(os.path.join(data, 'test.xv'))
    with tempfile.TemporaryDirectory() as scratch:
        png_path = os.path.join(scratch, 'test.png')
        image.save(png_path)
        write_xcf(os.path.join(data, 'test.xcf'), png_path)
    write_wav(os.path.join(data, 'tone.wav'))
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', os.path.join(data, 'tone.wav'), '-c:a', 'libvorbis', '-q:a', '2',
                    os.path.join(data, 'tone.ogg')], check=True, timeout=TIMEOUT_SECONDS)
    return 0


if __name__ == '__main__':
    sys.exit(main())
