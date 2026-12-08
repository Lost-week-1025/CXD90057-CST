#!/usr/bin/env python3
# Copyright (c) 2026 The CXD90057-CST contributors
# SPDX-License-Identifier: MIT
# -*- coding: utf-8 -*-
"""scan -- 基线扫描（分批、可续跑）。

规则
    一次插拔只跑一批（M13）。状态落盘，随时可续。
"""
from __future__ import annotations

import json
from datetime import datetime
from pathlib import Path

from . import channel, paths


def load_plan() -> dict:
    return json.loads(paths.SCAN_PLAN.read_text(encoding="utf-8"))


def load_state() -> dict:
    if paths.SCAN_STATE.is_file():
        return json.loads(paths.SCAN_STATE.read_text(encoding="utf-8"))
    return {"batches": {}}


def save_state(s: dict) -> None:
    paths.ensure_dirs()
    paths.SCAN_STATE.write_text(json.dumps(s, indent=1, ensure_ascii=False), encoding="utf-8")


def status() -> dict:
    plan = load_plan()
    st = load_state()
    rows = []
    for b in plan["batches"]:
        rec = st["batches"].get(str(b["batch"]))
        rows.append({
            "batch": b["batch"],
            "count": b["count"],
            "done": rec is not None,
            "ndiff": rec["ndiff"] if rec else None,
        })
    done = sum(1 for r in rows if r["done"])
    return {"total_batches": len(plan["batches"]), "done": done,
            "total_sectors": plan["total_sectors"], "rows": rows}


def run_next() -> dict:
    """跑下一批。返回 {ok, batch, ndiff, remain, error}。"""
    plan = load_plan()
    st = load_state()
    todo = [b for b in plan["batches"] if str(b["batch"]) not in st["batches"]]
    if not todo:
        return {"ok": True, "finished": True, "remain": 0}
    b = todo[0]
    probe = paths.PROBE_DIR / b["file"]
    if not probe.is_file():
        return {"ok": False, "error": "探针缺失: %s" % probe}

    try:
        s = channel.run_payload(probe)
    except RuntimeError as e:
        return {"ok": False, "error": str(e)}

    bitmap = int.from_bytes(s[8:16], "little")
    rec = {"n": s[1], "ndiff": s[2], "first": s[3], "bitmap": bitmap,
           "at": datetime.now().isoformat(timespec="seconds")}
    st["batches"][str(b["batch"])] = rec
    save_state(st)
    return {"ok": True, "batch": b["batch"], "ndiff": rec["ndiff"],
            "remain": len(plan["batches"]) - len(st["batches"])}


def report() -> dict:
    plan = load_plan()
    st = load_state()
    sec_part = {}
    for part, secs in plan["partitions"].items():
        for s in secs:
            sec_part[s] = part

    per_part: dict[str, list[int]] = {p: [] for p in plan["partitions"]}
    missing = []
    for b in plan["batches"]:
        rec = st["batches"].get(str(b["batch"]))
        if not rec:
            missing.append(b["batch"])
            continue
        for i, sec in enumerate(b["sectors"]):
            if (rec["bitmap"] >> i) & 1:
                per_part.setdefault(sec_part.get(sec, "?"), []).append(sec)

    lines = ["# 基线差异扫描报告", "",
             "生成：%s" % datetime.now().isoformat(timespec="seconds"),
             "参考：官方 v2.00 包 0700_part_image", ""]
    if missing:
        lines += ["> ⚠ 未完成批次：%s" % missing, ""]
    lines += ["| 分区 | 差异扇区数 |", "|---|---:|"]
    for p, secs in per_part.items():
        lines.append("| %s | %d |" % (p, len(set(secs))))
    lines.append("")
    for p, secs in per_part.items():
        if not secs:
            continue
        lines += ["### %s（%d）" % (p, len(set(secs))), "", "```"]
        lines += ["0x%06X" % s for s in sorted(set(secs))]
        lines += ["```", ""]
    paths.ensure_dirs()
    paths.SCAN_REPORT.write_text("\n".join(lines), encoding="utf-8")

    return {"missing": missing,
            "per_partition": {p: sorted(set(v)) for p, v in per_part.items()},
            "total": sum(len(set(v)) for v in per_part.values())}


def reset() -> None:
    if paths.SCAN_STATE.is_file():
        paths.SCAN_STATE.unlink()
