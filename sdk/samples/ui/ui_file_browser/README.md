ui_file_browser
===============

![screenshot](screenshot.png)

The console's drives as a tree view of XODK's widgets (`<xodk/ui/ui.hpp>`, [`docs/ui.md`](../../../docs/ui.md)), drawn on
the canvas and read with gamepad button events: no SDL and no OpenGL.
- **Tree:** each mounted drive (the hard disk's, mounted with `MountHardDiskDrives`, and D:) is a top node; E: is open at
  the start. A folder is read with `ListDirectory` when it is first opened, and kept. Files show their sizes, and XBEs
  the title name from their certificate. The theme draws in capitals; names from the drives show as written, inside a
  `ui::AsWrittenScope`.
- **Left panel:** each drive with a lamp (on when mounted) and a meter of its used space with its free space, then the
  selected entry's name, kind and size.
- **Launching:** A on an XBE asks, plays the launch animation (`ui::PlayLaunch`, with the XBE's path under the name),
  then starts it with `LaunchTitle`, keeping the canvas open so the animation's last frame stays on screen. A launch that does not start shows a notice.

**Controls:** up and down move, A or right opens a folder, A or left closes it (left on a closed entry goes to its
folder), A on an XBE launches it, BACK ends the title.

Written for XODK.
