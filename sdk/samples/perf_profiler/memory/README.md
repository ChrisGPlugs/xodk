memory
======

![screenshot](screenshot.png)

**Problem:** two independent memory issues. A 256 KB buffer is allocated every second and never freed (capped at 12 MB
so the console stays usable), so the heap grows without bound. Separately, two 512 x 512 images are uploaded as
uncompressed RGBA8 without mipmaps, 1 MB each; DXT1 with a full mip chain is about 170 KB each and aliases less in
the distance.

**Covers:** memory counters, outstanding-allocation tracking with call stacks, the resource inventory and texture
creation sites.

## 1. Run

`make run` in this folder. The KB retained by the leak are shown at the top left; the fixes (**Free buffers**,
**DXT1**) are in the panel at the bottom right.

## 2. Capture

VS Code: **Profile**, 8 seconds, select **Allocations**. Command line:

```sh
bin/xodk profile capture HOST --seconds 8 --symbols build/bin/main.exe --allocations --out before.xprof
```

With **Allocations**, every heap allocation made during the capture is recorded with a copy of the top of its call
stack, and the record is dropped when the block is freed. The records left at the end are the outstanding allocations.
Tracking reserves 4 MB of heap, which is visible in the heap counter; compare only captures taken with the same options.

## 3. Diagnose

![Memory counters and resources](profile.png)

*1.4 console: free memory drops in steps once per second, the heap grows, and the resource inventory lists two 1 MB
RGBA8 textures.*

- **Counters:** `free memory` drops by one step per second (47.3 MB to 45.2 MB over 8 s); `heap used` rises from 5.8 MB
  to 8.0 MB; the sample's `KB kept` counter tracks it. In a steady scene these graphs are flat; a monotonic slope is a
  leak.
- **Spans:** `buffer` runs once per second, aligned with the steps.
- **Memory (high-water marks):** min free memory 44.1 MB, peak heap 7.8 MB.
- **Resources** (snapshot at the end of the capture): `texture 1` and `texture 2`, 1024 KB each, 512 x 512, 1 mip level,
  RGBA8.

## 4. Root-causing the leak

![Outstanding allocations and largest resources](profile_where.png)

*1.4 console: eight 256 KB blocks allocated at `main.cpp:49` were never freed, one every 60 frames; both RGBA8 textures
were created at `main.cpp:98`.*

- **Outstanding allocations** groups every block allocated during the capture and not freed by its end by the line of
  title code that allocated it: `UseBuffer (main.cpp:49)`, 8 blocks, 2048 KB, frames 37–457, caller
  `main (main.cpp:233)`. Line 49 is the `std::make_unique_for_overwrite` of the per-second buffer. Line 52 moves it into
  the `kept` vector, which is never cleared; the second entry, also line 52, is that vector's own reallocation.
- 9 of the 10 allocations made during the capture are outstanding. A steady-state frame should not allocate at all, so
  outside of loading every entry is a leak candidate. In a busier title, sort by size and check the frame range: a site
  that allocates throughout the capture is growing without bound; one that allocated once at the start is more likely a
  cache.
- **Largest resources, created-at column:** both RGBA8 textures come from the `glTexImage2D` call in
  `UploadPictures (main.cpp:98)`, uploading a 512 x 512 image with a single mip level.

## 5. Fix

- **Free buffers** releases each buffer after use, along with those already retained (`UseBuffer`).
- **DXT1** compresses both images to DXT1 with a full mip chain at run time (`UploadPictures`), about 170 KB each. A
  real title compresses at build time with `XODK_TEXTURES` ([`PERFORMANCE.md`](../../../PERFORMANCE.md) section 6);
  the sample does it at run time so the fix can be toggled.

## 6. Verify

Capture again with the same options and compare. 1.4 console, both fixes enabled:

| Metric | Before | After |
|---|---|---|
| peak heap | 7.8 MB | 4.7 MB |
| peak GPU heap | 4.6 MB | 2.9 MB |
| min free memory | 44.1 MB | 49.2 MB |
| outstanding allocations | 2048 KB in 8 blocks | none |

Heap, GPU heap and free-memory figures were measured without **Allocations**, whose 4 MB of tracking records would
otherwise count toward the heap. With **Free buffers** enabled the memory counters are flat.

**Controls:** D-pad up/down selects a fix, A or left/right toggles it, BACK exits.
