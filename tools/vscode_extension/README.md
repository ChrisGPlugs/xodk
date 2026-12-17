# XODK for VS Code

Debug XODK titles on original Xbox consoles and in xemu through OXOS's debugger (`oxos_gdb`), from one place.

- **XODK Consoles** (in Run and Debug): the consoles on the network (XODK Dash and OXOS's debugger answer on UDP 2161),
  the xemus `xodk xemu setup` made, and consoles added by hand (a debug IP, `NAME.local`, a serial bridge's
  `localhost:2159`). Each shows what runs, its video mode (480p, 720p, 1080i...), its debugger, its kernel and, while XODK Dash runs, its Titles: each title
  folder (the deploy folder marked (Deploy Target)), its titles by path, and their XBEs. Click one to make it the active
  console (the status bar shows it). It works with no folder open.
- **On a console:** Attach, Attach (no symbols) (any title, a retail one too: registers, threads, the call stack,
  disassembly, memory, gdb commands in the Debug Console), Deploy & Launch, Launch XBE..., Start XODK Debug Dash,
  Show activity, Screenshot, Profiler, Reboot, Power Off (an xemu: Start Xemu, Power Off); on a title or an XBE: Launch; on a dev build in the deploy folder: Delete too;
  on another title folder: Set as Deploy Folder. One action at a time per console: another one
  waits until the first ends.
- **Profiler** (on a console or xemu, the pulse button on the XODK Consoles view, or **XODK: Profiler** in the command
  palette): one form that sets up a run before it starts. Choose the run (**Capture**: record some seconds and open the
  capture; **Auto**: a quick capture and the one follow-up its verdict calls for; **Live**: follow every frame, Pause
  keeps what the ring holds; **What-if**: switch parts of the GPU's work off one at a time and measure each), the
  console, the title's `main.exe` (empty: its newest build) and the console's `oxoskrnl.elf`, the frame budget (the
  title's own, else the display's, or 60, 50, 30 or 25 fps, or any milliseconds), the question (a preset) and what to
  record on top of it (CPU samples and their rate, draw calls, one GPU frame draw by draw, frame replay, allocations,
  hardware counters), long captures (stream, read the ring as it is, wait for a slow frame), limits that fail the
  capture, tuning, the what-if switches, frames and call site, and where the capture goes. The form shows only what
  the chosen run uses: an auto run takes one question for its first capture (its follow-up chooses its own, and only
  after Quick look), so Custom and the single options are for Capture. What the question already records shows ticked
  and greyed; what the console's debugger cannot do is marked. The form shows the `bin/xodk
  profile` command the choices make and anything the tool would refuse, keeps the last choices, and Start runs it.
  Captures go to the workspace's `build/profiles/`. End a debug session first.
- **The profile view** (a `.xprof` file, or the end of a capture): the timeline (frames and budget, with a frame the
  profiler measured draw by draw hatched grey and left out of the averages, GPU passes, each thread's spans, GPU
  waits, blocking waits, file calls, the CPU rows: which thread had the CPU and when no thread had work,
  interrupts/DPCs, audio, counters, log, vertical blanks), the memory map legend and pie chart, the NV2A pipeline
  panel (one card for each call site: vertices and vertex program, texture units, combiner stages and output state,
  red where a finding applies), the frame-time and span-duration histograms, the flame graph and call tree, frame
  replay, and tables of slowest frames, spans, waits, draws, the captured frame, CPU source lines and functions, file
  I/O, allocations, memory, resources and counters. Click a span, file call, draw tick, flame bar, card, finding or
  call site to open its source line. **Frame budget** judges the frames against another budget; **Tables follow
  zoom** summarizes the visible range; **Disassemble a function** shows per-instruction samples and counter deltas per
  instruction and source line (inlined functions included), with **only instructions with samples**; **Compare
  with…** adds a table with the open capture as `before` and the picked one as `after` and **Flame diff** colours the
  flame graph by the change in self samples a frame (red: more in the after capture, blue: fewer); the search box
  filters tables and dims the timeline.
- **Virtual Controller** (on a console or a running xemu, its game-pad button, or the command palette): one panel with an
  Xbox pad that drives the active console and follows it when another is made active (an xemu's port 1, or a real
  console's port 1 to 4 through OXOS's remote pad, as for an xemu started without the virtual pad): click and hold the buttons, drag the sticks, slide the triggers, or use keys while the panel has
  focus (Enter START, Space A, WASD the left stick, arrows the right stick, TFGH or the numpad the d-pad). Buttons at the
  top take a screenshot, restart the console or switch it off (an xemu is stopped). It uses the virtual pad `xodk xemu start` makes
  (Linux, with write access to `/dev/uinput`; setting `xodk.xemuVirtualPad`, on by default, which leaves port 1 to it).
  Real consoles follow once OXOS's debugger takes pad input.
- **Debugger off:** a console whose XODK Dash answers with OXOS's debugger turned off (OXOS ships it off) shows "debugger
  off" and an Enable Debugger button: it turns `oxos_gdb` on through the dash and restarts the console.
- **+ Add a console:** on the network, or on a serial port of this PC (the extension runs the bridge and shows the serial
  log). Serial has so far been tried only on a Modxo modchip's serial port.
- **Debug over a serial port…:** per console, for titles that hold the network card for themselves; gdb goes through the
  serial port you pick, files still over the network.
- **Stop or detach:** while a session runs, the debug toolbar has **Stop the title** (gdb detaches and XODK Debug Dash
  replaces the title) and **Detach** (the title keeps running). The red Stop button stops a title F5 launched and only
  detaches from one you attached to.
- **F5:** a launch configuration of type `xodk` builds the open title's debug version (`make XODK_DEBUG=yes`), sends it
  to the active console, which starts it waiting for gdb, and attaches gdb with the title's symbols. `make vscode` in a
  title writes it.

Needs the C/C++ extension (`ms-vscode.cpptools`), `gdb-multiarch`, Python 3, and for titles the XODK SDK. Install:
`code --install-extension vscode_extension/xodk.vsix` (in the SDK zip). The SDK's `docs/debugging.md` has the rest.

MIT licence.
