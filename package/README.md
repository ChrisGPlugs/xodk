# XODK SDK

| Folder | Holds |
|---|---|
| `xodk/` | **The SDK:** headers, libraries, tools, samples and docs. Start with `xodk/README.md`. |
| `vscode_extension/` | **VS Code extension:** `xodk.vsix`, for debugging on consoles and in xemu. |
| `hello_world/` | **Hello World:** the smallest title, ready to build. |

## Install

The zip's name says which system its host tools (`xodk/bin/`) run on: `linux_x86_64`, `darwin_arm64` or `windows_x86_64`.

Ubuntu 26.04:

```
sudo apt install clang-21 lld-21 llvm-21 make python3 binutils gdb-multiarch
```

macOS on Apple Silicon, with Homebrew:

```
brew install llvm@21 lld@21 python binutils i386-elf-gdb
```

- **clang, lld, llvm:** the compiler (LLVM 21)
- **make, python3:** the build (Python 3.10 or later)
- **binutils, gdb-multiarch or i386-elf-gdb:** debugging (`main.elf` and gdb)

Other Linux: unpack LLVM 21.1.8 to `/opt/llvm-21.1.8`, or set `XODK_LLVM` to the folder holding `bin/clang`.

Windows 11: in File Explorer, right-click inside the folder this README is in and pick **Open in Terminal**. That opens
PowerShell there, which these commands need (Windows 10: Shift and right-click, **Open PowerShell window here**; in a Command
Prompt, type `powershell` first). The two downloads land in this folder and can be deleted afterwards; the tools go to
`C:\w64devkit` and `C:\llvm-21.1.8`, and nothing needs administrator rights.

```powershell
# Python
winget install Python.Python.3.13

# w64devkit 2.9.0: make, the shell and tools the build runs, objcopy and gdb. Unpacks to C:\w64devkit.
curl.exe -LO https://github.com/skeeto/w64devkit/releases/download/v2.9.0/w64devkit-x64-2.9.0.7z.exe
Start-Process -Wait .\w64devkit-x64-2.9.0.7z.exe '-oC:\ -y'

# LLVM 21.1.8: the compiler, the linker and the tools XODK runs, out of a 1 GB download. Unpacks to C:\llvm-21.1.8.
$llvm = 'clang+llvm-21.1.8-x86_64-pc-windows-msvc'
curl.exe -LO https://github.com/llvm/llvm-project/releases/download/llvmorg-21.1.8/$llvm.tar.xz
$programs = 'clang', 'clang++', 'lld-link', 'llvm-ar', 'llvm-objcopy', 'llvm-nm', 'llvm-dlltool', 'llvm-readobj',
    'llvm-symbolizer', 'llvm-cxxfilt', 'llvm-undname', 'llvm-dwarfdump', 'llvm-objdump'
mkdir C:\llvm-21.1.8
tar -xf "$llvm.tar.xz" -C C:\llvm-21.1.8 --strip-components=1 @($programs | ForEach-Object { "$llvm/bin/$_.exe" }) "$llvm/lib/clang/21/include"

# Where the build finds them: XODK_LLVM with forward slashes, and w64devkit first on your PATH.
[Environment]::SetEnvironmentVariable('XODK_LLVM', 'C:/llvm-21.1.8', 'User')
[Environment]::SetEnvironmentVariable('Path', 'C:\w64devkit\bin;' + [Environment]::GetEnvironmentVariable('Path', 'User'), 'User')
```

Close the terminal, open it again the same way so it has the new variables, and check:

```powershell
make --version                 # GNU Make
python --version               # 3.10 or later
& $env:XODK_LLVM/bin/clang --version   # clang version 21.1.8
python xodk\bin\xodk doctor     # this PC's set-up, and the consoles on the network
python xodk\bin\xodk xemu install   # optional: xemu for this user
```

On Windows the tool runs as `python xodk\bin\xodk`.

xemu needs a PC with a GPU of its own: in a VMware virtual machine its OpenGL driver crashes xemu as the console starts drawing.

Building titles and disc images is tested on all three systems. Deploying, debugging and xemu are tested on Linux; on macOS and
Windows they are tested in xemu (on Windows on a build machine: set-up, deploy and gdb), and not yet against a console.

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

`AGENTS.md` at the root of the zip points at `xodk/AGENTS.md`, the guide for AI coding agents (`xodk/CLAUDE.md` imports
it for Claude Code). Titles started from `hello_world/` include it through `hello_world/AGENTS.md` and
`hello_world/CLAUDE.md`.

| Page | Covers |
|---|---|
| `xodk/AGENTS.md` | the hardware, the rules, the build, deploy, debug and profile commands, and which page to read for a task |
| `xodk/PERFORMANCE.md` | costs measured on consoles |
| `xodk/docs/cpp_style.md` | the code style |
| `xodk/agents/build_a_title.md`, `xodk/agents/ui.md` | rendering, effects, menus and HUDs |
| `xodk/agents/drive_a_console.md` | console set-up, unattended play-testing, debugging and recovery |
| `xodk/agents/optimize.md`, `xodk/agents/findings.md` | the optimisation loop and every profiler finding with its fixes |
| `xodk/agents/measurable_title.md` | repeatable captures |

## Licences

XODK is MIT (`LICENSE`). The third-party code inside it keeps its own licences: `xodk/THIRD_PARTY.md` lists them, and
`xodk/LICENSES/` holds their texts and notices.
