// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors
//
// Launch XBE… end to end against xemu (offscreen, one boot), with the extension's compiled modules
// (build/vscode_extension/out) and the xodk tool as the extension runs them: two samples on the disk before the boot
// (E:\Apps\threads, E:\Apps\hello); a path that is not there reported as such; threads started by its folder's path
// through XODK Dash's FTP server; then, with threads running (no launcher), hello started by its XBE's path through the
// debugger; each time the console's label names the new title.
//     XODK_EXTENSION_OUT=build/vscode_extension/out node tools/vscode_extension/end_to_end/launch_xbe.js [-- prepare options]

const fs = require('fs');
const os = require('os');
const path = require('path');
const out = process.env.XODK_EXTENSION_OUT;
const { readXemuFolder, scanNetwork } = require(`${out}/discovery.js`);
const { ConsoleRegistry } = require(`${out}/registry.js`);
const { consolePath, launchArguments, launchWay } = require(`${out}/launch.js`);
const { run } = require(`${out}/tool.js`);

const XODK = path.resolve(__dirname, '../../..');
const TOOL = `${XODK}/tools/xodk/xodk.py`;
const CONSOLE = `${XODK}/tests/common/xemu_console.py`;
const SAMPLES = `${XODK}/build/sdk/xodk/samples`;
const quiet = () => undefined;
const sleep = (milliseconds) => new Promise((resolve) => setTimeout(resolve, milliseconds));
let failures = 0;

function check(name, passed, detail = '') {
    if (!passed) {
        failures++;
    }
    console.log(`launch_xbe: ${passed ? 'PASS' : 'FAIL'} ${name} ${detail}`);
}

// Scans the xemu's discovery ports until its state passes test (or 90 s); returns the last state.
async function waitFor(registry, base, test) {
    let state;
    for (let attempt = 0; attempt < 45; attempt++) {
        const replies = await scanNetwork(1500, base.discoveryAddresses);
        registry.observeConfigured(base, replies.filter((reply) => reply.from.startsWith('127.0.0.1:')).map((reply) => reply.answer), Date.now());
        state = registry.consoles(Date.now())[0];
        if (test(state)) {
            return state;
        }
        await sleep(500);
    }
    return state;
}

async function launch(state, typed) {
    const { path: consoleDrivePath } = consolePath(typed);
    return run('python3', ['-I', TOOL, ...launchArguments(state, consoleDrivePath)], XODK, {}, quiet, 120);
}

async function main() {
    const began = Date.now();
    const folder = fs.mkdtempSync(path.join(os.tmpdir(), 'xodk_launch_xbe_'));
    const files = ['--file', `${SAMPLES}/system/threads/build/xbox/default.xbe=E:\\Apps\\threads\\default.xbe`,
        '--file', `${SAMPLES}/basics/hello/build/xbox/default.xbe=E:\\Apps\\hello\\default.xbe`];
    const prepared = await run('python3', ['-I', CONSOLE, 'prepare', folder, ...files, ...process.argv.slice(2)], XODK, {}, quiet, 300);
    check('two samples on the disk before the boot', prepared.code === 0, prepared.output.slice(-500));
    const started = await run('python3', ['-I', CONSOLE, 'start', folder], XODK, {}, quiet, 300);
    check('xemu started (offscreen, free ports)', started.code === 0);
    try {
        const base = readXemuFolder(folder);
        const registry = new ConsoleRegistry();
        let state = await waitFor(registry, base, (entry) => entry.dashAnswering && entry.debuggerAnswering);
        check('XODK Dash and the debugger answer', state.dashAnswering && state.debuggerAnswering, state.label);
        check('with the dash: through the launcher', launchWay(state) === 'launcher');

        const missing = await launch(state, 'E:\\Apps\\nothing_here');
        check('a path that is not there: reported', missing.code !== 0 && /no such XBE/.test(missing.output), missing.output.trim().split('\n').pop());

        const byFolder = await launch(state, 'E:/Apps/threads/');
        check('threads started by its folder through the launcher', byFolder.code === 0, byFolder.output.trim().split('\n').pop());
        state = await waitFor(registry, base, (entry) => /\(Threads\)$/.test(entry.label));
        check("the console's label names it", /\(Threads\)$/.test(state.label), `${state.label}: ${state.details[1]}`);
        check('without the dash: through the debugger', !state.dashAnswering && launchWay(state) === 'debugger');

        const byDebugger = await launch(state, 'E:\\Apps\\hello\\default.xbe');
        check('hello started by its path through the debugger', byDebugger.code === 0, byDebugger.output.trim().split('\n').pop());
        state = await waitFor(registry, base, (entry) => /\(Hello\)$/.test(entry.label));
        check("the console's label names it", /\(Hello\)$/.test(state.label), `${state.label}: ${state.details[1]}`);
    } finally {
        await run('python3', ['-I', CONSOLE, 'stop', folder], XODK, {}, quiet, 60);
        fs.rmSync(folder, { recursive: true, force: true });
    }
    console.log(`[launch xbe: ${failures} failed, ${((Date.now() - began) / 1000).toFixed(0)} s]`);
    process.exit(failures ? 1 : 0);
}

main();
