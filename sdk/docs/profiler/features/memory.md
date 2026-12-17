# Memory

## What it tells you
Where the 64 MB goes: physical memory blocks, C heap and GPU heap use and fragmentation, allocations made and
never freed with their call sites, churn a frame, and the largest textures and buffers.

## When to reach for it
The findings `leak`, `allocation_churn`, `fragmentation`, `uncompressed_textures` or `textures_without_mipmaps`
point here, or the title runs out of memory or grows over time.

## Capture
`bin/xodk profile capture HOST --for memory --out before.xprof` (8 s with allocation call sites). In VS Code
open the memory map, allocation and resources tables. Allocation tracking copies a 512-byte stack slot per
allocation and free and uses 4 MB of heap.

## Read it
![The profiler report before the fix](../../../samples/perf_profiler/memory/profile_before.png)

- Healthy: free memory is steady through a steady scene; no allocation site grows without bound.
- A problem: free memory falls by 1 MB or more, or 64 KB is outstanding at the end; `leak` names the site.
- `memoryMap.fragmentation` lists free blocks and the largest free block; a large free total in small blocks
  is fragmentation. `resources.largest` lists textures with `madeAt` and `levels`.
- Trap: the profiler's own allocation tracking appears in the memory map; the report explains it in `profilerBytes`.

## Try it
[memory](../../../samples/perf_profiler/memory/README.md): a buffer allocated every frame and never freed is
found by its call site until the title reuses it.

## What to change
- Free blocks at the leaking site or allocate once behind the splash.
- Use pools instead of per-frame heap allocations and frees.
- Compress static textures to DXT1/DXT5 with mipmaps; `XODK_TEXTURES` writes them at build time.
- See [PERFORMANCE.md](../../../PERFORMANCE.md) sections 10 and 11.

## Needs and limits
Memory counters and resource lists work in xemu and on a console. `--allocations` needs a title built with the
profiler's allocation tracking. Kernel and extension memory blocks need a current OXOS debugger; `xodk doctor`
shows what this console supports.

## For scripts and agents
`memory` (`freeMemoryLowest`, `heapUsedHighest`, `gpuHeapUsedHighest`, `gpuHeapRegionsHighest`,
`stagingBytesAFrameHighest`, `pushBufferBytesAFrameHighest`), `memoryMap` (`blocks`, `heapFreeBytes`,
`heapLargestFreeBytes`, `fragmentation`, `change`, `profilerBytes`), `allocations` (`made`, `perFrame`,
`outstanding`, `outstandingBytes`, `bySite`, `churn`), `resources` (`count`, `bytes`, `byKind`, `largest`).
Thresholds: leak 64 KB outstanding or 1 MB free drop or heap growth; churn 100 allocations or 64 KB a frame;
fragmentation 64 KB free, 20 blocks and largest under 0.25; uncompressed texture 256 KB; no mipmaps side 256.
