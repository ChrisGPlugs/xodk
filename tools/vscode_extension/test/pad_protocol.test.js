// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors
// The virtual controller's lines for xemu's pad server (src/pad_protocol.ts).

const assert = require('node:assert/strict');
const test = require('node:test');
const out = process.env.XODK_EXTENSION_OUT;
const { KEYS, lineFor, padSocketOf } = require(out + '/pad_protocol.js');

test('buttons and directions are 0 or 1', () => {
    assert.equal(lineFor({ kind: 'set', control: 'A', value: 1 }), 'set A 1');
    assert.equal(lineFor({ kind: 'set', control: 'START', value: 0 }), 'set START 0');
    assert.equal(lineFor({ kind: 'set', control: 'UP', value: 7 }), 'set UP 1');
});

test('axes are clamped to their range and rounded', () => {
    assert.equal(lineFor({ kind: 'set', control: 'STICK_LEFT_X', value: 0.12345 }), 'set STICK_LEFT_X 0.123');
    assert.equal(lineFor({ kind: 'set', control: 'STICK_RIGHT_Y', value: -3 }), 'set STICK_RIGHT_Y -1');
    assert.equal(lineFor({ kind: 'set', control: 'TRIGGER_LEFT', value: -0.5 }), 'set TRIGGER_LEFT 0');
    assert.equal(lineFor({ kind: 'set', control: 'TRIGGER_RIGHT', value: 2 }), 'set TRIGGER_RIGHT 1');
});

test('release, and nothing for what the server must not take', () => {
    assert.equal(lineFor({ kind: 'release' }), 'release');
    assert.equal(lineFor({ kind: 'plug' }), 'plug');
    assert.equal(lineFor({ kind: 'unplug' }), 'unplug');
    assert.equal(lineFor({ kind: 'set', control: 'TURBO', value: 1 }), undefined);
    assert.equal(lineFor({ kind: 'set', control: 'A', value: Number.NaN }), undefined);
    assert.equal(lineFor({ kind: 'set', control: 'A\nrelease', value: 1 }), undefined);
});

test('every key works a control the server knows', () => {
    for (const [code, key] of Object.entries(KEYS)) {
        assert.ok(lineFor({ kind: 'set', control: key.control, value: key.value }), code);
    }
});

test("the pad server's socket from an xemu's status", () => {
    assert.equal(padSocketOf({ padSocket: '/home/user/.xodk/xemu/run/pad.sock' }), '/home/user/.xodk/xemu/run/pad.sock');
    assert.equal(padSocketOf({}), undefined);
    assert.equal(padSocketOf(undefined), undefined);
});
