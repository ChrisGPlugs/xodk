ui_stress
=========

![screenshot](screenshot.png)

XODK's widgets (`<xodk/ui/ui.hpp>`, [`docs/ui.md`](../../../docs/ui.md)) given what makes layouts fail, so a fitting bug
shows in a screenshot rather than in a title.
- **Tabs:** 30 of them, so the row scrolls between arrows; a new tab's contents slide in (`ui::GetTabSlide`).
- **LONG TEXT:** long labels in narrow box buttons, text fitted over three lines (`ui::FitText`) and shortened, long
  hints, and (A) a dialog with a long title, detail and alert.
- **VALUES:** 0, 999 and 999 OF 999 in selectors, badges, progress bars and sliders; switches on and off.
- **NARROW:** panels 140 and 200 units wide with a long heading, a section with a note, a status and a button.
- **LIST:** 200 rows of long names, shortened, with sizes.
- **Working on it:** the frame's draws, vertices and time stay in the top right corner (`ui::DrawDebugOverlay`); Y
  outlines the layout's rectangles (`ui::DrawDebugBounds`); X switches between the 854 and the 640 unit
  layout, whatever the screen, so both widths are seen on one console (`make sample_screenshots` takes both).

**Controls:** LT and RT switch tabs, up and down move in the list, A shows the dialog (A or B closes it), Y the
outlines, X the width, BACK ends the title.

Written for XODK.
