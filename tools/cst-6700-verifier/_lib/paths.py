#!/usr/bin/env python3
# Copyright (c) 2026 The CXD90057-CST contributors
# SPDX-License-Identifier: MIT
# -*- coding: utf-8 -*-
"""paths -- 全项目路径与常量的唯一来源（可移植版）。

三种运行形态都支持：
    源码运行       ROOT = 仓库根
    PyInstaller    RES  = _MEIPASS（只读资源），APP_DIR = exe 所在目录（可写）
    子项目嵌入     ROOT = cst-6700-verifier/
"""
from __future__ import annotations

import sys
from pathlib import Path

if getattr(sys, "frozen", False):
    ROOT = Path(getattr(sys, "_MEIPASS", Path(sys.executable).parent))
    APP_DIR = Path(sys.executable).parent       # 可写数据放 exe 旁边
    RES = ROOT                                  # 只读资源（打包进 _MEIPASS）
else:
    ROOT = Path(__file__).resolve().parent.parent
    APP_DIR = ROOT
    RES = ROOT

# 只读资源（相对项目根）
RES_DIR = RES / "res"
PAYLOAD_DIR = RES_DIR / "payloads"
PROBE_DIR = RES_DIR / "probes"
RUNTIME_JSON = RES_DIR / "runtime.json"
BUNDLE_MANIFEST = RES_DIR / "bundle-manifest.json"

# 可写数据
DATA = APP_DIR / "_data"
LOGS = APP_DIR / "_logs"
BACKUP = DATA / "backup"

# 数据文件
FIELDS = RES_DIR / "a6700_fields.json"
SCAN_PLAN = RES_DIR / "baseline_ref_plan.json"
SCAN_STATE = DATA / "scan_state.json"
SCAN_REPORT = DATA / "scan_report.md"

# 载荷（只有 probe 会被扫描用到；写类已锁定）
# 开源发行版只带只读探针；写类载荷不随仓库分发。
PAYLOADS = {
    "probe": PAYLOAD_DIR / "probe_baseline.so",
    "diff": PAYLOAD_DIR / "probe_diff.so",
}

# 兼容旧引用（源码树里才有，子项目/发行版为空目录）
RT = ROOT / "_rt"
BOOT = RT / "boot0probe"
DEC = Path("")            # 发行版不需要
CHAN = Path("")           # SDK 已内置，不需要外部通道目录

# 设备
SONY_VID = 0x054C
PID_NAMES = {
    (0x054C, 0x0E76): "MSC 正常模式",
    (0x054C, 0x0336): "服务模式",
    (0x054C, 0x0D68): "Linux 已启动但载荷没跑成",
    (0x18D1, 0x4EE0): "fastboot",
}


def ensure_dirs() -> None:
    for d in (DATA, LOGS, BACKUP):
        d.mkdir(parents=True, exist_ok=True)


def check() -> list[str]:
    """返回缺失的必需资源；空列表表示齐全。"""
    missing = []
    for p in (SCAN_PLAN, FIELDS, RUNTIME_JSON, BUNDLE_MANIFEST):
        if not p.is_file():
            missing.append(str(p))
    if not PROBE_DIR.is_dir():
        missing.append(str(PROBE_DIR))
    for name in ("libusb-1.0.dll",):
        if not (RES_DIR / "vendor" / name).is_file():
            missing.append(str(RES_DIR / "vendor" / name))
    return missing
