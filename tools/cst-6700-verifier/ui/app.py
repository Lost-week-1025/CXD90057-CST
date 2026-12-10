#!/usr/bin/env python3
# Copyright (c) 2026 The CXD90057-CST contributors
# SPDX-License-Identifier: MIT
# -*- coding: utf-8 -*-
"""app.py -- CST-6700 Verifier 图形界面。

依赖 _lib（纯逻辑），UI 只负责展示与调度。
运行：python ui/app.py
"""
from __future__ import annotations

import sys
import threading
import time
import traceback
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

from PySide6.QtCore import Qt, QThread, Signal
from PySide6.QtGui import (QColor, QFont, QIcon, QLinearGradient, QPainter, QPainterPath, QPixmap)
from PySide6.QtWidgets import (QApplication, QDialog, QFrame, QHBoxLayout, QLabel, QListWidget,
                               QListWidgetItem, QMainWindow, QMessageBox, QPlainTextEdit,
                               QProgressBar, QPushButton, QStackedWidget, QVBoxLayout,
                               QWidget)

from _lib import __version__ as LIB_VERSION
from _lib import channel, cp, ledger, paths, scan

ASSETS = Path(__file__).resolve().parent / "assets"
AUTHOR_EMAIL = "2504358486@qq.com"

APP_NAME = "CST-6700 Verifier"
APP_SUB = "A6700 · FW 2.00 · 基线扫描与恢复"
VERSION = LIB_VERSION          # 单一来源：_lib/__init__.py

# 回滚链路已在真机验证通过 —— 界面解锁
ROLLBACK_LOCKED = False

THEME = """
QWidget { background:#14161a; color:#e6e8eb; font-family:'Microsoft YaHei UI','Segoe UI'; font-size:13px; }
QFrame#side { background:#0e1013; border-right:1px solid #23262c; }
QListWidget { background:transparent; border:none; outline:0; }
QListWidget::item { padding:11px 14px; border-radius:8px; margin:2px 8px; color:#9aa3ad; }
QListWidget::item:selected { background:#1f2937; color:#7dd3fc; }
QListWidget::item:hover { background:#1a1d22; color:#dbeafe; }
QLabel#title { font-size:17px; font-weight:600; color:#f1f5f9; }
QLabel#sub { font-size:11px; color:#64748b; }
QLabel#h1 { font-size:20px; font-weight:600; color:#f8fafc; }
QLabel#muted { color:#8b949e; font-size:12px; }
QPushButton { background:#1f6feb; color:#fff; border:none; border-radius:7px; padding:9px 18px; font-weight:600; }
QPushButton:hover { background:#2f81f7; }
QPushButton:disabled { background:#2a2f37; color:#5b6672; }
QPushButton#ghost { background:#1a1d22; color:#c9d1d9; border:1px solid #2d333b; }
QPushButton#ghost:hover { background:#22272e; }
QPushButton#danger { background:#b62324; }
QPushButton#danger:hover { background:#d1242f; }
QPlainTextEdit { background:#0b0d10; border:1px solid #23262c; border-radius:8px;
                 color:#a5d6ff; font-family:Consolas,'Cascadia Mono',monospace; font-size:12px; }
QProgressBar { background:#1a1d22; border:none; border-radius:5px; height:10px; text-align:center; color:#64748b; }
QProgressBar::chunk { background:#1f6feb; border-radius:5px; }
QFrame#card { background:#171a1f; border:1px solid #23262c; border-radius:12px; }
"""


def make_logo(size: int = 64) -> QPixmap:
    """优先用作者头像（圆角裁切）；缺失时回退到程序化渐变徽标。"""
    png = ASSETS / "avatar.jpg"
    if not png.is_file():
        png = ASSETS / "avatar_96.png"
    jpg = ASSETS / "avatar.jpg"
    src = png if png.is_file() else (jpg if jpg.is_file() else None)
    if src is not None:
        pm = QPixmap(str(src)).scaled(size, size, Qt.KeepAspectRatioByExpanding,
                                      Qt.SmoothTransformation)
        out = QPixmap(size, size)
        out.fill(Qt.transparent)
        p = QPainter(out)
        p.setRenderHint(QPainter.Antialiasing)
        path = QPainterPath()
        path.addRoundedRect(0, 0, size, size, size * 0.24, size * 0.24)
        p.setClipPath(path)
        p.drawPixmap(0, 0, pm)
        p.end()
        return out
    return _fallback_logo(size)


