#!/usr/bin/env python3
# Copyright (c) 2026 The CXD90057-CST contributors
# SPDX-License-Identifier: MIT
# -*- coding: utf-8 -*-
"""verify_scan.py -- 基线扫描命令行入口（无界面）。

规则：一次插拔只跑一批（认证挑战每次 USB 枚举只能用一次）。

用法
    python verify_scan.py --status    # 看进度
    python verify_scan.py --next      # 跑下一批（每批前请拔插一次）
    python verify_scan.py --report    # 全部跑完后出清单
    python verify_scan.py --reset     # 清空进度
    python verify_scan.py --check     # 只检查资源是否齐全，不连相机
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

# Windows 控制台默认 GBK，打印 ✅/❌ 这类符号会抛 UnicodeEncodeError。
# 保留控制台原编码（中文仍可读），只把无法编码的字符替换掉。
for _s in (sys.stdout, sys.stderr):
    try:
        _s.reconfigure(errors="replace")     # type: ignore[attr-defined]
    except Exception:                        # noqa: BLE001
        pass

from _lib import cp, paths, scan  # noqa: E402


def cmd_check() -> int:
    missing = paths.check()
    if missing:
        print("✗ 资源缺失：")
        for m in missing:
            print("   ", m)
        return 2
    print("✅ 资源齐全")
    print("   计划：", paths.SCAN_PLAN)
    print("   探针：", paths.PROBE_DIR)
    print("   载荷：", paths.PAYLOAD_DIR)
    return 0


def cmd_status() -> int:
    s = scan.status()
    print("扫描进度 %d / %d 批（共 %d 扇区）"
          % (s["done"], s["total_batches"], s["total_sectors"]))
    for r in s["rows"]:
        print("  批 %d  %s  %d 扇区%s"
              % (r["batch"], "✅" if r["done"] else "⏳", r["count"],
                 ("  差异 %d" % r["ndiff"]) if r["done"] else ""))
    if s["done"] < s["total_batches"]:
        print("\n下一步：拔插 USB → python verify_scan.py --next")
    else:
        print("\n全部完成 → python verify_scan.py --report")
    return 0


def cmd_next() -> int:
    r = scan.run_next()
    if r.get("error"):
        print("✗ %s" % r["error"])
        print("  → 拔插 USB 后重试")
        return 3
    if r.get("finished"):
        print("全部批次已完成 → --report")
        return 0
    print("批 %d 完成：差异 %d，还剩 %d 批"
          % (r["batch"], r["ndiff"], r["remain"]))
    if r["remain"]:
        print("→ 拔插 USB，再跑 --next")
    return 0


def cmd_report() -> int:
    r = scan.report()
    if r["missing"]:
        print("⚠ 还有 %d 批未跑：%s" % (len(r["missing"]), r["missing"]))
    print()
    print("════════ 基线差异报告 ════════")
    print("合计差异扇区：%d 个" % r["total"])
    for part, secs in r["per_partition"].items():
        if not secs:
            continue
        print()
        print("── %s（%d 个）──" % (part, len(secs)))
        for i in range(0, len(secs), 5):
            print("  " + "  ".join("0x%06X" % s for s in secs[i:i + 5]))
    print()
    print("文件：%s" % paths.SCAN_REPORT)
    return 0


def cmd_reset() -> int:
    scan.reset()
    print("进度已清空")
    return 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(
        description="A6700 v2.00 基线校验器（只读扫描 + CP 参数组核对）")
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--status", action="store_true", help="查看扫描进度")
    g.add_argument("--next", action="store_true", help="跑下一批（一次插拔一批）")
    g.add_argument("--report", action="store_true", help="生成差异清单")
    g.add_argument("--reset", action="store_true", help="清空扫描进度")
    g.add_argument("--check", action="store_true", help="只检查资源，不连相机")
    g.add_argument("--cp-status", dest="cp_status", action="store_true",
                   help="只读核对 CP 参数组是否等于出厂")
    g.add_argument("--cp-dump", dest="cp_dump", action="store_true",
                   help="只读导出 CP 参数组当前值")
    g.add_argument("--cp-restore", dest="cp_restore", action="store_true",
                   help="把偏离的 CP 参数组写回出厂值（需配合 --yes）")
    ap.add_argument("--yes", action="store_true", help="确认执行写类操作")
    a = ap.parse_args(argv)

    try:
        return _dispatch(a)
    except RuntimeError as e:
        # 无相机 / 未认证 / 读取不一致等，都是可预期的运行时状况，不是崩溃
        print()
        print("执行中止：%s" % e)
        print()
        print("常见处理：")
        print("  · 确认相机已开机并插好 USB，且设备管理器里显示为 054C:0E76")
        print("  · 若显示 054C:096F（HID），拔插一次 USB 线再试")
        print("  · 认证挑战每次 USB 枚举只能用一次 —— 失败请拔插，不要原地重试")
        return 2
    except KeyboardInterrupt:
        print()
        print("已取消")
        return 130


def _dispatch(a) -> int:
    if a.check:
        return cmd_check()
    if a.cp_status:
        return 0 if cp.status() else 1
    if a.cp_dump:
        cp.dump()
        return 0
    if a.cp_restore:
        return cp.restore(confirm=a.yes)
    if a.status:
        return cmd_status()
    if a.next:
        return cmd_next()
    if a.report:
        return cmd_report()
    return cmd_reset()


if __name__ == "__main__":
    sys.exit(main())
