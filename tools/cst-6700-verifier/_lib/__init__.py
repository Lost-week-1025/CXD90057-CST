#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""_lib -- Project CST-6700 的工具库（模块化）。

设计原则
    * 每个模块只做一件事，互不依赖（除 channel 是底层）
    * 全部可以在没有相机的情况下 import 和测试
    * UI 层只调这里，不直接碰 senser / 载荷

模块
    paths      路径与常量
    ledger     变更台账
    channel    相机通道（认证 / mount / 读写 / 还原）
    scan       基线扫描（分批、可续跑）
    patch      补丁生成与校验
    verify     AP 校验
"""
from __future__ import annotations

__version__ = "1.1.0"
__all__ = ["paths", "ledger", "channel", "scan", "patch", "verify", "cp"]