def _fallback_logo(size: int = 64) -> QPixmap:
    """程序化生成头像：渐变圆角方块 + 字母。"""
    pm = QPixmap(size, size)
    pm.fill(Qt.transparent)
    p = QPainter(pm)
    p.setRenderHint(QPainter.Antialiasing)
    g = QLinearGradient(0, 0, size, size)
    g.setColorAt(0, QColor("#1f6feb"))
    g.setColorAt(1, QColor("#7c3aed"))
    p.setBrush(g)
    p.setPen(Qt.NoPen)
    p.drawRoundedRect(0, 0, size, size, size * 0.26, size * 0.26)
    p.setPen(QColor("#ffffff"))
    f = QFont("Segoe UI", int(size * 0.34), QFont.Bold)
    p.setFont(f)
    p.drawText(pm.rect(), Qt.AlignCenter, "W67")
    p.end()
    return pm


class Worker(QThread):
    done = Signal(object)
    failed = Signal(str)

    def __init__(self, fn, *a, **kw):
        super().__init__()
        self.fn, self.a, self.kw = fn, a, kw

    def run(self):
        try:
            self.done.emit(self.fn(*self.a, **self.kw))
        except Exception:                                    # noqa: BLE001
            self.failed.emit(traceback.format_exc(limit=4))


class Card(QFrame):
    def __init__(self, title: str, body: str, accent: str = "#1f6feb"):
        super().__init__()
        self.setObjectName("card")
        lay = QVBoxLayout(self)
        lay.setContentsMargins(16, 14, 16, 14)
        t = QLabel(title)
        t.setStyleSheet("color:%s;font-weight:600;font-size:12px" % accent)
        v = QLabel(body)
        v.setObjectName("h1")
        lay.addWidget(t)
        lay.addWidget(v)
        self.value = v

    def set(self, text: str):
        self.value.setText(text)


class Page(QWidget):
    def __init__(self, title: str, hint: str = ""):
        super().__init__()
        self.lay = QVBoxLayout(self)
        self.lay.setContentsMargins(28, 24, 28, 24)
        self.lay.setSpacing(14)
        h = QLabel(title)
        h.setObjectName("h1")
        self.lay.addWidget(h)
        if hint:
            n = QLabel(hint)
            n.setObjectName("muted")
            n.setWordWrap(True)
            self.lay.addWidget(n)
        self.log = QPlainTextEdit()
        self.log.setReadOnly(True)
        self.log.setMinimumHeight(160)
        # 自动滚到底：否则新消息写进去但用户看不到
        self.log.textChanged.connect(self._autoscroll)

    def _autoscroll(self):
        try:
            sb = self.log.verticalScrollBar()
            sb.setValue(sb.maximum())
        except Exception:                                # noqa: BLE001
            pass

    def say(self, msg: str):
        self.log.appendPlainText(msg)

    def row(self, *widgets):
        h = QHBoxLayout()
        h.setSpacing(10)
        for w in widgets:
            h.addWidget(w)
        h.addStretch(1)
        self.lay.addLayout(h)
        return h


