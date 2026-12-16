memory
======

![screenshot](screenshot.png)

**Problem:** two independent memory issues. A 256 KB buffer is allocated every second and never freed (capped at 12 MB
so the console stays usable), so the heap grows without bound. Separately, two 512 x 512 images are uploaded as
uncompressed RGBA8 without mipmaps, 1 MB each; DXT1 with a full mip chain is about 170 KB each and aliases less in
the distance.

**Covers:** memory counters, the memory map legend and pie chart and fragmentation histograms, allocation churn,
outstanding-allocation tracking with call stacks, the resource inventory and texture creation sites.

## 1. Run

`make run` in this folder. The KB retained by the leak are shown at the top left; the fixes (**Free buffers**,
**DXT1**) are in the panel at the bottom right.

## 2. Capture

VS Code: **Profile**, 8 seconds; select **Allocations** for the call-site capture. Command line:

```sh
bin/xodk profile capture HOST --seconds 8 --symbols build/bin/main.exe --out before.xprof
bin/xodk profile capture HOST --seconds 8 --symbols build/bin/main.exe --allocations --out allocations.xprof
```

The first capture gives the memory counters and memory map (`profile.png`); the second adds the outstanding-allocation
table (`profile_where.png`). With **Allocations**, every heap allocation made during the capture is recorded with a copy
of the top of its call stack, and the record is dropped when the block is freed. The records left at the end are the
outstanding allocations. Tracking reserves 4 MB of heap, which is visible in the heap counter and profiler detail;
compare only captures taken with the same options.

## 3. Diagnose

![Memory counters and memory map](profile.png)

*1.6 console (64 MB): free memory drops in steps once per second, the heap grows, and the memory map legend and pie
chart show free, kernel, extensions and the title's blocks at the snapshot.*

- **Counters:** `free memory` drops by one step per second (47.7M to 45.5M over 8 s); `heap used` rises from 5.5M to
  7.6M; the sample's `KB kept` counter tracks it (256 to 2048). In a steady scene these graphs are flat; a monotonic
  slope is a leak.
- **Spans:** `buffer` runs once per second, aligned with the steps (8 calls).
- **Memory map:** at 8212 ms: free 43.18 MB (67.5%), kernel 404 KB, extensions 208 KB, extension rings 20 KB, title
  image 1.92 MB, virtual memory 7.59 MB, title page tables 12 KB, GPU memory 10.69 MB. Below the chart, heap 7.27 MB
  used / 74 KB free (largest free block 63 KB, 11 free blocks), GPU heap 4.53 MB of 5.00 MB used (largest free block
  478 KB, 9 allocations), profiler 2.66 MB; since 0.18 ms: heap used +2.03 MB, free -2.10 MB. The pie slices have the
  legend's colours; hover a legend entry for what its block includes.
- **Memory (high-water marks):** min free memory 44.4 MB (44 412 KB), peak heap 7.4 MB (7 442 KB).
- **Resources** (snapshot at the end of the capture): `texture 1` and `texture 2`, 1024 KB each, 512 x 512, 1 mip level,
  RGBA8; `texture 3` is the 8 KB ALPHA8 font atlas.

## 4. Root-causing the leak

![Outstanding allocations and largest resources](profile_where.png)

*1.6 console (with Allocations): nine 256 KB blocks allocated at `main.cpp:49` were never freed, one per second; both
RGBA8 textures were created at `main.cpp:98`.*

- **Outstanding allocations** groups every block allocated during the capture and not freed by its end by the line of
  title code that allocated it: `UseBuffer (main.cpp:49)`, 9 blocks, 2304 KB, frames 1–483, caller
  `main (main.cpp:233)`. Line 49 is the `std::make_unique_for_overwrite` of the per-second buffer. Line 52 moves it into
  the `kept` vector, which is never cleared; the second entry, also line 52, is that vector's own reallocation (1 block,
  0 KB, frame 423).
- 10 of the 10 allocations made during the capture are outstanding. A steady-state frame should not allocate at all, so
  outside of loading every entry is a leak candidate. In a busier title, sort by size and check the frame range: a site
  that allocates throughout the capture is growing without bound; one that allocated once at the start is more likely a
  cache.
- **Largest resources, created-at column:** both RGBA8 textures come from the `glTexImage2D` call in
  `UploadPictures (main.cpp:98)`, uploading a 512 x 512 image with a single mip level; the 8 KB ALPHA8 texture is the
  font atlas created by `text.cpp:70`.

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

## 7. New in the updated view and report

- **Memory map:** under the timeline, a legend on the left and a pie chart next to it on the right, in one fixed
  colour per block: free, title image, heap used (with the profiler's own memory separated), GPU memory, kernel and
  extensions, and the remainder. With `OXOS-MEMORY?` (`oxos_gdb` 1.3.5, `memory=1`) the kernel's own breakdown
  (kernel, extensions, extension rings, virtual memory, title page tables, GPU contiguous memory, unlisted) replaces
  the computed block. The details below give the heap's and GPU heap's largest free blocks and free-block counts,
  plus the change since the recording's first snapshot (`memoryMap.change` in the report).
- **Fragmentation:** `memoryMap.fragmentation.heap` and `.gpu` give the 8-bucket free-block histograms and largest
  free block at each snapshot. A large free total spread over many small blocks shows fragmentation; the sample's two
  layouts fit their blocks contiguously.
- **Allocation churn:** the report's `allocations.churn` gives allocations, frees and bytes per frame from the
  per-frame `COUNT` events; with `--allocations`, `churn.bySite` lists each call site's allocations, bytes, frees and
  freed bytes with its stack.
- **Compare with…:** comparison rows now include resources by kind and outstanding allocations by site, alongside the
  existing metrics, so before/after resource savings and allocation changes line up in one table.
- **Span durations and zoom tables:** the `buffer` span runs once a second; its duration histogram and **Tables follow
  zoom** isolate one step of the leak.

**Controls:** D-pad up/down selects a fix, A or left/right toggles it, BACK exits.
