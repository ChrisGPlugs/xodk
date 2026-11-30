// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors
//
// The extension end to end against xemu (offscreen), with the extension's own compiled modules
// (build/vscode_extension/out): xemu started as `xodk xemu start` does it, found from its folder and asked over its
// forwarded discovery ports (XODK Dash and OXOS's debugger); the system/threads sample started as an unknown title
// and attached without symbols: registers, memory, threads, disassembly, continue and pause, detach, the title still
// running; XODK Dash started again through the debugger; then F5 planned for tests/remote_debugging and run (build,
// deploy, the title waiting) and gdb given the resolved cppdbg configuration: breakpoint, step, variable. One boot for all of it, in a work folder of its
// own (tests/common/xemu_console.py: the disk written before the boot, free ports), so runs can go side by side:
//     XODK_EXTENSION_OUT=build/vscode_extension/out node tools/vscode_extension/end_to_end/run.js [-- prepare options]
// The prepare options name OXOS's files (--bios, --debugger; default OXOS's release build).

const fs = require('fs');
const path = require('path');
const out = process.env.XODK_EXTENSION_OUT;
const { readXemuFolder, scanNetwork } = require(`${out}/discovery.js`);
const { ConsoleRegistry } = require(`${out}/registry.js`);
const { planSession } = require(`${out}/session.js`);
const { run } = require(`${out}/tool.js`);
const { emptyI386Elf } = require(`${out}/empty_elf.js`);

const XODK = path.resolve(__dirname, '../../..');
const TOOL = `${XODK}/tools/xodk/xodk.py`;
const CONSOLE = `${XODK}/tests/common/xemu_console.py`;
const settings = { gdbPath: '/usr/bin/gdb-multiarch', oxosSymbols: '', deployFolder: '' };
let failures = 0;

function check(name, passed, detail = '') {
    if (!passed) {
        failures++;
    }
    console.log(`extension_end_to_end: ${passed ? 'PASS' : 'FAIL'} ${name} ${detail}`);
}

const quiet = () => undefined;
const sleep = (milliseconds) => new Promise((resolve) => setTimeout(resolve, milliseconds));

// Asks the xemu's own discovery ports until what is wanted answers ('both': XODK Dash and the debugger), or 120 s.
async function askXemu(target, wanted = 'both') {
    let own = [];
    for (let attempt = 0; attempt < 60; attempt++) {
        const replies = await scanNetwork(1500, target.discoveryAddresses);
        own = replies.filter((reply) => reply.from.startsWith('127.0.0.1:')).map((reply) => reply.answer);
        const kinds = new Set(own.map((answer) => answer.kind));
        if (wanted === 'both' ? kinds.has('dash') && kinds.has('debugger') : kinds.has(wanted)) {
            return own;
        }
        await sleep(500);
    }
    return own;
}

// gdb with the resolved configuration's program, setupCommands and server, then the checks in checks.py (FLOW).
async function gdb(flow, cppdbg) {
    const args = ['-nx', '-batch', '-q'];
    for (const command of cppdbg.setupCommands.filter((command) => !command.text.startsWith('-'))) {
        args.push('-ex', command.text);
    }
    args.push('-ex', 'set pagination off', '-ex', `python FLOW = '${flow}'`,
        '-ex', `python TARGET = 'extended-remote ${cppdbg.miDebuggerServerAddress}'`, '-x', path.join(__dirname, 'checks.py'), cppdbg.program);
    const result = await run(cppdbg.miDebuggerPath, args, cppdbg.cwd, {}, quiet, 240);
    const lines = result.output.split('\n').filter((line) => line.startsWith('extension_end_to_end:'));
    for (const line of lines) {
        console.log(line);
        if (line.includes(' FAIL ')) {
            failures++;
        }
    }
    if (!lines.some((line) => line.includes('done'))) {
        failures++;
        console.log(result.output.slice(-2500));
    }
}

async function runSteps(plan) {
    for (const step of plan.steps) {
        const result = await run(step.command, step.args, step.cwd, step.env, quiet, 600);
        check(`step: ${step.label}`, result.code === 0, result.code === 0 ? '' : result.output.slice(-1500));
        if (result.code !== 0) {
            return false;
        }
    }
    return true;
}