class App(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("%s %s" % (APP_NAME, VERSION))
        self.resize(1080, 720)
        self.setStyleSheet(THEME)
        ico = ASSETS / "app.ico"
        if ico.is_file():
            self.setWindowIcon(QIcon(str(ico)))
        self._worker = None
        self._build()

    # -------------------------------------------------------- 通用
    def _banner(self, msg: str) -> None:
        """顶部横幅：最显眼的反馈位置。"""
        try:
            self.banner.setText(msg)
            self.banner.setStyleSheet(
                "background:#14243a;color:#7dd3fc;padding:8px 12px;"
                "border-radius:6px;font-weight:600")
            self._trace("BANNER " + msg)
        except Exception:                                # noqa: BLE001
            pass

    def _trace(self, msg: str) -> None:
        """把关键动作写到 trace.log，便于后台排障。"""
        try:
            line = "%s  %s\n" % (time.strftime("%H:%M:%S"), msg)
            with open(paths.APP_DIR / "trace.log", "a", encoding="utf-8") as fh:
                fh.write(line)
        except Exception:                                # noqa: BLE001
            pass

    def _clicked(self, what: str):
        self._trace("CLICK " + what)
        msg = "[%s] %s" % (time.strftime("%H:%M:%S"), what)
        try:
            self.statusBar().showMessage(msg, 4000)
        except Exception:                                # noqa: BLE001
            pass
        for attr in ("scan_log", "over_log", "rb_log", "vf_log", "lg_log"):
            w = getattr(self, attr, None)
            if w is not None and w.isVisible():
                w.appendPlainText(msg)
                break

    # -------------------------------------------------------- 布局
    def _build(self):
        root = QWidget()
        self.setCentralWidget(root)
        h = QHBoxLayout(root)
        h.setContentsMargins(0, 0, 0, 0)
        h.setSpacing(0)

        # 侧边栏
        side = QFrame()
        side.setObjectName("side")
        side.setFixedWidth(228)
        sl = QVBoxLayout(side)
        sl.setContentsMargins(16, 22, 16, 16)
        sl.setSpacing(10)

        brand = QHBoxLayout()
        av = QLabel()
        av.setPixmap(make_logo(44))
        brand.addWidget(av)
        bw = QVBoxLayout()
        t = QLabel("CST-6700")
        t.setObjectName("title")
        s = QLabel(APP_SUB)
        s.setObjectName("sub")
        s.setWordWrap(True)
        bw.addWidget(t)
        bw.addWidget(s)
        brand.addLayout(bw)
        sl.addLayout(brand)
        sl.addSpacing(14)

        self.nav = QListWidget()
        for name in ("概览", "基线扫描", "回滚与撤销", "CP 参数组", "AP 体检", "变更台账"):
            QListWidgetItem(name, self.nav)
        self.nav.setCurrentRow(0)
        sl.addWidget(self.nav)
        sl.addStretch(1)
        foot = QLabel("v%s · 仅供研究与自用\n%s" % (VERSION, AUTHOR_EMAIL))
        foot.setObjectName("sub")
        sl.addWidget(foot)
        h.addWidget(side)

        self.stack = QStackedWidget()
        h.addWidget(self.stack, 1)

        self.p_over = self._page_overview()
        self.p_scan = self._page_scan()
        self.p_back = self._page_rollback()
        self.p_cp = self._page_cp()
        self.p_verify = self._page_verify()
        self.p_ledger = self._page_ledger()
        for p in (self.p_over, self.p_scan, self.p_back, self.p_cp,
                  self.p_verify, self.p_ledger):
            self.stack.addWidget(p)
        self.nav.currentRowChanged.connect(self.stack.setCurrentIndex)
        self._refresh_overview()

    # -------------------------------------------------------- 概览
    def _page_overview(self) -> Page:
        p = Page("概览", "先看设备状态，再决定做什么。所有扫描都是只读的。")
        cards = QHBoxLayout()
        cards.setSpacing(12)
        self.c_dev = Card("设备", "未连接", "#7dd3fc")
        self.c_scan = Card("扫描进度", "—", "#a78bfa")
        self.c_model = Card("字段模型", "—", "#34d399")
        for c in (self.c_dev, self.c_scan, self.c_model):
            cards.addWidget(c)
        p.lay.addLayout(cards)

        b = QPushButton("刷新状态")
        b.setObjectName("ghost")
        b.clicked.connect(self._refresh_overview)
        p.row(b)
        p.lay.addWidget(p.log, 1)
        self.over_log = p.log
        return p

    def _refresh_overview(self):
        st = channel.device_status()
        if st["msc_ready"]:
            self.c_dev.set("MSC 就绪")
        elif st["devices"]:
            self.c_dev.set(st["devices"][0]["name"])
        else:
            self.c_dev.set("未连接")
        self.over_log.clear()
        self.over_log.appendPlainText("设备: %s" % (st["devices"] or "无"))
        try:
            s = scan.status()
            self.c_scan.set("%d / %d 批" % (s["done"], s["total_batches"]))
            self.over_log.appendPlainText(
                "扫描: %d/%d 批，共 %d 扇区"
                % (s["done"], s["total_batches"], s["total_sectors"]))
        except Exception as e:                               # noqa: BLE001
            self.c_scan.set("未初始化")
            self.over_log.appendPlainText("扫描: %s: %s" % (type(e).__name__, e))
        try:
            import json
            m = json.loads(paths.FIELDS.read_text(encoding="utf-8"))
            t = m.get("totals", {})
            self.c_model.set("%d 字段" % t.get("fields", 0))
            self.over_log.appendPlainText(
                "字段: %d（未认领 %d），相机已改 %d 字节"
                % (t.get("fields", 0), t.get("unknown", 0), t.get("changed_on_camera", 0)))
        except Exception as e:                               # noqa: BLE001
            self.c_model.set("缺模型")
            self.over_log.appendPlainText("字段模型: %s" % e)

    # -------------------------------------------------------- 扫描
    # -------------------------------------------------------- CP 参数组
    def _page_cp(self) -> Page:
        p = Page(
            "CP 参数组",
            "FL23 / Creative Look 一类功能的状态位：unit0（8,192 B）、unit1（28,672 B）。\n"
            "核对与导出是只读的；恢复会把相机自管的参数组写回出厂值 —— "
            "走相机自己的 Backup 命令，不写闪存扇区。")

        self.cp_badge = QLabel("尚未核对")
        self.cp_badge.setWordWrap(True)
        self.cp_badge.setStyleSheet(
            "background:#0f1a2b;color:#7dd3fc;padding:8px 12px;"
            "border-radius:6px;font-weight:600")
        p.lay.addWidget(self.cp_badge)

        self.b_cp_status = QPushButton("只读核对")
        self.b_cp_dump = QPushButton("导出当前值")
        self.b_cp_restore = QPushButton("恢复出厂值")
        self.b_cp_dump.setObjectName("ghost")
        self.b_cp_restore.setObjectName("ghost")
        self.b_cp_status.clicked.connect(self._cp_status)
        self.b_cp_dump.clicked.connect(self._cp_dump)
        self.b_cp_restore.clicked.connect(self._cp_restore)
        p.row(self.b_cp_status, self.b_cp_dump, self.b_cp_restore)
        p.lay.addWidget(p.log, 1)
        self.cp_log = p.log
        self._cp_sync_buttons()
        return p

    def _cp_sync_buttons(self) -> None:
        """熔断开关或 ROLLBACK_LOCKED 生效时禁用恢复按钮。"""
        try:
            on = channel.ALLOW_WRITE and not ROLLBACK_LOCKED
            self.b_cp_restore.setEnabled(on)
            self.b_cp_restore.setToolTip(
                "" if on else "写操作已被熔断开关关闭（_lib/channel.py: ALLOW_WRITE）")
        except Exception:                                    # noqa: BLE001
            pass

    def _cp_set_badge(self, text: str, ok=None) -> None:
        color = "#22c55e" if ok is True else ("#f59e0b" if ok is False else "#7dd3fc")
        self.cp_badge.setText(text)
        self.cp_badge.setStyleSheet(
            "background:#0f1a2b;color:%s;padding:8px 12px;"
            "border-radius:6px;font-weight:600" % color)

    def _cp_status(self):
        self._cp_set_badge("核对中…")
        self.cp_log.appendPlainText("— CP 参数组核对 —")

        def done(ok):
            self._cp_set_badge(
                "两个 unit 均为出厂值 ✅" if ok else "存在偏离 —— 可执行恢复", ok)

        self._run(lambda: cp.status(log=self.cp_log.appendPlainText),
                  done,
                  lambda tb: (self.cp_log.appendPlainText(tb),
                              self._cp_set_badge("核对失败", False)))

    def _cp_dump(self):
        self.cp_log.appendPlainText("— 导出当前值 —")

        def done(files):
            self.cp_log.appendPlainText("已导出：")
            for f in files:
                self.cp_log.appendPlainText("  %s" % f)

        self._run(lambda: cp.dump(log=self.cp_log.appendPlainText),
                  done,
                  lambda tb: self.cp_log.appendPlainText(tb))

    def _cp_restore(self):
        if not (channel.ALLOW_WRITE and not ROLLBACK_LOCKED):
            self._banner("写操作已被熔断开关关闭")
            return
        r = QMessageBox.question(
            self, "确认恢复 CP 参数组",
            "将把偏离的 CP 参数组写回出厂值。\n\n"
            "· 写前先把原块备份到 _data/cp_backup/\n"
            "· 写完立刻回读；不符会自动写回原块并中止\n"
            "· 修正表之外的偏差会被拒绝，不会盲写\n"
            "· 恢复后请正常关机再开机，回来再核对一次\n\n"
            "继续吗？",
            QMessageBox.Yes | QMessageBox.No, QMessageBox.No)
        if r != QMessageBox.Yes:
            self._banner("已取消")
            return
        self.cp_log.appendPlainText("— 恢复出厂值 —")
        self._cp_set_badge("写入中…")

        def done(rc):
            ok = rc == 0
            self._cp_set_badge(
                "恢复完成（退出码 %s）" % rc if ok else "未写入 / 已回滚（退出码 %s）" % rc,
                ok)

        self._run(lambda: cp.restore(confirm=True, log=self.cp_log.appendPlainText),
                  done,
                  lambda tb: (self.cp_log.appendPlainText(tb),
                              self._cp_set_badge("恢复失败", False)))

    def _page_scan(self) -> Page:
        p = Page("基线扫描",
                 "规则：一次插拔只跑一批。跑完提示后请拔插 USB，再点「跑下一批」。")
        self.banner = QLabel("就绪")
        self.banner.setObjectName("muted")
        p.lay.addWidget(self.banner)
        self.scan_bar = QProgressBar()
        self.scan_bar.setMaximum(100)
        p.lay.addWidget(self.scan_bar)
        self.b_next = QPushButton("跑下一批")
        self.b_next.clicked.connect(self._scan_next)
        b_stat = QPushButton("刷新")
        b_stat.setObjectName("ghost")
        b_stat.clicked.connect(self._scan_refresh)
        b_rep = QPushButton("生成报告")
        b_rep.setObjectName("ghost")
        b_rep.clicked.connect(self._scan_report)
        b_rst = QPushButton("重置进度")
        b_rst.setObjectName("ghost")
        b_rst.clicked.connect(self._scan_reset)
        p.row(self.b_next, b_stat, b_rep, b_rst)
        p.lay.addWidget(p.log, 1)
        self.scan_log = p.log
        self._scan_refresh()
        return p

    def _scan_refresh(self):
        self._clicked("刷新扫描状态")
        try:
            s = scan.status()
        except Exception as e:                               # noqa: BLE001
            self.scan_log.appendPlainText("状态读取失败: %s: %s" % (type(e).__name__, e))
            self.scan_log.appendPlainText("  计划文件: %s" % paths.SCAN_PLAN)
            self.scan_log.appendPlainText("  存在=%s" % paths.SCAN_PLAN.is_file())
            return
        self.scan_bar.setValue(int(s["done"] * 100 / max(1, s["total_batches"])))
        self.scan_log.appendPlainText(
            "── 进度 %d/%d 批 ── %s" % (
                s["done"], s["total_batches"],
                "  ".join("批%d%s" % (r["batch"], "✅" if r["done"] else "⏳") for r in s["rows"])))
        self.b_next.setEnabled(s["done"] < s["total_batches"])

    def _scan_next(self):
        self._clicked("跑下一批")
        self.b_next.setEnabled(False)
        self.scan_log.appendPlainText("—— 正在跑下一批（一次插拔一条命令）——")
        self._run(scan.run_next, self._scan_done, self._scan_fail)

    def _scan_done(self, r):
        if r.get("error"):
            self.scan_log.appendPlainText("✗ %s" % r["error"])
        elif r.get("finished"):
            self.scan_log.appendPlainText("全部完成，可以生成报告")
        else:
            self.scan_log.appendPlainText(
                "批 %d 完成：不一致 %d；还剩 %d 批"
                % (r["batch"], r["ndiff"], r["remain"]))
            if r["remain"]:
                self.scan_log.appendPlainText("→ 请拔插 USB 线，再点「跑下一批」")
        self._scan_refresh()

    def _scan_fail(self, tb):
        self.scan_log.appendPlainText(tb)
        self._scan_refresh()

    def _scan_report(self):
        self._clicked("生成报告")
        try:
            r = scan.report()
        except Exception as e:                               # noqa: BLE001
            self._banner("✗ 生成报告失败: %s" % e)
            return
        lines = []
        if r["missing"]:
            lines.append("⚠ 还有 %d 批未跑：%s" % (len(r["missing"]), r["missing"]))
            lines.append("")
        lines.append("════════ 基线差异报告 ════════")
        lines.append("参考：官方 v2.00 包 0700_part_image")
        lines.append("合计差异扇区：%d 个" % r["total"])
        lines.append("")
        for part, secs in r["per_partition"].items():
            if not secs:
                continue
            lines.append("── %s（%d 个）──" % (part, len(secs)))
            row = ""
            for i, s in enumerate(secs):
                row += "0x%06X  " % s
                if (i + 1) % 5 == 0:
                    lines.append("  " + row.rstrip())
                    row = ""
            if row:
                lines.append("  " + row.rstrip())
            lines.append("")
        if r["total"] == 0:
            lines.append("✅ 与官方基线完全一致，无需回滚")
        else:
            lines.append("文件：%s" % paths.SCAN_REPORT)
            lines.append("→ 回滚请到「回滚与撤销」页：先①只读核对，再②写回基线")
        text = "\n".join(lines)
        # 1) 日志区
        self.scan_log.appendPlainText(text)
        # 2) 顶部横幅
        self._banner("报告已生成：%d 个差异扇区（nflasha15 %d / nflasha5 %d）"
                     % (r["total"],
                        len(r["per_partition"].get("nflasha15", [])),
                        len(r["per_partition"].get("nflasha5", []))))
        # 3) 弹出窗口（确保能看到）
        try:
            dlg = QDialog(self)
            dlg.setWindowTitle("基线差异报告")
            dlg.resize(760, 560)
            lay = QVBoxLayout(dlg)
            view = QPlainTextEdit()
            view.setReadOnly(True)
            view.setPlainText(text)
            lay.addWidget(view)
            btn = QPushButton("关闭")
            btn.clicked.connect(dlg.accept)
            lay.addWidget(btn)
            dlg.exec()
        except Exception:                                    # noqa: BLE001
            pass

    def _scan_reset(self):
        scan.reset()
        self.scan_log.appendPlainText("进度已清空")
        self._scan_refresh()

    # -------------------------------------------------------- 回滚
    def _page_rollback(self) -> Page:
        p = Page("回滚与撤销",
                 "写入前会先跑三态核对；状态不符会拒绝写入（这是保护，不是故障）。")
        if ROLLBACK_LOCKED:
            banner = QLabel(
                "🔒 回滚功能已锁定：写回与撤销链路已关闭（熔断开关）。\n"
                "如需启用，请把 ui/app.py 的 ROLLBACK_LOCKED 改为 False。")
            banner.setStyleSheet(
                "background:#3a2a12;color:#fbbf24;padding:10px 14px;"
                "border-radius:8px;font-weight:600")
            banner.setWordWrap(True)
            p.lay.addWidget(banner)
        self.b_probe = QPushButton("① 只读核对")
        self.b_probe.clicked.connect(lambda: self._rollback("probe"))
        self.b_write = QPushButton("② 写回基线")
        self.b_write.setObjectName("danger")
        self.b_write.clicked.connect(lambda: self._confirm_write())
        self.b_undo = QPushButton("撤销回滚")
        self.b_undo.setObjectName("ghost")
        self.b_undo.clicked.connect(lambda: self._rollback("undo"))
        if ROLLBACK_LOCKED:
            for b in (self.b_write, self.b_undo):
                b.setEnabled(False)
                b.setToolTip("回滚链路尚未验证，已锁定")
        p.row(self.b_probe, self.b_write, self.b_undo)
        p.lay.addWidget(p.log, 1)
        self.rb_log = p.log
        return p

    def _confirm_write(self):
        r = QMessageBox.question(
            self, "确认写入",
            "将把扫描出的扇区写回官方基线。\n\n建议先跑「① 只读核对」。\n\n继续？",
            QMessageBox.Yes | QMessageBox.No)
        if r == QMessageBox.Yes:
            self._rollback("write")

    def _rollback(self, mode: str):
        payload = paths.PAYLOADS[mode]
        self.rb_log.appendPlainText("—— %s：投递 %s ——" % (mode, payload.name))
        self._run(channel.run_payload, lambda s: self._rollback_done(mode, s),
                  lambda tb: self.rb_log.appendPlainText(tb), payload)

    def _rollback_done(self, mode: str, s: bytes):
        self.rb_log.appendPlainText("摘要: %s" % s.hex(" "))
        if mode == "probe":
            self.rb_log.appendPlainText(
                "原状 %d / 基线 %d / 未知 %d" % (s[1], s[2], s[3]))
        else:
            self.rb_log.appendPlainText(
                "写入 %d 扇区，回读达标 %d" % (s[1], s[2]))

    # -------------------------------------------------------- 体检
    def _page_verify(self) -> Page:
        p = Page("AP 体检", "用官方 stock 逐字节比对 appFw，并给每个差异定归属。")
        p.lay.addWidget(QLabel("把 appFw.so 或解密后的 nflasha15.img 拖进来（暂用命令行）："))
        tip = QLabel("python _rt\\verify_appfw.py --file <appFw.so>")
        tip.setObjectName("muted")
        p.lay.addWidget(tip)
        b = QPushButton("检查默认样本")
        b.clicked.connect(self._verify_default)
        p.row(b)
        p.lay.addWidget(p.log, 1)
        self.vf_log = p.log
        return p

    def _verify_default(self):
        f = Path(r"D:\A6700-FB\dump\dec\appFw_from_emmc.so")
        if not f.is_file():
            self.vf_log.appendPlainText("样本不存在: %s" % f)
            return
        try:
            import subprocess
            out = subprocess.run([sys.executable, str(paths.RT / "verify_appfw.py"),
                                  "--file", str(f)],
                                 capture_output=True, text=True, encoding="utf-8",
                                 errors="replace").stdout
            self.vf_log.appendPlainText(out)
        except Exception:                                    # noqa: BLE001
            self.vf_log.appendPlainText(traceback.format_exc(limit=3))

    # -------------------------------------------------------- 台账
    def _page_ledger(self) -> Page:
        p = Page("变更台账", "每次操作都会留记录，可导出用于排障。")
        b1 = QPushButton("刷新")
        b1.clicked.connect(self._ledger_refresh)
        b2 = QPushButton("导出问题包")
        b2.setObjectName("ghost")
        b2.clicked.connect(self._ledger_export)
        p.row(b1, b2)
        p.lay.addWidget(p.log, 1)
        self.lg_log = p.log
        self._ledger_refresh()
        return p

    def _ledger_refresh(self):
        lg = ledger.Ledger()
        es = [e for e in lg.entries() if "id" in e]
        self.lg_log.clear()
        self.lg_log.appendPlainText("台账记录 %d 条" % len(es))
        for e in es[-15:]:
            self.lg_log.appendPlainText(
                "%s  %-7s %-6s written=%s"
                % (e["ts"][:19], e.get("operation"), e.get("state"),
                   e.get("result", {}).get("written", "-")))

    def _ledger_export(self):
        out = ROOT / "_logs" / "问题包.zip"
        try:
            ledger.cmd_export(str(out))
            self.lg_log.appendPlainText("已导出 %s" % out)
        except Exception:                                    # noqa: BLE001
            self.lg_log.appendPlainText(traceback.format_exc(limit=3))

    # -------------------------------------------------------- 线程
    def _run(self, fn, on_done, on_fail, *a, **kw):
        self._trace("RUN start %s" % getattr(fn, "__name__", fn))
        try:
            w = Worker(fn, *a, **kw)
        except Exception:                                # noqa: BLE001
            self._trace("RUN construct FAIL")
            on_fail(traceback.format_exc(limit=4))
            return
        w.done.connect(lambda r: (self._trace("RUN done"), on_done(r))[1])
        w.failed.connect(lambda tb: (self._trace("RUN fail"), on_fail(tb))[1])
        w.finished.connect(lambda: setattr(self, "_worker", None))
        self._worker = w
        w.start()


def selftest() -> int:
    """无界面自检：把环境与资源状态写到 exe 旁边的 selftest.txt。"""
    import json
    lines = []
    def add(k, v):
        lines.append("%-22s %s" % (k, v))
    add("frozen", getattr(sys, "frozen", False))
    add("RES", paths.RES)
    add("APP_DIR", paths.APP_DIR)
    add("DATA", paths.DATA)
    add("fields.json", "%s  存在=%s" % (paths.FIELDS, paths.FIELDS.is_file()))
    add("scan_plan.json", "%s  存在=%s" % (paths.SCAN_PLAN, paths.SCAN_PLAN.is_file()))
    add("probes dir", "%s  存在=%s" % (paths.PROBE_DIR, paths.PROBE_DIR.is_dir()))
    for k, v in paths.PAYLOADS.items():
        add("payload " + k, "%s  存在=%s" % (v.name, v.is_file()))
    try:
        s = scan.status()
        add("scan.status", "%d/%d 批" % (s["done"], s["total_batches"]))
    except Exception as e:                                # noqa: BLE001
        add("scan.status", "FAIL %s: %s" % (type(e).__name__, e))
    try:
        import json as _j
        m = _j.loads(paths.FIELDS.read_text(encoding="utf-8"))
        add("fields totals", str(m.get("totals")))
    except Exception as e:                                # noqa: BLE001
        add("fields totals", "FAIL %s" % e)
    try:
        d = channel.device_status()
        add("device", str(d))
    except Exception as e:                                # noqa: BLE001
        add("device", "FAIL %s" % e)
    try:
        sys.path.insert(0, str(paths.ROOT))
        sys.path.insert(0, str(paths.RES))
        from senser import legacy  # noqa: F401
        add("senser import", "OK")
    except Exception as e:                                # noqa: BLE001
        add("senser import", "FAIL %s: %s" % (type(e).__name__, e))
    txt = "\\n".join(lines)
    out = paths.APP_DIR / "selftest.txt"
    out.write_text(txt, encoding="utf-8")
    return 0


def uitest() -> int:
    """在打包环境里模拟点按钮，把界面日志写到 uitest.txt。"""
    out = paths.APP_DIR / "uitest.txt"
    lines = []
    app = QApplication(sys.argv)
    w = App()
    w.nav.setCurrentRow(1)          # 切到"基线扫描"
    w.show()
    lines.append("page index = %d" % w.stack.currentIndex())
    lines.append("b_next enabled=%s visible=%s" % (w.b_next.isEnabled(), w.b_next.isVisible()))
    lines.append("scan_log visible=%s" % w.scan_log.isVisible())
    lines.append("--- 直接调用 _scan_refresh ---")
    try:
        w._scan_refresh()
        lines.append("_scan_refresh OK")
    except Exception:
        lines.append("_scan_refresh FAIL: " + traceback.format_exc(limit=3))
    lines.append("--- 模拟点击 b_next ---")
    try:
        w.b_next.click()
        lines.append("click() 已发出")
    except Exception:
        lines.append("click FAIL: " + traceback.format_exc(limit=3))
    # 处理事件 25 秒
    t0 = time.time()
    while time.time() - t0 < 25:
        app.processEvents()
        time.sleep(0.05)
        if w._worker is None:
            break
    lines.append("worker 结束=%s  耗时 %.1fs" % (w._worker is None, time.time() - t0))
    lines.append("--- scan_log 内容 ---")
    lines.append(w.scan_log.toPlainText())
    out.write_text("\n".join(lines), encoding="utf-8")
    return 0


def authcheck() -> int:
    """在 exe 里验证认证链路是否可用。"""
    lines = []
    out = paths.APP_DIR / "authcheck.txt"
    try:
        lines.append("device: %s" % channel.device_status())
    except Exception as e:                               # noqa: BLE001
        lines.append("device FAIL %s: %s" % (type(e).__name__, e))
    try:
        from _lib.channel import _load_sdk
        L, P = _load_sdk()
        lines.append("sdk: %s  CAT=%s" % (getattr(L, "__name__", "?"), P.A6700_JIRITSU_CATEGORY))
    except Exception as e:                               # noqa: BLE001
        lines.append("sdk FAIL %s: %s" % (type(e).__name__, e))
    try:
        from a6700_unlock.bundled import resource as _res, resource_root
        lines.append("resource_root: %s" % resource_root())
        for _n in ("libusb", "wdi"):
            lines.append("resource(%s): %s" % (_n, _res(_n)))
    except Exception as e:                               # noqa: BLE001
        lines.append("resource FAIL %s: %s" % (type(e).__name__, e))
    st = channel.device_status()
    if not st["msc_ready"]:
        lines.append("auth: SKIPPED (没有 MSC 设备)")
        out.write_text("\n".join(lines), encoding="utf-8")
        return 0
    ch = channel.Channel(timeout=15.0)
    try:
        ok = ch.open()
        lines.append("auth: %s" % ("OK" if ok else "FAILED"))
        if not ok:
            lines.append("auth_error: %s" % getattr(ch, "last_error", "?"))
    except Exception as e:                               # noqa: BLE001
        lines.append("auth EXC %s: %s" % (type(e).__name__, e))
    finally:
        try:
            if ch._t is not None:
                ch.close()
        except Exception:                                # noqa: BLE001
            pass
    out.write_text("\\n".join(lines), encoding="utf-8")
    return 0


def main() -> int:
    if "--selftest" in sys.argv:
        return selftest()
    if "--uitest" in sys.argv:
        return uitest()
    if "--authcheck" in sys.argv:
        return authcheck()
    app = QApplication(sys.argv)
    app.setApplicationName(APP_NAME)
    try:
        w = App()
        w.show()
        return app.exec()
    except Exception:                                    # noqa: BLE001
        tb = traceback.format_exc()
        try:
            (paths.APP_DIR / "crash.log").write_text(tb, encoding="utf-8")
        except Exception:                                # noqa: BLE001
            pass
        QMessageBox.critical(None, "启动失败",
                             "程序启动时出错，详情已写入 crash.log：\\n\\n" + tb[-1200:])
        return 1


if __name__ == "__main__":
    sys.exit(main())
