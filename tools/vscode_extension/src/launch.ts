// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// "Launch XBE…" on a console, as data: the path the user typed made a drive path, which way it goes (the launcher's
// FTP server while it answers, else the console's debugger), the xodk tool's arguments for it, the recent paths, and
// the folders a Browse… walks. No VS Code here, so the unit tests run it (test/launch.test.js).

import { ConsoleState } from './registry';

// The most recent paths kept for a console.
export const RECENT_PATHS = 10;

// The typed text as a drive path with backslashes (F:\Games\Sample Title\default.xbe, E:\Apps\x for a folder), from F:\...,
// F:/..., /F/... or a quoted path; or an error saying what is wrong.
export function consolePath(text: string): { path?: string; error?: string } {
    let path = text.trim().replace(/^"(.*)"$/, '$1').replace(/\//g, '\\');
    const ftpForm = /^\\([A-Za-z])(\\.*)?$/.exec(path);
    if (ftpForm) {
        path = `${ftpForm[1]}:${ftpForm[2] ?? '\\'}`;
    }
    if (!/^[A-Za-z]:(\\|$)/.test(path)) {
        return { error: 'a path on the console starts with its drive, e.g. F:\\Games\\Title\\default.xbe or E:\\Apps\\Title' };
    }
    path = path[0].toUpperCase() + path.slice(1);
    if (path.length === 2) {
        path += '\\';
    }
    path = path.length > 3 ? path.replace(/\\+$/, '') : path;
    if (/\\\\/.test(path)) {
        return { error: `${text.trim()}: an empty folder name` };
    }
    return { path };
}

// Whether a path names an XBE (else a folder, whose default.xbe is started).
export function isXbe(path: string): boolean {
    return /\.xbe$/i.test(path);
}

export type LaunchWay = 'launcher' | 'debugger' | 'none';

// How a title is started on the console: through the launcher's FTP server while it answers (XODK Dash, or OXOS's FTP
// server), else through the debugger while it answers (or, for a console added by hand or an xemu, which may not answer
// the discovery questions, at its address); else not at all.
export function launchWay(target: ConsoleState): LaunchWay {
    if (target.ftpAddress && (target.dashAnswering || target.ftpAnswering)) {
        return 'launcher';
    }
    if (target.debuggerAddress && (target.debuggerAnswering || target.source !== 'network')) {
        return 'debugger';
    }
    return 'none';
}

// The xodk tool's arguments that start path on target: `console launch PATH` with the FTP server when the launcher
// answers, and the debugger in any case (the tool goes to it when the FTP server does not answer).
export function launchArguments(target: ConsoleState, path: string): string[] | undefined {
    const way = launchWay(target);
    if (way === 'none') {
        return undefined;
    }
    return ['console', 'launch', path,
        ...(way === 'launcher' ? ['--ftp', target.ftpAddress!, ...(target.ftpActiveAddress ? ['--active-address', target.ftpActiveAddress] : [])] : []),
        ...(target.debuggerAddress ? ['--console', target.debuggerAddress] : [])];
}

// The recent paths with path first, once, at most RECENT_PATHS of them (paths compared without case, as FATX does).
export function addRecent(recent: string[], path: string): string[] {
    return [path, ...recent.filter((other) => other.toLowerCase() !== path.toLowerCase())].slice(0, RECENT_PATHS);
}

// Browse…: the folder above (undefined at the drives' list), and an entry's path in a folder ("" is the drives' list).
export function parentFolder(folder: string): string | undefined {
    if (folder === '') {
        return undefined;
    }
    if (/^[A-Z]:\\$/.test(folder)) {
        return '';
    }
    const parent = folder.replace(/\\[^\\]+$/, '');
    return /^[A-Z]:$/.test(parent) ? `${parent}\\` : parent;
}

export function childPath(folder: string, name: string): string {
    if (folder === '') {
        return `${name.toUpperCase()}:\\`;
    }
    return folder.endsWith('\\') ? `${folder}${name}` : `${folder}\\${name}`;
}
