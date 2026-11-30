hello
=====

![screenshot](screenshot.png)

The smallest title: it sets a 640 x 480 mode (`xodk::graphics::video::SetMode`) and prints "Hello XODK!" on the debug
screen (`xodk::debug::screen::Print`) every two seconds (`std::this_thread::sleep_for`). No controls; it never ends.

A rewrite on XODK's C++ API of nxdk's [hello](https://github.com/XboxDev/nxdk/tree/master/samples/hello) sample by Matt
Borgerson (2016), with changes by Jannik Vogel, Stefan Schmidt and Lucas Eriksson. nxdk's samples are MIT, as nxdk
(THIRD_PARTY.md); so is XODK's version.
