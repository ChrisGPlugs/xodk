// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors
// The program of a session without symbols (src/empty_elf.ts).

const assert = require('node:assert/strict');
const test = require('node:test');
const { emptyI386Elf } = require(process.env.XODK_EXTENSION_OUT + '/empty_elf.js');

test('an ELF header for the 80386 and nothing else', () => {
    const elf = emptyI386Elf();
    assert.equal(elf.length, 52);
    assert.equal(elf.toString('latin1', 0, 4), '\x7fELF');
    assert.equal(elf[4], 1);
    assert.equal(elf.readUInt16LE(18), 3);
    assert.equal(elf.readUInt16LE(48), 0);
});
