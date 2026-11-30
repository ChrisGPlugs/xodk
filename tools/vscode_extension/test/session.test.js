// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors
// F5's resolution into steps and a cppdbg configuration (src/session.ts).

const assert = require('node:assert/strict');
const test = require('node:test');
const { planSession, titleFilter, titleName } = require(process.env.XODK_EXTENSION_OUT + '/session.js');

const xemu = { id: 'xemu:/x', name: 'xemu', source: 'xemu', debuggerAddress: 'localhost:12159', ftpAddress: 'localhost:12121', ftpActiveAddress: '10.0.2.2' };
const title = { folder: '/work/threads', symbols: '/work/build/debug/bin/main.elf', sdk: '/sdk' };
const settings = { gdbPath: '/usr/bin/gdb-multiarch', oxosSymbols: '/oxos', deployFolder: '' };
const helpers = { tool: '/ext/tool/xodk.py', emptyElf: '/storage/no_symbols.elf' };

test('launch: build and deploy with the console as make settings, then cppdbg on its debugger', () => {
    const plan = planSession('launch', 'XODK: debug on the console', xemu, title, settings, helpers);
    assert.equal(plan.steps.length, 1);
    assert.deepEqual(plan.steps[0].args, ['-j8', 'XODK_DEBUG=yes', 'deploy']);
    assert.equal(plan.steps[0].env.XODK_CONSOLE, 'localhost:12159');
    assert.equal(plan.steps[0].env.XODK_FTP, 'localhost:12121');
    assert.equal(plan.steps[0].env.XODK_FTP_ACTIVE, '10.0.2.2');
    assert.equal(plan.cppdbg.type, 'cppdbg');
    assert.equal(plan.cppdbg.program, '/work/build/debug/bin/main.elf');
    assert.equal(plan.cppdbg.miDebuggerServerAddress, 'localhost:12159');
    assert.equal(plan.cppdbg.useExtendedRemote, true);
    assert.ok(plan.cppdbg.setupCommands.some((command) => command.text === 'set solib-search-path /oxos'));
});

test('attach with a title: wait, then name the title for the debugger', () => {
    const plan = planSession('attach', 'a', { ...xemu, deployFolder: 'E:\\Dev\\Mine' }, title, settings, helpers);
    assert.deepEqual(plan.steps.map((step) => step.args.slice(2, 3)[0]), ['wait', 'monitor']);
    assert.deepEqual(plan.steps[1].args.slice(-2), ['title', '\\Dev\\Mine\\threads\\']);
    assert.equal(plan.cppdbg.program, '/work/build/debug/bin/main.elf');
});

test('attach without symbols: only the wait, the empty program, no title named', () => {
    const plan = planSession('attach', 'a', xemu, undefined, settings, helpers);
    assert.equal(plan.steps.length, 1);
    assert.equal(plan.steps[0].args[2], 'wait');
    assert.equal(plan.cppdbg.program, '/storage/no_symbols.elf');
    assert.equal(plan.cppdbg.cwd, '/storage');
    assert.ok(!JSON.stringify(plan).includes('monitor'));
});

test('a launch needs a title, a console a debugger', () => {
    assert.throws(() => planSession('launch', 'a', xemu, undefined, settings, helpers));
    assert.throws(() => planSession('launch', 'a', { id: 'x', name: 'x', source: 'manual' }, title, settings, helpers));
});

test("the title's name and the debugger's filter", () => {
    assert.equal(titleName('/work/samples/system/threads/'), 'threads');
    assert.equal(titleFilter('E:\\XODK-DEV', 'threads'), '\\XODK-DEV\\threads\\');
});
