# Draw calls

Too many small draws: the GPU has little to do, but the CPU spends the frame feeding it. This sample shows how
**draw call records** point at the call site. [Profiler guide](../../../docs/profiler.md#draw-calls)

## 1. See the problem

![A field of crates at about 30 fps, meter reading OVER BUDGET](screenshot.png)

The meter reads OVER BUDGET. The scene is only a field of textured crates.

## 2. Capture it

```sh
make run
bin/xodk profile capture HOST --for draws --symbols build/bin/main.exe --out build/profiles/before.xprof
```

No console? Open the shipped `captures/before.xprof` in VS Code instead.

## 3. Read the verdict

```text
Verdict: OVER BUDGET, CPU-bound. 36.0 ms average against 16.7 ms, 82 of 82 frames over.
  1. 10.49 ms  491 draws a frame are submitted vertex by vertex   DrawCrateImmediately (main.cpp:189)
  3.  2.01 ms  100% of draws resend transform state               DrawCrateImmediately (main.cpp:189)
```

CPU-bound, and the first finding is about how the draws are sent, not about what they draw.

## 4. Find the cause

![Timeline and NV2A panel before the fix](view_before.png)

1. Every frame is red, about 36.9 ms.
2. The `crates` span is 35.2 ms of it.
3. The lane under the span has one tick for each draw call. It is a solid comb: hundreds of draws inside one span.
4. The NV2A pipeline panel names the call site: `DrawCrateImmediately` issues 484 draws a frame, each a few quads
   sent through `glBegin`.

`main.cpp:189` is one `glBegin` for each crate, with its own matrix:

```cpp
glPushMatrix();
glTranslatef(crate.x, CRATE_HALF, crate.z);
glBegin(GL_QUADS);
for (const CrateVertex &corner : crates.model) { ... glVertex3f(corner.x, corner.y, corner.z); }
glEnd();
glPopMatrix();
```

## 5. Fix it

Turn on **Static VBO** and **Sort by texture** (`bin/xodk pad --console HOST play fix.pad`). All crates go into one
vertex buffer at start-up and are drawn with one call for each texture.

![The same crates at 60 fps, meter reading ON BUDGET](screenshot_fixed.png)

## 6. Prove the fix

![Timeline and NV2A panel after the fix](view_after.png)

1. Every frame is green at 16.7 ms.
2. The draw lane has two ticks a frame.
3. The panel shows the same 11,616 vertices a frame, in 2 draws from a buffer.

```sh
bin/xodk profile compare build/profiles/before.xprof build/profiles/after.xprof --expect "span:crates<2ms"
```

```text
draws per frame: 490.91 ->  3.02      (-99%)  improved
frames average:  36.00 ms -> 16.61 ms (-54%)  improved
spans  crates:   34.90 ms ->  0.31 ms (-99%)  improved
```

`make verify` runs the same compare on the shipped captures.
