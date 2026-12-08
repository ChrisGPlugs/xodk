// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The virtual controller's controls and the lines `xodk xemu start`'s pad server takes for them (tools/xodk/xodk.py,
// PadState): "set CONTROL VALUE", "release", "state". Plain data, no VS Code, so the unit tests run it
// (test/pad_protocol.test.js).

// The Xbox pad's buttons as the pad server names them.
export const BUTTONS = ['A', 'B', 'X', 'Y', 'BLACK', 'WHITE', 'START', 'BACK', 'LEFT_THUMB', 'RIGHT_THUMB'] as const;
// The d-pad's directions.
export const DPAD = ['UP', 'DOWN', 'LEFT', 'RIGHT'] as const;
// The sticks' axes (-1 to 1, Y up) and the triggers (0 to 1).
export const AXES = ['STICK_LEFT_X', 'STICK_LEFT_Y', 'STICK_RIGHT_X', 'STICK_RIGHT_Y', 'TRIGGER_LEFT', 'TRIGGER_RIGHT'] as const;

export type Control = (typeof BUTTONS)[number] | (typeof DPAD)[number] | (typeof AXES)[number];

// What the panel sends: a control's new value (a button or direction 0 or 1, an axis its value), everything back
// to rest, or the pad plugged in or pulled out.
export type PadMessage = { kind: 'set'; control: string; value: number } | { kind: 'release' } | { kind: 'plug' } | { kind: 'unplug' };

const KNOWN = new Set<string>([...BUTTONS, ...DPAD, ...AXES]);

// The pad server's line for a message from the panel, or undefined for one it must not take (an unknown control, a
// value that is not a number). Axes are clamped to their range and rounded to 3 decimals; buttons are 0 or 1.
export function lineFor(message: PadMessage): string | undefined {
    if (message.kind === 'release' || message.kind === 'plug' || message.kind === 'unplug') {
        return message.kind;
    }
    if (!KNOWN.has(message.control) || typeof message.value !== 'number' || !Number.isFinite(message.value)) {
        return undefined;
    }
    if ((AXES as readonly string[]).includes(message.control)) {
        const low = message.control.startsWith('TRIGGER_') ? 0 : -1;
        const value = Math.round(Math.min(1, Math.max(low, message.value)) * 1000) / 1000;
        return `set ${message.control} ${value}`;
    }
    return `set ${message.control} ${message.value ? 1 : 0}`;
}

// The keys that work the controller while its panel has focus (KeyboardEvent.code): a button or direction is held
// while its key is; a stick key pushes its axis fully (value) while held.
export const KEYS: Record<string, { control: Control; value: number }> = {
    Enter: { control: 'START', value: 1 },
    Backspace: { control: 'BACK', value: 1 },
    Space: { control: 'A', value: 1 },
    KeyJ: { control: 'A', value: 1 },
    KeyK: { control: 'B', value: 1 },
    KeyU: { control: 'X', value: 1 },
    KeyI: { control: 'Y', value: 1 },
    KeyO: { control: 'WHITE', value: 1 },
    KeyL: { control: 'BLACK', value: 1 },
    KeyT: { control: 'UP', value: 1 },
    KeyG: { control: 'DOWN', value: 1 },
    KeyF: { control: 'LEFT', value: 1 },
    KeyH: { control: 'RIGHT', value: 1 },
    Numpad8: { control: 'UP', value: 1 },
    Numpad2: { control: 'DOWN', value: 1 },
    Numpad4: { control: 'LEFT', value: 1 },
    Numpad6: { control: 'RIGHT', value: 1 },
    ArrowUp: { control: 'STICK_RIGHT_Y', value: 1 },
    ArrowDown: { control: 'STICK_RIGHT_Y', value: -1 },
    ArrowLeft: { control: 'STICK_RIGHT_X', value: -1 },
    ArrowRight: { control: 'STICK_RIGHT_X', value: 1 },
    KeyW: { control: 'STICK_LEFT_Y', value: 1 },
    KeyS: { control: 'STICK_LEFT_Y', value: -1 },
    KeyA: { control: 'STICK_LEFT_X', value: -1 },
    KeyD: { control: 'STICK_LEFT_X', value: 1 },
    KeyQ: { control: 'TRIGGER_LEFT', value: 1 },
    KeyE: { control: 'TRIGGER_RIGHT', value: 1 },
};

// Where an xemu's pad server listens: its status file's padSocket (`xodk xemu start` writes it when it made the pad).
export function padSocketOf(status: { padSocket?: unknown } | undefined): string | undefined {
    return typeof status?.padSocket === 'string' && status.padSocket ? status.padSocket : undefined;
}
