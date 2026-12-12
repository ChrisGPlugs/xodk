text_input
==========

![screenshot](screenshot.png)

SDL's standard text input: `SDL_StartTextInput` shows XODK's on-screen keyboard over the frame, the pad types on it, and the
text arrives as `SDL_EVENT_TEXT_INPUT`. With `SDL_StartTextInputWithProperties` the layout follows the input type: a number
type with the `XODK.textinput.ipv4` property gives a keypad of digits and a dot, and a toast (`XODK_TOAST` hint) says
whether the address was valid. Runs at 720p when the console offers it. The heading, the address's text box, the notes'
list and the button hints are XODK UI's widgets over SDL's frame (`ui::OpenOverlay`); SDL's keyboard goes over them.

**Controls:** on the title, A types notes, Y an IPv4 address, BACK ends the title. On the keyboard, the D-pad moves, A
types, B is backspace, X a space (a dot on the keypad), Y shift, START enter, the triggers move the cursor, BLACK or BACK
hide it. Text input stays on while the keyboard is hidden, so BLACK (XODK's toggle button) shows it again.

Written for XODK.
