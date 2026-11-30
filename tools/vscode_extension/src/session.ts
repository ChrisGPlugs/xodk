// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What F5 (an "xodk" debug configuration) does, as data: the steps to run before gdb (build and deploy, or wait for the
// debugger and name the title) and the cppdbg configuration it becomes. No VS Code here, so the unit tests check the
// resolution (test/session.test.js) and the xemu test runs the very same plan (test/end_to_end.js).

import { Console } from './consoles';

export const DEFAULT_DEPLOY_FOLDER = 'E:\\XODK-DEV';

export interface TitlePaths {
    // The title's folder (its Makefile), its debug build's symbols (main.elf) and the SDK's folder.
    folder: string;
    symbols: string;
    sdk: string;
}

// Where the plan finds the xodk tool (the extension's own copy) and, for a session without symbols, the empty i386 ELF
// that stands in for the program cppdbg requires (emptyElf).
export interface Helpers {
    tool: string;
    emptyElf: string;
}

export interface SessionSettings {
    gdbPath: string;
    oxosSymbols: string;
    deployFolder: string;
}

export interface Step {
    label: string;
    command: string;
    args: string[];
    cwd: string;
    env: Record<string, string>;
}

export interface Plan {
    steps: Step[];
    cppdbg: Record<string, unknown>;
}

// The deploy folder's last part names the title's folder for the debugger's title filter (\XODK-DEV\NAME\).
export function titleFilter(deployFolder: string, name: string): string {
    const parts = deployFolder.replace(/\//g, '\\').split(':').pop()!.split('\\').filter((part) => part);
    return `\\${parts.join('\\')}\\${name}\\`;
}

// The title's name on the console: its folder's name, as make's XODK_DEPLOY_NAME.
export function titleName(folder: string): string {
    return folder.replace(/[\\/]+$/, '').split(/[\\/]/).pop() ?? folder;
}

// The setup commands every XODK debug session gives gdb (as sdk/vscode/manual/launch.json has them).
export function setupCommands(oxosSymbols: string): Array<Record<string, unknown>> {
    return [
        { text: 'set confirm off' },
        { text: 'set remotetimeout 10' },
        { text: '-enable-pretty-printing', ignoreFailures: true },
        { text: 'set sysroot' },
        { text: `set solib-search-path ${oxosSymbols}`, ignoreFailures: true },
    ];
}

// The plan for request "launch" (build, deploy, the title waiting for gdb), "attach" with a title (wait for the
// debugger, tell it which title the symbols are for), or "attach" without one (title undefined: no symbols, for whatever
// runs, a retail title too: wait for the debugger and attach; no title named, no breakpoints).
export function planSession(request: string, name: string, target: Console, title: TitlePaths | undefined, settings: SessionSettings,
    helpers: Helpers): Plan {
    if (!target.debuggerAddress) {
        throw new Error(`${target.name} has no debugger address`);
    }
    if (!title && request !== 'attach') {
        throw new Error('debugging a title needs its folder (open it in VS Code)');
    }
    const deployFolder = settings.deployFolder || target.deployFolder || '';
    const environment: Record<string, string> = {
        XODK_CONSOLE: target.debuggerAddress,
        XODK_FTP: target.ftpAddress ?? '',
        XODK_FTP_ACTIVE: target.ftpActiveAddress ?? '',
        XODK_DEPLOY_FOLDER: settings.deployFolder,
        XODK_GDB: settings.gdbPath,
    };
    const tool = ['-I', helpers.tool];
    const cwd = title?.folder ?? helpers.emptyElf.replace(/[\\/][^\\/]*$/, '');
    const wait: Step = {
        label: "waiting for the console's debugger",
        command: 'python3',
        args: [...tool, 'wait', target.debuggerAddress],
        cwd,
        env: environment,
    };
    let steps: Step[];
    if (!title) {
        steps = [wait];
    } else if (request === 'attach') {
        steps = [wait, {
            label: 'naming the title for the debugger',
            command: 'python3',
            args: [...tool, 'monitor', target.debuggerAddress, 'title', titleFilter(deployFolder || DEFAULT_DEPLOY_FOLDER, titleName(title.folder))],
            cwd,
            env: environment,
        }];
    } else {
        steps = [{ label: 'building and sending the title', command: 'make', args: ['-j8', 'XODK_DEBUG=yes', 'deploy'], cwd, env: environment }];
    }
    const cppdbg = {
        type: 'cppdbg',
        request: 'launch',
        name,
        program: title?.symbols ?? helpers.emptyElf,
        cwd,
        MIMode: 'gdb',
        miDebuggerPath: settings.gdbPath,
        miDebuggerServerAddress: target.debuggerAddress,
        useExtendedRemote: true,
        stopAtEntry: false,
        setupCommands: setupCommands(settings.oxosSymbols),
    };
    return { steps, cppdbg };
}
