lan
===

![screenshot](screenshot.png)

Consoles on one network finding each other and talking, as system link does, with UDP broadcasts through `xodk::network`.
Each console says hello to the network once a second; every console that hears it answers the sender directly, echoing the
hello's time, so the sender learns the round trip. The screen lists who is there (name, address, ping); a console silent
for five seconds leaves the list. Every packet is one line of text, listed at the top of `main.cpp`. Needs a second console
(or xemu) running it on the same network; alone it shows "waiting for others". The list, the messages and the button
hints are XODK UI's widgets over SDL's frame (`ui::OpenOverlay`).

**Controls:** A, B, X and Y send a short message to everyone (the hints name each), shown in each console's log; BACK ends the title.

Written for XODK.
