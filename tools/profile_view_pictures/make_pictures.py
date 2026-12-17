#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors
"""Makes the pictures of the profile view that the profiler guide and the perf_profiler samples show.

For each sample's shipped captures (captures/before.xprof and after.xprof) this runs render.js, which draws the
view's own canvases outside VS Code, then stacks crops of them into view_before.png and view_after.png in the
sample's folder, and makes sdk/docs/images/profiler_view.png for the guide. The crops are the view's drawing,
unchanged; this script adds only the dark background the view has in VS Code, the grey caption strips and the
orange numbers the READMEs explain. Run it again after a change to the view or to a capture, look at each picture,
and move a number that no longer sits on what its README line describes (the tables below).

    make_pictures.py [SAMPLE ... | guide]      every sample and the guide when none is named

Needs node, tsc, Pillow, and jsdom and @napi-rs/canvas in this folder: see README.md."""
import concurrent.futures
import pathlib
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SAMPLES = ROOT / "sdk" / "samples" / "perf_profiler"
WORK = ROOT / "build" / "profile_view_pictures"
WIDTH = 1040
BACK = (31, 31, 31)
STRIP = (48, 48, 48)
MARK = (255, 170, 0)
# The stretch of the timeline each sample's zoomed crop shows, in milliseconds (a sample not listed has none).
ZOOMS = {"cpu_hot_function": (1000, 1110), "draw_calls": (1000, 1110), "gpu_overdraw": (1000, 1110),
         "audio_thread": (1000, 1200), "file_stalls": (2090, 2200), "cache_misses": (1000, 1110),
         "nv2a_pipeline": (1000, 1110)}


def font(names, size):
    for name in names:
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            continue
    return ImageFont.load_default()


BOLD = font(["Inter-Bold.otf", "DejaVuSans-Bold.ttf"], 12)
CAPTION = font(["Inter-SemiBoldItalic.otf", "DejaVuSans-Oblique.ttf"], 12)


def render(sample, state, zoom):
    """One run of render.js; its canvases are transparent, so each is put on the view's dark background."""
    folder = WORK / (f"{sample}_{state}" + ("_zoom" if zoom else ""))
    command = ["node", str(HERE / "render.js"), str(SAMPLES / sample / "captures" / f"{state}.xprof"), str(folder),
               "--width", str(WIDTH)]
    if zoom:
        command += ["--zoom", str(zoom[0]), str(zoom[1])]
    subprocess.run(command, check=True, capture_output=True)
    for path in folder.glob("*.png"):
        if path.stem.endswith("_d"):
            continue
        image = Image.open(path).convert("RGBA")
        back = Image.new("RGBA", image.size, BACK + (255,))
        back.alpha_composite(image)
        back.convert("RGB").save(folder / f"{path.stem}_d.png")


def figure(out, parts, callouts):
    crops = []
    for path, box, caption in parts:
        image = Image.open(WORK / path).convert("RGB")
        if box:
            box = (box[0], box[1], min(box[2], image.size[0]), min(box[3], image.size[1]))
            image = image.crop(box)
        crops.append((image, box or (0, 0), caption))
    height = sum(image.size[1] + 24 + 6 for image, _, _ in crops)
    sheet = Image.new("RGB", (WIDTH, height), BACK)
    draw = ImageDraw.Draw(sheet)
    tops = []
    y = 0
    for image, box, caption in crops:
        draw.rectangle((0, y, WIDTH, y + 23), fill=STRIP)
        draw.text((10, y + 5), caption, font=CAPTION, fill=(210, 210, 210))
        y += 24
        left = (WIDTH - image.size[0]) // 2 if image.size[0] < WIDTH else 0
        sheet.paste(image, (left, y))
        tops.append((left - box[0], y - box[1]))
        y += image.size[1] + 6
    for part, x, y, number in callouts:
        cx, cy = tops[part][0] + x, tops[part][1] + y
        draw.ellipse((cx - 11, cy - 11, cx + 11, cy + 11), fill=BACK)
        draw.ellipse((cx - 9, cy - 9, cx + 9, cy + 9), fill=MARK)
        label = str(number)
        width = draw.textlength(label, font=BOLD)
        draw.text((cx - width / 2, cy - 7), label, font=BOLD, fill=(0, 0, 0))
    sheet.save(out, optimize=True)
    print(out.relative_to(ROOT), sheet.size)


