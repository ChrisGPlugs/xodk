// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// What `monitor display` gave a debug session's screenshot: the debugger's line naming the frame on screen, or why there
// is none, worded after what failed. No VS Code in it, so the unit tests run it under plain Node
// (test/display_answer.test.js).

// The debugger's line naming the frame on screen (tools/xodk/xodk.py, parse_display), whole: the tool reads the aspect
// fields after the format too.
export const DISPLAY_LINE = /framebuffer\s+(none|0x[0-9a-fA-F]+\s+width\s+\d+\s+height\s+\d+\s+pitch\s+\d+\s+format\s+\w+)[^\r\n]*/;

// What came back for `monitor display`: the debug console's output while it was asked, the evaluate request's own
// result (a debug adapter gives a command's answer in one or the other), the request's error, and whether the title was
// stopped when it was asked (gdb runs no monitor command while the title runs).
export interface DisplayQuestion {
    output: string;
    result: string;
    error: string;
    stopped: boolean;
}

// The display line, or the failure to show.
export type DisplayAnswer = { line: string } | { failure: string };

export function readDisplayAnswer(question: DisplayQuestion): DisplayAnswer {
    const line = (question.output + '\n' + question.result).match(DISPLAY_LINE);
    if (line) {
        return { line: line[0] };
    }
    if (!question.stopped) {
        return { failure: 'the title did not stop for the screenshot within 5 s, so the debugger could not be asked for the frame' };
    }
    if (question.error) {
        return { failure: `\`monitor display\` failed: ${question.error.trim()}` };
    }
    const said = (question.result || question.output).trim();
    if (said) {
        return { failure: `\`monitor display\` answered "${said.length > 160 ? said.slice(0, 160) + '...' : said}"` };
    }
    return { failure: 'the console\'s debugger did not answer `monitor display` (screenshots need OXOS 0.6.8 or later)' };
}
