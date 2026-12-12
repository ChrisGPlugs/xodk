gamepad
=======

![screenshot](screenshot.png)

Every controller on the four ports through SDL's gamepad API, with XODK's XID driver (`xodk::input::xid`) for what SDL does
not show. Each port's pad, drawn with SDL's renderer, lights up as it is used:
- the analog A, B, X, Y, BLACK and WHITE buttons glow with their pressure (joystick axes 6 to 11, beside SDL's six);
- the sticks show their position and the dead zone cut away;
- the triggers fill their bars and drive the two rumble motors (left trigger, left motor);
- under each pad: the XID type (Duke, Controller S, wheel, arcade stick, DVD remote, Steel Battalion), USB IDs and the last
  raw report. Devices without an SDL gamepad mapping (the DVD remote, Steel Battalion) show joystick buttons and axes.

The ports' panels, the trigger and axis bars and the heading's button hints are XODK UI's widgets (`ui::OpenOverlay`),
drawn into SDL's frame first, with the pads drawn over them.

**Controls:** plug controllers in and out at any time; BACK and START together end the title.

Written for XODK.
