#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors
"""Writes sdk/agents/findings.md from the profiler's one rules table (PROFILE_FINDING_RULES in tools/xodk/xodk.py).
Run after changing rules: python3 tools/generate_agent_findings.py; --check exits 1 when the file is stale."""
import importlib.util
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("xodk", ROOT / "tools" / "xodk" / "xodk.py")
xodk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(xodk)


def metric(rule_id, rule):
    category = rule["category"]
    if rule_id == "hitches":
        return "frames.longestMilliseconds and frames.overBudget"
    if category == "frame":
        return "frames.averageMilliseconds and frames.overBudget"
    if category == "bottleneck":
        return "verdict.bottleneck, waits.swap and gpu.averageMilliseconds"
    if rule_id == "span_dominates":
        return "the top span's selfMilliseconds a frame"
    if category == "cpu":
        return "cpu.self[0].share, cpu.titleLines or cpu.threads"
    if category == "counters":
        return "cpu.counters.rates and the per-function counts"
    if category == "threads":
        return "blocks and switches (waits, preemptions, ready time)"
    if category == "draws":
        return "draws.perFrame, averageMicroseconds, groupsSent or stagedKilobytesPerFrame"
    if category == "gpu":
        return "capturedFrame.overdraw, costliest or full-screen draws"
    if category == "nv2a":
        return "nv2a.findings[].gpuMilliseconds, capturedFrame or profile whatif GPU ms"
    if category == "memory":
        return "memory counters, allocations.outstandingBytes, churn or resources"
    if category == "io":
        return "files.slowest, files.bySite or files.byPath"
    if category == "audio":
        return "audio dryMarks, buffered ms or the audio mix span"
    return "overwritten, captureQuality.trust or gaps"


lines = [
    "# Profiler findings for coding agents",
    "",
    "Generated from the profiler's rules table (`PROFILE_FINDING_RULES` in `tools/xodk/xodk.py`); do not edit by",
    "hand. Each entry gives what it means, how to confirm it, fixes in order of effort, the metric that must move,",
    "the feature page and the sample. Capture quality findings print before performance findings; a finding never",
    "fires on xemu timings. Work through the loop in `optimize.md`.",
    "",
]
order = list(xodk.PROFILE_FINDING_RULES)
for category, title in (("capture", "Capture quality"), ("frame", "Frame"), ("bottleneck", "Bottleneck"),
                        ("cpu", "CPU"), ("threads", "Threads"), ("draws", "Draw submission"), ("gpu", "GPU"),
                        ("nv2a", "NV2A pipeline"), ("memory", "Memory"), ("io", "File I/O"), ("audio", "Audio"),
                        ("counters", "Hardware counters")):
    ids = [rule_id for rule_id in order if xodk.PROFILE_FINDING_RULES[rule_id]["category"] == category]
    if not ids:
        continue
    lines += [f"## {title}", ""]
    for rule_id in ids:
        rule = xodk.PROFILE_FINDING_RULES[rule_id]
        learn = rule["learn"].replace("docs/profiler/", "../../docs/profiler/").replace("docs/", "../../docs/")
        sample = ("../../" + rule["sample"].replace("samples/", "samples/", 1) + "/README.md") if rule.get("sample") else ""
        thresholds = ", ".join(f"`{key}` {value}" for key, value in rule["thresholds"].items())
        lines.append(f"### {rule_id}")
        lines.append("")
        lines.append(f"- **Means:** {rule.get('means', rule_id)}")
        lines.append(f"- **Severity, confidence:** {rule['severity']}, {rule['confidence']}.")
        confirm = "Read `where` and `evidence` (metric, value, threshold) in the report; check `verdict.trust` first."
        if rule.get("captureMore"):
            confirm += f" If the data is missing, capture with `{rule['captureMore']}`."
        lines.append(f"- **Confirm:** {confirm}")
        lines.append(f"- **Fixes, cheapest first:** " + " ".join(rule["fix"]))
        lines.append(f"- **Metric that must move:** {metric(rule_id, rule)}.")
        if thresholds:
            lines.append(f"- **Thresholds:** {thresholds}.")
        links = [f"[feature page]({learn})"]
        if sample:
            links.append(f"[sample]({sample})")
        lines.append(f"- **Learn and try:** " + ", ".join(links) + ".")
        lines.append("")
text = "\n".join(lines).rstrip() + "\n"
out = ROOT / "sdk" / "agents" / "findings.md"
if "--check" in sys.argv:
    if not out.exists() or out.read_text() != text:
        print(f"{out} is stale: run python3 tools/generate_agent_findings.py", file=sys.stderr)
        sys.exit(1)
    print(f"{out}: up to date")
else:
    out.write_text(text)
    print(f"wrote {out} ({len(xodk.PROFILE_FINDING_RULES)} rules)")
