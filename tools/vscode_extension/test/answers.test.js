// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors
// The discovery answers and SITE INFO (src/answers.ts), under node --test, against the compiled build/vscode_extension/out.

const assert = require('node:assert/strict');
const test = require('node:test');
const { consoleMac, normaliseMac, parseAnswer, parseFacts } = require(process.env.XODK_EXTENSION_OUT + '/answers.js');

const SITE_INFO = '200 dash=xodk_dash;version=1.0.0;build=abc;console=Xbox;ip=192.0.2.10;mac=00:50:F2:12:34:06;kernel=OXOS 0.5.12;oxos=yes;'
    + 'dev_folder=E:\\XODK-DEV;dev_folder_ftp=/E/XODK-DEV;debugger=listening;debugger_name=oxos-gdb;debugger_port=2159;wait_for_gdb=no;clients=1';

test('SITE INFO facts, the reply code skipped', () => {
    const facts = parseFacts(SITE_INFO);
    assert.equal(facts.dash, 'xodk_dash');
    assert.equal(facts.dev_folder, 'E:\\XODK-DEV');
    assert.equal(facts.dev_folder_ftp, '/E/XODK-DEV');
    assert.equal(facts.kernel, 'OXOS 0.5.12');
    assert.equal(facts.clients, '1');
});

test("XODK Dash's answer", () => {
    const answer = parseAnswer('xodk_dash ' + SITE_INFO.slice(4), '192.0.2.100');
    assert.equal(answer.kind, 'dash');
    assert.equal(answer.ip, '192.0.2.10');
    assert.equal(answer.mac, '00:50:f2:12:34:06');
    assert.equal(answer.facts.debugger, 'listening');
});

test("the debugger's answer, its title with spaces last", () => {
    const answer = parseAnswer('oxos_gdb name=oxos-gdb ip=192.0.2.11 mac=00:50:F2:12:34:07 port=2159 transport=both attached=1 waiting=0 '
        + 'kernel=0.5.13 title=\\Device\\Harddisk0\\Partition1\\Games\\Some Title\\default.xbe\r\n', '192.0.2.11');
    assert.equal(answer.kind, 'debugger');
    assert.equal(answer.port, 2159);
    assert.equal(answer.attached, true);
    assert.equal(answer.waiting, false);
    assert.equal(answer.kernel, '0.5.13');
    assert.equal(answer.title, '\\Device\\Harddisk0\\Partition1\\Games\\Some Title\\default.xbe');
});

test('the debugger before the first title: an empty title', () => {
    const answer = parseAnswer('oxos_gdb name=a ip=10.0.2.100 mac=00:50:f2:00:00:01 port=2159 transport=network attached=0 waiting=1 kernel=k title=', 'x');
    assert.equal(answer.title, '');
    assert.equal(answer.waiting, true);
});

test("OXOS's FTP server", () => {
    assert.deepEqual(parseAnswer('oxos_ftp 00-50-F2-12-34-06 192.0.2.10', 's'), { kind: 'ftp', ip: '192.0.2.10', mac: '00:50:f2:12:34:06' });
});

test('other datagrams are not answers', () => {
    assert.equal(parseAnswer('OXOS?', '1.2.3.4'), undefined);
    assert.equal(parseAnswer('hello world', '1.2.3.4'), undefined);
});

test("MAC addresses: the console's is the debugger's with bit 0 clear", () => {
    assert.equal(normaliseMac('0:50:F2:12:34:7'), '00:50:f2:12:34:07');
    assert.equal(normaliseMac('nonsense'), '');
    assert.equal(consoleMac('00:50:f2:12:34:07'), '00:50:f2:12:34:06');
    assert.equal(consoleMac('00:50:f2:12:34:06'), '00:50:f2:12:34:06');
});

test("the debugger's answer with the title's ID and name", () => {
    const answer = parseAnswer('oxos_gdb name=oxos-gdb ip=192.0.2.11 mac=00:50:F2:12:34:07 port=2159 transport=both attached=0 waiting=0 '
        + 'kernel=0.5.14 title_id=58440001 title_name=Sample%20Title title=\\Device\\Harddisk0\\Partition1\\Games\\Sample Title\\default.xbe', '192.0.2.11');
    assert.equal(answer.titleId, '58440001');
    assert.equal(answer.titleName, 'Sample Title');
    assert.equal(answer.title, '\\Device\\Harddisk0\\Partition1\\Games\\Sample Title\\default.xbe');
    assert.equal(answer.kernel, '0.5.14');
});

test('empty title fields before the first title, and a percent sign', () => {
    const empty = parseAnswer('oxos_gdb name=a ip=1.2.3.4 mac=00:50:f2:00:00:01 port=2159 transport=network attached=0 waiting=1 kernel=k '
        + 'title_id= title_name= title=', 'x');
    assert.equal(empty.titleId, undefined);
    assert.equal(empty.titleName, undefined);
    const percent = parseAnswer('oxos_gdb name=a ip=1.2.3.4 mac=00:50:f2:00:00:01 port=2159 transport=network attached=0 waiting=0 kernel=k title_id=00000001 '
        + 'title_name=100%25%20Done title=\\Device\\CdRom0\\default.xbe', 'x');
    assert.equal(percent.titleName, '100% Done');
});
