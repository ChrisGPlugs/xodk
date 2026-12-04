// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors
// Launch XBE…: paths, the way a title is started, the tool's arguments, recent paths, Browse… (src/launch.ts).

const assert = require('node:assert/strict');
const test = require('node:test');
const { addRecent, childPath, consolePath, isXbe, launchArguments, launchWay, parentFolder, RECENT_PATHS } =
    require(process.env.XODK_EXTENSION_OUT + '/launch.js');

test('paths as the user types them become drive paths', () => {
    assert.deepEqual(consolePath('F:\\Games\\Sample Title\\default.xbe'), { path: 'F:\\Games\\Sample Title\\default.xbe' });
    assert.deepEqual(consolePath('e:\\TDATA\\58440001\\$u\\default.xbe'), { path: 'E:\\TDATA\\58440001\\$u\\default.xbe' });
    assert.deepEqual(consolePath('/F/Games/Title/'), { path: 'F:\\Games\\Title' });
    assert.deepEqual(consolePath('"E:/Apps/x"'), { path: 'E:\\Apps\\x' });
    assert.deepEqual(consolePath('F:'), { path: 'F:\\' });
    assert.ok(consolePath('Games\\Title').error);
    assert.ok(consolePath('F:\\Games\\\\x').error);
    assert.equal(isXbe('F:\\x\\DEFAULT.XBE'), true);
    assert.equal(isXbe('F:\\x'), false);
});

const base = { id: 'n', name: 'oxos-gdb', source: 'network', label: '', details: [], stale: false, builds: [], dashAnswering: false,
    ftpAnswering: false, debuggerAnswering: false, ftpAddress: '192.0.2.10:21', debuggerAddress: '192.0.2.11:2159' };

test('the launcher while it answers, else the debugger, else nothing', () => {
    assert.equal(launchWay({ ...base, dashAnswering: true, debuggerAnswering: true }), 'launcher');
    assert.equal(launchWay({ ...base, ftpAnswering: true }), 'launcher');
    assert.equal(launchWay({ ...base, debuggerAnswering: true }), 'debugger');
    assert.equal(launchWay(base), 'none');
    assert.equal(launchWay({ ...base, source: 'manual' }), 'debugger', 'an added console is tried at its address');
    assert.equal(launchWay({ ...base, dashAnswering: true, ftpAddress: undefined, debuggerAnswering: true }), 'debugger');
});

test("the tool's arguments: the FTP server with the launcher, the debugger always", () => {
    assert.deepEqual(launchArguments({ ...base, dashAnswering: true, ftpActiveAddress: '10.0.2.2' }, 'E:\\Apps\\x'),
        ['console', 'launch', 'E:\\Apps\\x', '--ftp', '192.0.2.10:21', '--active-address', '10.0.2.2', '--console', '192.0.2.11:2159']);
    assert.deepEqual(launchArguments({ ...base, debuggerAnswering: true }, 'F:\\Games\\Sample Title\\default.xbe'),
        ['console', 'launch', 'F:\\Games\\Sample Title\\default.xbe', '--console', '192.0.2.11:2159']);
    assert.equal(launchArguments(base, 'F:\\x'), undefined);
});

test('recent paths: newest first, once, without case, at most a few', () => {
    let recent = [];
    for (let index = 0; index < RECENT_PATHS + 3; index++) {
        recent = addRecent(recent, `E:\\Apps\\${index}`);
    }
    assert.equal(recent.length, RECENT_PATHS);
    recent = addRecent(recent, 'e:\\apps\\5');
    assert.equal(recent[0], 'e:\\apps\\5');
    assert.equal(recent.filter((path) => path.toLowerCase() === 'e:\\apps\\5').length, 1);
});

test('Browse…: up and down the folders', () => {
    assert.equal(childPath('', 'f'), 'F:\\');
    assert.equal(childPath('F:\\', 'Games'), 'F:\\Games');
    assert.equal(childPath('F:\\Games', 'Sample Title'), 'F:\\Games\\Sample Title');
    assert.equal(parentFolder('F:\\Games\\Sample Title'), 'F:\\Games');
    assert.equal(parentFolder('F:\\Games'), 'F:\\');
    assert.equal(parentFolder('F:\\'), '');
    assert.equal(parentFolder(''), undefined);
});
