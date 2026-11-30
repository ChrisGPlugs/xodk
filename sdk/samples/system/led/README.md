led
===

The front panel's LED as a title drives it: `xodk::console::front_panel::SetLed` gives it four steps (green, red, off,
off), which the console repeats by itself; the system takes the LED back when the title ends (`front_panel::ResetLed` does
it at once). The screen stays black. No controls.

A rewrite on XODK's C++ API of nxdk's [led](https://github.com/XboxDev/nxdk/tree/master/samples/led) sample by Jannik Vogel
(2018), with changes by Lucas Eriksson and Stefan Schmidt. nxdk's samples are MIT, as nxdk (THIRD_PARTY.md); so is XODK's
version.
