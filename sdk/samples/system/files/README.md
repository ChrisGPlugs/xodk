files
=====

![screenshot](screenshot.png)

The console's drives and files:
- `console::storage::MountHardDiskDrives` maps every partition the kernel can read to its usual letter: E:, C:, the X:, Y:
  and Z: caches, and F: and G: where the disk has them;
- each drive is listed with its file system (`GetFileSystemName`) and free and total space (`GetDriveSpace`), then the top
  of C: with sizes;
- a text file is written and read back with C stdio in the title's saves folder on E:
  (`console::saves::PrepareTitleFolder`), since D: is read-only when the title runs from a disc.

On a stock disk every drive is FATX. On an OXOS exFAT disk OXOS's driver reports "FATX" to keep retail titles working, and
`GetFileSystemName` tells exFAT by the 255-character names it allows (FATX allows 42); C:, E: and F: are folders of one
volume sharing its free space (the screenshot, from an Xcalibur 1.6), while X:, Y: and Z: report the retail cache size.
No controls: it shows the listing and stays on it.

Merges nxdk's [winapi_drivelist](https://github.com/XboxDev/nxdk/tree/master/samples/winapi_drivelist) (Stefan Schmidt,
2020) and [winapi_filefind](https://github.com/XboxDev/nxdk/tree/master/samples/winapi_filefind) (Stefan Schmidt, 2019,
with changes by Lucas Eriksson) samples, rewritten on XODK's storage and saves APIs and the C library, with file systems,
drive space and exFAT added. nxdk's samples are MIT, as nxdk (THIRD_PARTY.md); so is XODK's version.