# Each picture: its file, the crops it stacks (render folder and canvas, the box cut from it, the caption), and the
# numbers on it (which crop, x and y in that canvas, the number).
T = "canvas_d.png"
F = "flameCanvas_d.png"
N = "nv2aCanvas_d.png"

FIGURES = {
    "cpu_hot_function": [
        ("view_before.png", [
            ("cpu_hot_function_before_zoom/" + T, (0, 0, 1040, 172), "Before: timeline, zoomed to three frames"),
            ("cpu_hot_function_before/" + F, (0, 0, 1016, 128), "Before: flame graph of the CPU samples (width is time)")],
         [(0, 432, 32, 1), (0, 436, 110, 2), (1, 232, 71, 3), (1, 112, 87, 4)]),
        ("view_after.png", [
            ("cpu_hot_function_after_zoom/" + T, (0, 0, 1040, 140), "After: the same zoom"),
            ("cpu_hot_function_after/" + F, (0, 0, 1016, 100), "After: flame graph")],
         [(0, 312, 18, 1), (1, 720, 71, 2)]),
    ],
    "draw_calls": [
        ("view_before.png", [
            ("draw_calls_before_zoom/" + T, (0, 0, 1040, 185), "Before: timeline, zoomed to three frames"),
            ("draw_calls_before/" + N, (0, 0, 1016, 150), "Before: NV2A pipeline panel, the costliest call site")],
         [(0, 366, 18, 1), (0, 476, 110, 2), (0, 226, 146, 3), (1, 500, 14, 4)]),
        ("view_after.png", [
            ("draw_calls_after_zoom/" + T, (0, 0, 1040, 150), "After: the same zoom"),
            ("draw_calls_after/" + N, (0, 0, 1016, 150), "After: NV2A pipeline panel")],
         [(0, 372, 18, 1), (0, 226, 146, 2), (1, 500, 14, 3)]),
    ],
    "gpu_overdraw": [
        ("view_before.png", [
            ("gpu_overdraw_before_zoom/" + T, (0, 0, 1040, 150), "Before: timeline, zoomed to three frames"),
            ("gpu_overdraw_before/" + N, (0, 0, 1016, 150), "Before: NV2A pipeline panel, the costliest call site")],
         [(0, 470, 18, 1), (0, 760, 52, 2), (0, 610, 82, 3), (1, 720, 14, 4), (1, 440, 112, 5)]),
        ("view_after.png", [
            ("gpu_overdraw_after_zoom/" + T, (0, 0, 1040, 110), "After: the same zoom"),
            ("gpu_overdraw_after/" + N, (0, 0, 1016, 150), "After: NV2A pipeline panel")],
         [(0, 372, 18, 1), (0, 226, 52, 2), (1, 720, 14, 3)]),
    ],
    "audio_thread": [
        ("view_before.png", [
            ("audio_thread_before_zoom/" + T, (0, 0, 1040, 250), "Before: timeline, zoomed to 200 ms")],
         [(0, 300, 18, 1), (0, 430, 137, 2), (0, 200, 188, 3), (0, 472, 214, 4)]),
        ("view_after.png", [
            ("audio_thread_after_zoom/" + T, (0, 0, 1040, 262), "After: the same zoom")],
         [(0, 470, 137, 1), (0, 200, 202, 2), (0, 472, 228, 3)]),
    ],
    "file_stalls": [
        ("view_before.png", [
            ("file_stalls_before/" + T, (0, 0, 1040, 110), "Before: the whole capture"),
            ("file_stalls_before_zoom/" + T, (0, 0, 1040, 165), "Before: zoomed to the second long frame")],
         [(0, 534, 14, 1), (1, 586, 18, 2), (1, 600, 68, 3), (1, 703, 100, 4), (1, 620, 152, 5)]),
        ("view_after.png", [
            ("file_stalls_after/" + T, (0, 0, 1040, 110), "After: the whole capture"),
            ("file_stalls_after_zoom/" + T, (0, 0, 1040, 100), "After: the same zoom")],
         [(0, 534, 14, 1), (1, 226, 82, 2)]),
    ],
    "memory": [
        ("view_before.png", [
            ("memory_before/" + T, (0, 0, 1040, 500), "Before: the whole capture")],
         [(0, 226, 30, 1), (0, 560, 172, 2), (0, 560, 340, 3), (0, 620, 470, 4)]),
        ("view_after.png", [
            ("memory_after/" + T, (0, 0, 1040, 464), "After: the whole capture")],
         [(0, 560, 172, 1), (0, 560, 340, 2)]),
    ],
    "cache_misses": [
        ("view_before.png", [
            ("cache_misses_before_zoom/" + T, (0, 0, 1040, 200), "Before: timeline, zoomed to three frames"),
            ("cache_misses_before/" + F, (0, 0, 1016, 128), "Before: flame graph of the CPU samples")],
         [(0, 372, 18, 1), (0, 480, 150, 2), (0, 226, 118, 3), (1, 330, 71, 4)]),
        ("view_after.png", [
            ("cache_misses_after_zoom/" + T, (0, 0, 1040, 190), "After: the same zoom"),
            ("cache_misses_after/" + F, (0, 0, 1016, 100), "After: flame graph")],
         [(0, 312, 18, 1), (1, 330, 71, 2)]),
    ],
    "nv2a_pipeline": [
        ("view_before.png", [
            ("nv2a_pipeline_before_zoom/" + T, (0, 0, 1040, 118), "Before: timeline, zoomed to three frames"),
            ("nv2a_pipeline_before/" + N, (0, 0, 1016, 300), "Before: NV2A pipeline panel, one card per call site")],
         [(0, 590, 18, 1), (0, 520, 68, 2), (0, 930, 98, 3), (1, 760, 29, 4), (1, 590, 47, 5), (1, 440, 67, 6), (1, 700, 90, 7), (1, 470, 164, 8)]),
        ("view_after.png", [
            ("nv2a_pipeline_after_zoom/" + T, (0, 0, 1040, 110), "After: the same zoom"),
            ("nv2a_pipeline_after/" + N, (0, 0, 1016, 300), "After: NV2A pipeline panel")],
         [(0, 372, 18, 1), (1, 590, 47, 2), (1, 440, 67, 3), (1, 700, 90, 4)]),
    ],
}

