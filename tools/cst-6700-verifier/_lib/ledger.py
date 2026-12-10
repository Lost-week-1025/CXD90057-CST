#!/usr/bin/env python3
# Copyright (c) 2026 The CXD90057-CST contributors
# SPDX-License-Identifier: MIT
# -*- coding: utf-8 -*-
"""ledger.py -- 变更台账：任何写操作都必须留下可追溯的记录。

为什么
    工具发出去之后，用户改出问题时，我们手上必须有一份"他到底改了什么、
    改了多少、改前改后是什么状态"的记录，否则无法排查。

设计
    * 追加写 JSONL（一行一条），永不覆盖 —— 崩溃也不会丢已有记录
    * 每条记录自带 **自校验**：记录里存 sha256，被篡改成对不上
    * 记录里嵌入 **工具版本 / 载荷版本 / 字段模型版本**，便于对齐复现
    * 不做任何隐私采集：只记设备的 USB PID，不记序列号（除非用户显式提供）

用法
    # 作为库
    from ledger import Ledger
    lg = Ledger(); entry = lg.begin(operation="write", payload=..., plan=...)
    lg.finish(entry, result=..., restore=...)

    # 命令行
    python ledger.py --list                  # 列出最近 20 条
    python ledger.py --show <id>             # 看某条详情
    python ledger.py --report                # 汇总统计
    python ledger.py --export out.zip        # 打包（排障用）
    python ledger.py --verify                # 校验全台账完整性
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
import zipfile
from datetime import datetime, timezone
from pathlib import Path

from . import paths
HERE = paths.RT
ROOT = paths.ROOT
LOG_DIR = paths.LOGS
LEDGER = LOG_DIR / "ledger.jsonl"
FIELDS = paths.FIELDS

from . import __version__ as TOOL_VERSION
SCHEMA = 1


# ---------------------------------------------------------------- 基础
def _now() -> str:
    return datetime.now(timezone.utc).astimezone().isoformat(timespec="seconds")


def _sha256_file(p: Path) -> str | None:
    try:
        h = hashlib.sha256()
        with open(p, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
        return h.hexdigest()
    except OSError:
        return None


def _model_version() -> dict:
    if not FIELDS.is_file():
        return {"present": False}
    b = FIELDS.read_bytes()
    try:
        m = json.loads(b)
        counts = m.get("totals", {})
    except Exception:                                    # noqa: BLE001
        counts = {}
    return {"present": True, "sha256": hashlib.sha256(b).hexdigest()[:16],
            "fields": counts.get("fields"), "changed": counts.get("changed_on_camera")}


def _seal(entry: dict) -> dict:
    """给记录加自校验：对除 seal 外的字段做规范化 JSON 后取 sha256。"""
    body = {k: v for k, v in entry.items() if k != "seal"}
    raw = json.dumps(body, sort_keys=True, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    entry["seal"] = hashlib.sha256(raw).hexdigest()
    return entry


def verify_seal(entry: dict) -> bool:
    got = entry.get("seal")
    body = {k: v for k, v in entry.items() if k != "seal"}
    raw = json.dumps(body, sort_keys=True, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    return got == hashlib.sha256(raw).hexdigest()


# ---------------------------------------------------------------- 台账
class Ledger:
    def __init__(self, path: Path = LEDGER):
        self.path = path
        self.path.parent.mkdir(parents=True, exist_ok=True)

    def begin(self, *, operation: str, payload: Path | None = None,
              plan: dict | None = None, device: dict | None = None,
              note: str = "") -> dict:
        ts = _now()
        entry = {
            "schema": SCHEMA,
            "ts": ts,
            "id": hashlib.sha256((ts + operation + str(payload)).encode()).hexdigest()[:12],
            "tool": Path(sys.argv[0]).name,
            "tool_version": TOOL_VERSION,
            "operation": operation,
            "device": device or {},
            "payload": ({"name": payload.name, "size": payload.stat().st_size,
                         "sha256": _sha256_file(payload)} if payload and payload.is_file() else None),
            "plan": plan or {},
            "model": _model_version(),
            "state": "started",
            "note": note,
        }
        return entry

    def finish(self, entry: dict, *, result: dict, before: dict | None = None,
               after: dict | None = None, restore: dict | None = None,
               error: str | None = None) -> dict:
        entry = dict(entry)
        entry["result"] = result
        entry["before"] = before or {}
        entry["after"] = after or {}
        entry["restore"] = restore or {}
        entry["error"] = error
        entry["state"] = "error" if error else "done"
        entry["finished_at"] = _now()
        entry = _seal(entry)
        with open(self.path, "a", encoding="utf-8") as f:
            f.write(json.dumps(entry, ensure_ascii=False) + "\n")
        return entry

    def entries(self) -> list[dict]:
        if not self.path.is_file():
            return []
        out = []
        with open(self.path, "r", encoding="utf-8") as f:
            for line in f:
                line = line.strip()
                if not line:
                    continue
                try:
                    out.append(json.loads(line))
                except json.JSONDecodeError:
                    out.append({"corrupt": line[:200]})
        return out


# ---------------------------------------------------------------- CLI
def cmd_list(n: int) -> int:
    lg = Ledger()
    es = [e for e in lg.entries() if "id" in e]
    if not es:
        print("台账为空：%s" % LEDGER)
        return 0
    print("%-13s %-19s %-8s %-10s %-6s %s"
          % ("id", "时间", "操作", "状态", "写入", "载荷"))
    for e in es[-n:]:
        r = e.get("result", {})
        print("%-13s %-19s %-8s %-10s %-6s %s"
              % (e["id"], e["ts"][:19], e.get("operation"), e.get("state", "?"),
                 r.get("written", "-"), (e.get("payload") or {}).get("name", "-")))
    return 0


def cmd_show(eid: str) -> int:
    lg = Ledger()
    for e in lg.entries():
        if e.get("id") == eid:
            print(json.dumps(e, indent=2, ensure_ascii=False))
            print("\n自校验: %s" % ("✅ 未篡改" if verify_seal(e) else "❌ 校验失败"))
            return 0
    print("找不到 %s" % eid)
    return 2


def cmd_report() -> int:
    lg = Ledger()
    es = [e for e in lg.entries() if "id" in e]
    print("台账 %s" % LEDGER)
    print("  记录数 %d" % len(es))
    if not es:
        return 0
    ops = {}
    for e in es:
        ops[e.get("operation")] = ops.get(e.get("operation"), 0) + 1
    print("  按操作: %s" % ops)
    bad = [e for e in es if not verify_seal(e)]
    print("  自校验失败: %d 条" % len(bad))
    total_written = sum(e.get("result", {}).get("written", 0) for e in es)
    total_restore_bad = sum(1 for e in es
                            if e.get("restore") and not all(e["restore"].values()))
    print("  累计写入扇区: %d" % total_written)
    print("  还原异常次数: %d" % total_restore_bad)
    print("\n最近 5 条:")
    for e in es[-5:]:
        print("  %s  %-7s %-6s written=%s"
              % (e["ts"][:19], e.get("operation"), e.get("state"),
                 e.get("result", {}).get("written", "-")))
    return 0


def cmd_verify() -> int:
    lg = Ledger()
    es = [e for e in lg.entries() if "id" in e]
    bad = [e for e in es if not verify_seal(e)]
    print("检查 %d 条，失败 %d 条" % (len(es), len(bad)))
    for e in bad[:10]:
        print("  ❌ %s %s" % (e.get("id"), e.get("ts")))
    return 0 if not bad else 1


def cmd_export(out: str) -> int:
    lg = Ledger()
    dst = Path(out)
    with zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as z:
        if LEDGER.is_file():
            z.write(LEDGER, "ledger.jsonl")
        if FIELDS.is_file():
            z.write(FIELDS, "a6700_fields.json")
        backups = HERE / "backup"
        if backups.is_dir():
            for p in sorted(backups.glob("*.before")):
                z.write(p, "backup/" + p.name)
        info = {
            "exported_at": _now(),
            "tool_version": TOOL_VERSION,
            "entries": len([e for e in lg.entries() if "id" in e]),
            "model": _model_version(),
        }
        z.writestr("export_info.json", json.dumps(info, indent=2, ensure_ascii=False))
    print("已打包 %s  %d B" % (dst, dst.stat().st_size))
    return 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--list", action="store_true")
    g.add_argument("--show", metavar="ID")
    g.add_argument("--report", action="store_true")
    g.add_argument("--verify", action="store_true")
    g.add_argument("--export", metavar="OUT")
    ap.add_argument("--n", type=int, default=20)
    a = ap.parse_args(argv)
    if a.list:
        return cmd_list(a.n)
    if a.show:
        return cmd_show(a.show)
    if a.report:
        return cmd_report()
    if a.verify:
        return cmd_verify()
    if a.export:
        return cmd_export(a.export)
    return 0


if __name__ == "__main__":
    sys.exit(main())
