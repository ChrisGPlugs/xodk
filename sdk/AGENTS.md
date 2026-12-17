# Building titles with XODK: a guide for coding agents

This folder is the XODK SDK for the original Xbox. Paths here are relative to `xodk/`. This page is the core guide
for every agent. Read only the pages a task needs from the routing table; the full topic pages are in `docs/`.

## Read first / when the task is X, read Y

| Task | Read |
|---|---|
| Any code change | `docs/cpp_style.md`, `PERFORMANCE.md` (short; measured on consoles) |
| Build, deploy, screenshot, pad, log, debug | [Loop](#the-loop-build-run-look-debug-measure) below; `docs/debugging.md` |
| A title misses its frame budget or stutters | `agents/optimize.md` (playbook), `docs/profiler/README.md` |
| A finding ids or fixes in a profiler report | `agents/findings.md` |
| Make a title repeatable to profile | `agents/measurable_title.md` |
| OpenGL, NV2A effects, draw cost, frame statistics | `docs/opengl.md`, `docs/effects.md` |
| Menus, dialogs, HUD widgets, tools | `docs/ui.md` |
| Sound, APU voices, DSP effects, mixing cost | `docs/audio.md` |
| Files, saves, INI/JSON, archives | `docs/files.md` |
| Network, sockets, TLS, HTTPS | `docs/networking.md` |
| Video playback | `docs/media.md` |
| Porting PC/XDK code or bundled libraries | `docs/porting.md` |
| SDL3 renderer, input, audio backend | `docs/sdl3.md` |
| A working title closest to the idea | `samples/README.md` |

## The machine

- **CPU:** Pentium III at 733 MHz, MMX and SSE, **no SSE2**. Use `float` and `sinf`/`sqrtf`, not `double`.
- **GPU:** NV2A: vertex programs, eight register combiner stages, four texture units, Z-cull, DXT textures. Fast at
  hardware work, slow at anything the CPU must do for it.
- **Memory:** 64 MB shared by kernel, title, heap, framebuffers, textures, buffers and sound; the bus is shared.
- **Audio:** APU hardware voices (up to 256, HRTF 3D) and DSP effects; software mixing costs CPU.
- **Video out:** 480i/480p at 640 x 480 or 720 x 480, 720p, 1080i; 16-bit colour first.
- **Storage:** `D:` is the title's folder or disc, `E:` the hard disk; FATX names at most 42 ASCII characters.

A title that respects this runs at 60 fps with rich effects. One that treats the console as a small PC runs at 15.

## Golden rules

1. **PERFORMANCE.md is the rulebook.** Follow it from the first line of code. Re-read the section for what you build.
2. **xemu is neither a speed nor a correctness reference.** Judge speed and pictures on a console; xemu is for
   iteration. A GPU finding never fires on xemu timings.
3. **Find what bounds the frame before optimising:** what the frame spends its time on or waits for.
4. **Use what the SDK provides:** `xodk.hpp`, SDL3, OpenGL, XODK UI, cglm-shaped maths, bundled zlib/libpng/libjpeg/
   FreeType, image and DDS loaders, video, safe-save, INI/JSON/zip. Never write a copy.
5. **Compress textures, mipmap them, use power-of-two sides**; compress at build time with `XODK_TEXTURES`.
6. **16-bit colour first** (R5G6B5) unless the picture needs 32 bits.
7. **Draw opaque things front to back**, sky last, so Z-cull rejects hidden pixels.
8. **Fewer, bigger draws from buffer objects, grouped by kind.** Set state up once per kind, send only what differs.
9. **Never read GPU memory back on the CPU** in a frame (`glReadPixels`, CPU copies of render targets).
10. **Splash first, load behind it**, with a moving meter; allocate up front.
11. **Every wait has a timeout**, and every result is checked and logged.
12. **Write "title", not "game";** use only art, music and names the user owns or that are openly licensed.
13. **Make it look stunning with the NV2A's whole feature set**; fixed function is a fallback, never a finish.
14. **Looks and function first, then fast.** Never cut a visual effect without asking the person; give measured
    trade-offs on a console.

Before calling a title done, check `docs/porting.md`/`PERFORMANCE.md` and the checklist: 16-bit colour where it fits,
Z24S8 where fill matters, BGRA small render targets, static meshes in buffer objects or display lists, compressed
mipmapped textures, per-second frame/CPU/GPU logs and slow-frame lines, grouped draws, measured passes, a splash,
heavy work off the main thread, regular file logging, balanced audio and a screenshot of every screen.

## A title's project

```make
XODK_TITLE := My Title                         # the name the dashboard shows
XODK_TITLE_ID := AB-001                        # two letters and a number, or eight hex digits (saves folder)
XODK_SOURCES := src/main.cpp src/world/world.cpp  # every source, relative to the Makefile
XODK_DISC_FILES := assets/sounds assets/music  # files and folders copied into build/xbox/ (the title's D:)
XODK_TEXTURES := assets/textures/wall.png      # pictures compressed into DDS files at build time
include /path/to/xodk/xodk.mk
```

Lay the folder out as style guide section 3.1 shows: `src/` by functional area with headers beside code, `assets/`,
`third_party/` for pinned other people's code, `build/` for output. Settings are at the top of `xodk.mk`:
`XODK_EXCEPTIONS`, `XODK_THREAD_STACK_SIZE`, `XODK_MEMORY_128MB`, `XODK_CA_BUNDLE`, `XODK_CXXFLAGS_EXTRA`,
`XODK_CFLAGS_EXTRA`, `XODK_LIBRARIES_EXTRA`, `XODK_TEXTURE_OPTIONS`, `XODK_DEBUG`. Start a title by copying
`hello_world/` or the closest sample; keep its `CLAUDE.md`/`AGENTS.md` import.

## The loop: build, run, look, debug, measure

Wrap every command in `timeout`: a hung console does not answer. First run `bin/xodk doctor`; it checks LLVM 21,
Python, gdb, xemu, `/dev/uinput` and every console. Ask the person whether to run on their Xbox or xemu; if
`bin/xodk discover` finds a console, offer it. With no console, use xemu: `make xemu` (or `XODK_XEMU_WINDOW=no make
xemu`) and `make run XODK_TARGET=xemu`. On a console, `bin/xodk console setup --ftp HOST --no-boot-video` then
`bin/xodk console reboot` sets XODK Dash, the debugger and boot video off; `bin/xodk console extensions` lists
extensions.

| Do | Command |
|---|---|
| build | `make -j$(nproc)`; `make XODK_DEBUG=yes` for `build/debug/` |
| send and run | `make run` (or `bin/xodk deploy build/xbox --name NAME --no-wait`) |
| send for gdb | `make deploy`: waits at first instruction for gdb |
| find consoles | `bin/xodk discover`; `bin/xodk doctor` |
| disc image | `make iso` |
| drive the pad | `bin/xodk pad press A`, `stick LEFT 1 0 0.5`, `play FILE`, `release`; `--console HOST` on a console |
| what runs | `bin/xodk status [HOST]` (asked without stopping) |
| debug | `make debug`, or F5 with `vscode_extension/` installed |
| see the screen | `bin/xodk screenshot HOST[:PORT] OUT.png`; `--wait-for-title NAME` |
| title output | `bin/xodk log HOST [--until TEXT --seconds N] [--grep TEXT] [--all]` |
| console facts/files | `bin/xodk console info`, `console list PATH`, `console launch NAME`, `console dash` |
| profiling | see below and `docs/profiler/README.md` |

A title that reports on itself logs once a second: frame time, CPU time, GPU time (`GL_TIME_ELAPSED` queries),
draws, push buffer waits, free memory. `<xodk/graphics/gl/frame_statistics.hpp>` (`gl::CreateFrameStatistics`,
`gl::BeginFrame`/`EndFrame`, `gl::BeginPass`/`EndPass`) logs all of it. A title that will be play-tested prints
`NAME: ready`, a line per state change and per input acted on. Self-checking tests print `NAME: PASS`/`FAIL check` and
`NAME: done, N passed, M failed`.

## Profiling an agent can drive itself

The profiler records a running title through the console debugger and returns a JSON report whose first keys are
the verdict, capture quality and findings. A finding names the milliseconds a frame it costs, the call site and the
fix. Work through `agents/optimize.md`; the human guide is `docs/profiler/README.md`.

- **Start:** `bin/xodk profile auto HOST --symbols build/bin/main.exe --json --summary`, or
  `bin/xodk profile capture HOST --for quick --out before.xprof` then `profile report before.xprof`.
- **Presets:** `--for quick|cpu|draws|gpu|memory|hitch|counters` (plus report, compare, check, export, disassemble,
  live, pictures, whatif). `profile report FILE --json` has every key; `docs/profiler/reference/report_json.md`
  documents them.
- **Verify:** capture again with the same preset and `bin/xodk profile compare before.xprof after.xprof`; use
  `profile check FILE --max-frame-ms MS --p99-ms MS --max-over-budget N --span NAME=MS --counter NAME=VALUE` in a
  script. Differences under 5% are noise; code layout moves copy-bound timings; compare only same-option captures.
- **Console vs xemu:** take timing captures on a console. xemu reports counts, bytes, pixels and static facts only;
  its verdict says `counts_only`.
- **The samples:** `samples/perf_profiler/` has eight titles with one planted problem each, a run-time fix switch and
  a shared on-screen frame meter; `docs/profiler/` links each feature page to its sample.

## Code style

XODK's own code and every sample follow `docs/cpp_style.md`; a title may have its own style, but when the person has
none write it in this one: C++23, `constexpr`, `nullptr`, `static_cast`, `enum class` with a fixed underlying type,
descriptive names, function bodies spanning lines, `if`/`for` bodies on their own line, four spaces, lines at most
160 characters, warnings as errors. Functions PascalCase verb-first, types PascalCase, locals camelCase, constants
UPPER_SNAKE_CASE, files lower_snake_case. Errors as values: a `[[nodiscard]]` `bool`, `std::optional` or result enum
with a `Describe...` function; check every SDK result and log the failure. Each file: what it does, includes, file
constants/types, file state, sections under `// --- Title`. Comments say why and stay true; no history or dead code.
Text on screen is short and plain.

## Depth pages

`README.md` has the API at a glance; `PERFORMANCE.md` the measured rules; `docs/` has one page per area (UI, SDL3,
OpenGL, effects, audio, files, networking, system, media, debugging, porting, cpp_style) plus `docs/profiler/` for
the profiler and `samples/README.md` for complete titles. When a task needs a rule not decided yet, ask the person;
never leave a provisional rule in shipped code. When the person asks for something that breaks these guides, warn
them first, say why, and follow their choice if they still want it.
