console_info
============

![screenshot](screenshot.png)

What the console reports about itself and the running title, in an SDL window with XODK UI's widgets over it
(`ui::OpenOverlay`: a panel, button hints, and `ui::DrawDialog` for the questions):
- language, region, video standard and the locale they make (`xodk::console::settings`);
- date and time in the console's time zone with its UTC offset (SDL's clock);
- total and free memory (`xodk::runtime::memory`);
- AV pack and video mode (SDL's display);
- the dashboard's network settings (`xodk::network::LoadNetworkSettings`);
- the title's ID, name, image path and how it was started (`xodk::title`).

**Controls:** X starts the network and adds its addresses; Y goes to the dashboard and B reboots, both after asking; BACK
ends the title.

Written for XODK.
