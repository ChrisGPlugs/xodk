# XODK SDK

| Folder | Holds |
|---|---|
| `xodk/` | **The SDK:** headers, libraries, tools, samples and docs. Start with `xodk/README.md`. |
| `vscode_extension/` | **VS Code extension:** `xodk.vsix`, for debugging on consoles and in xemu. |
| `hello_world/` | **Hello World:** the smallest title, ready to build. |

## Install (Ubuntu 26.04)

```
sudo apt install clang-21 lld-21 llvm-21 make python3 binutils gdb-multiarch
```

- **clang, lld, llvm:** the compiler (LLVM 21)
- **make, python3:** the build
- **binutils, gdb-multiarch:** debugging (`main.elf` and gdb)

Other Linux: unpack LLVM 21.1.8 to `/opt/llvm-21.1.8`, or set `XODK_LLVM` to the folder holding `bin/clang`.

## Build Hello World

1. `cd hello_world && make`
2. Run `build/xbox/default.xbe` on a console, or `make iso` and run `build/Hello_World/Hello_World.iso` in xemu.

Copy `hello_world/` anywhere to start your own title; point its `include` line at `xodk/xodk.mk`.

## Debug with VS Code

1. `code --install-extension vscode_extension/xodk.vsix` (brings Microsoft's C/C++ extension with it)
2. Reload VS Code: **XODK Consoles** appears in Run and Debug.
3. `cd hello_world && make vscode`, then open `hello_world/` in VS Code.
4. Pick a console in **XODK Consoles** and press **F5**: build, deploy, stop at your breakpoints.

Consoles need OXOS with its debugger (`oxos_gdb`); set-up for consoles and xemu: `xodk/docs/debugging.md`.

## Coding agents

`AGENTS.md` at the root of the zip points at `xodk/AGENTS.md`, the core guide for AI coding agents (`xodk/CLAUDE.md`
imports it for Claude Code): the console, the build, run, debug and measure loop, the rules that keep titles fast
(`xodk/PERFORMANCE.md`), the code style (`xodk/docs/cpp_style.md`) and a routing table to the rest of the docs. For
building a title that looks its best an agent reads `xodk/agents/build_a_title.md` and `xodk/agents/ui.md`; for
running, playing and debugging it with nobody at the console, `xodk/agents/drive_a_console.md`; for optimizing it,
`xodk/agents/optimize.md`; `xodk/agents/measurable_title.md` makes a title repeatable to profile;
`xodk/agents/findings.md` lists every profiler finding. Titles started from `hello_world/`
include the guide automatically through `hello_world/AGENTS.md` and `hello_world/CLAUDE.md`.

## Licences

XODK is MIT (`LICENSE`). The third-party code inside it keeps its own licences: `xodk/THIRD_PARTY.md` lists them, and
`xodk/LICENSES/` holds their texts and notices.