async function main() {
    const began = Date.now();
    const folder = fs.mkdtempSync(path.join(require('os').tmpdir(), 'xodk_extension_'));
    const prepared = await run('python3', ['-I', CONSOLE, 'prepare', folder, ...process.argv.slice(2)], XODK, {}, quiet, 300);
    check('the disk written before the boot', prepared.code === 0, prepared.output.slice(-800));
    const started = await run('python3', ['-I', CONSOLE, 'start', folder], XODK, {}, quiet, 300);
    check('xemu started (offscreen, free ports)', started.code === 0, started.output.trim().split('\n').pop());
    try {
        let target = readXemuFolder(folder);
        check('the xemu folder is a running console', target?.xemuRunning === true && /^localhost:\d+$/.test(target.debuggerAddress ?? ''),
            `${target?.debuggerAddress} ${JSON.stringify(target?.discoveryAddresses)}`);
        const answers = await askXemu(target);
        const dash = answers.find((answer) => answer.kind === 'dash');
        const debuggerAnswer = answers.find((answer) => answer.kind === 'debugger');
        check("XODK Dash answers XODK? on the forwarded port", dash !== undefined, dash ? `dev_folder ${dash.facts.dev_folder}` : '');
        check("OXOS's debugger answers OXOS-GDB? on the forwarded port", debuggerAnswer !== undefined,
            debuggerAnswer ? `${debuggerAnswer.name} ${debuggerAnswer.ip}:${debuggerAnswer.port} attached=${debuggerAnswer.attached}` : '');
        const registry = new ConsoleRegistry();
        registry.observeConfigured(target, answers, Date.now());
        const [shown] = registry.consoles(Date.now());
        check('the console entry shows what runs', /\(XODK Dash\)$/.test(shown.label) && shown.dashAnswering, `${shown.label}: ${shown.details.join(' | ')}`);

        const helpers = { tool: TOOL, emptyElf: path.join(require('os').tmpdir(), `xodk_no_symbols_${process.pid}.elf`) };
        fs.writeFileSync(helpers.emptyElf, emptyI386Elf());

        // An unknown title: the threads sample started with no wait, attached without symbols.
        const sample = `${XODK}/build/sdk/xodk/samples/system/threads/build/xbox`;
        const deployed = await run('python3', ['-I', TOOL, 'deploy', sample, '--name', 'unknown_title', '--ftp', target.ftpAddress,
            '--active-address', target.ftpActiveAddress, '--console', target.debuggerAddress, '--no-wait'], XODK, {}, quiet, 300);
        check('an unknown title started without a wait for gdb', deployed.code === 0, deployed.code === 0 ? '' : deployed.output.slice(-800));
        await sleep(8000);
        const attach = planSession('attach', 'XODK: no symbols', target, undefined, settings, helpers);
        check('the no-symbols plan has no title and the empty program', attach.steps.length === 1 && attach.cppdbg.program === helpers.emptyElf);
        if (await runSteps(attach)) {
            await gdb('nosymbols', attach.cppdbg);
        }
        await sleep(3000);
        const after = (await askXemu(target, 'debugger')).find((answer) => answer.kind === 'debugger');
        check('after the detach the title runs on, no gdb attached', after !== undefined && !after.attached && /unknown_title/.test(after.title),
            after ? `attached=${after.attached} title=${after.title}` : 'no answer');
        registry.observeConfigured(target, after ? [after] : [], Date.now());
        const running = registry.consoles(Date.now())[0];
        check("the console's label names the running title (the debugger's title_name)", running.label.endsWith('(Threads)') && !running.dashAnswering,
            `${running.label}: ${running.details.join(' | ')}`);

        // XODK Dash back through the debugger, then F5 with symbols: the test title built, deployed and attached.
        const relaunched = await run('python3', ['-I', TOOL, 'monitor', target.debuggerAddress, 'launch', 'C:\\OXOS\\apps\\xodk_dash.xbe'], XODK, {}, quiet, 60);
        check('XODK Dash started again through the debugger', relaunched.code === 0, relaunched.output.trim().slice(-300));
        check('XODK Dash answers again', (await askXemu(target, 'dash')).some((answer) => answer.kind === 'dash'));
        const titleFolder = `${XODK}/tests/remote_debugging`;
        const printed = await run('make', ['-s', '--no-print-directory', 'XODK_DEBUG=yes', 'print-sdk', 'print-symbols'], titleFolder, {}, quiet, 300);
        const [sdk, symbols] = printed.output.trim().split('\n').slice(-2);
        const launch = planSession('launch', 'XODK: debug on the console', target, { folder: titleFolder, sdk, symbols: symbols.replace(/main\.exe$/, 'main.elf') },
            settings, helpers);
        if (await runSteps(launch)) {
            await gdb('symbols', launch.cppdbg);
        }
        fs.unlinkSync(helpers.emptyElf);
    } finally {
        await run('python3', ['-I', CONSOLE, 'stop', folder], XODK, {}, quiet, 60);
        fs.rmSync(folder, { recursive: true, force: true });
    }
    console.log(`[extension end to end: ${failures} failed, ${((Date.now() - began) / 1000).toFixed(0)} s]`);
    process.exit(failures ? 1 : 0);
}

main();