GUIDE = ([("cpu_hot_function_before/" + T, (0, 0, 1040, 470),
           "The profile view: a capture of the CPU hot function sample, six seconds on the timeline")],
         [(0, 215, 30, 1), (0, 215, 52, 2), (0, 215, 126, 3), (0, 215, 156, 4), (0, 215, 196, 5), (0, 215, 250, 6),
          (0, 215, 418, 7)])

if __name__ == "__main__":
    wanted = sys.argv[1:] or list(FIGURES) + ["guide"]
    samples = [name for name in wanted if name != "guide"]
    unknown = [name for name in samples if name not in FIGURES]
    if unknown:
        sys.exit(f"no such sample: {', '.join(unknown)}")
    subprocess.run(["tsc", "-p", str(HERE)], check=True)
    jobs = {(sample, state, zoom) for sample in samples for state in ("before", "after")
            for zoom in {None, ZOOMS.get(sample)}}
    if "guide" in wanted:
        jobs.add(("cpu_hot_function", "before", None))
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for job in [pool.submit(render, *job) for job in sorted(jobs, key=str)]:
            job.result()
    for sample in samples:
        for name, parts, callouts in FIGURES[sample]:
            figure(SAMPLES / sample / name, parts, callouts)
    if "guide" in wanted:
        figure(ROOT / "sdk" / "docs" / "images" / "profiler_view.png", *GUIDE)
