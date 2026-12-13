// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors
// What `monitor display` gave a debug session's screenshot (src/display_answer.ts), under node --test, against the
// compiled build/vscode_extension/out.

const assert = require('node:assert/strict');
const test = require('node:test');
const { readDisplayAnswer } = require(process.env.XODK_EXTENSION_OUT + '/display_answer.js');

const LINE = 'framebuffer 0x3448000 width 1280 height 720 pitch 5120 format X8R8G8B8 gpu idle aspect 16:9 widescreen_setting on';

test('the display line from the debug console output', () => {
    assert.deepEqual(readDisplayAnswer({ output: LINE + '\n', result: '', error: '', stopped: true }), { line: LINE });
});

test('the display line from the evaluate result, as some adapters give it', () => {
    assert.deepEqual(readDisplayAnswer({ output: '', result: LINE, error: '', stopped: true }), { line: LINE });
});

test('a title that did not stop is named as the failure', () => {
    const answer = readDisplayAnswer({ output: '', result: '', error: 'Cannot execute this command while the target is running.', stopped: false });
    assert.match(answer.failure, /did not stop/);
});

test('the adapter\'s error is shown as it is', () => {
    const answer = readDisplayAnswer({ output: '', result: '', error: 'Cannot execute this command while the target is running.', stopped: true });
    assert.equal(answer.failure, '`monitor display` failed: Cannot execute this command while the target is running.');
});

test('an answer that is not the display line is quoted', () => {
    const answer = readDisplayAnswer({ output: '', result: 'Target does not support this command.', error: '', stopped: true });
    assert.equal(answer.failure, '`monitor display` answered "Target does not support this command."');
});

test('no answer at all points at an older OXOS', () => {
    const answer = readDisplayAnswer({ output: '', result: '', error: '', stopped: true });
    assert.match(answer.failure, /OXOS 0\.6\.8 or later/);
});
