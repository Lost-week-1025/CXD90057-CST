#!/usr/bin/env python3
# Copyright (c) 2026 The CXD90057-CST contributors
# SPDX-License-Identifier: MIT
# -*- coding: utf-8 -*-
"""main.py -- CST-6700 Verifier 单一入口。

同一个 exe 两种用法：

    双击 / 不带参数         → 图形界面
    带任何以 - 开头的参数   → 命令行（等同 verify_scan.py）

    CST-6700-Verifier.exe --check
    CST-6700-Verifier.exe --cp-status
    CST-6700-Verifier.exe --cp-restore --yes

打包时用 `--console`（保证命令行能输出），图形界面启动后自动隐藏控制台窗口。
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))


def _is_cli(argv: list[str]) -> bool:
    """有任何以 - 开头的参数就走命令行。"""
    return any(a.startswith("-") for a in argv[1:])


def _hide_console() -> None:
    """图形界面模式下隐藏控制台窗口（只在打包版里做，避免影响从源码运行）。"""
    if not getattr(sys, "frozen", False):
        return
    try:
        import ctypes

        hwnd = ctypes.windll.kernel32.GetConsoleWindow()
        if hwnd:
            ctypes.windll.user32.ShowWindow(hwnd, 0)      # SW_HIDE
    except Exception:                                      # noqa: BLE001
        pass


def _run_cli() -> int:
    from verify_scan import main as cli_main
    return cli_main(sys.argv[1:])


def _run_gui() -> int:
    _hide_console()
    # 复用 ui/app.py 自带的启动逻辑（含异常捕获与 crash.log）
    from ui.app import main as gui_main
    return gui_main()


def main() -> int:
    if _is_cli(sys.argv):
        return _run_cli()
    return _run_gui()


if __name__ == "__main__":
    sys.exit(main())
