#!/usr/bin/env python3
# Copyright (c) 2026 The CXD90057-CST contributors
# SPDX-License-Identifier: MIT
# -*- coding: utf-8 -*-
"""channel -- 相机通道封装（认证 / mount / 读写 / 还原）。

严格遵守 docs/106 的时序纪律：
    M1  认证失败 → 提示拔插
    M2  操作前先 mount 0x4002
    M4  执行会重写 file 0 → 自动备份还原
    M5  GET 带 4 字节头 / SET 只收内容
    M7  恢复 file 2 用 0x4007
    M11 前后回读校验
"""
from __future__ import annotations

import struct
import sys
import time
from contextlib import contextmanager
from dataclasses import dataclass, field
from pathlib import Path

from . import paths


# ---------------------------------------------------------------- 安全开关
# v1.2.0：写类载荷已在真机验证通过，默认放行。
# 若要临时熔断，把 ALLOW_WRITE 改回 False 即可（无需改 UI）。
ALLOW_WRITE = True
WRITE_PAYLOADS = ("write_baseline.so", "undo_baseline.so")


# ---------------------------------------------------------------- 设备探测
def list_sony() -> list[tuple[int, int]]:
    try:
        import usb.core
        import usb.backend.libusb1
        import libusb_package
        be = usb.backend.libusb1.get_backend(
            find_library=lambda x: libusb_package.find_library(x))
        return [(d.idVendor, d.idProduct)
                for d in (usb.core.find(find_all=True, backend=be) or [])
                if getattr(d, "idVendor", 0) == 0x054C]
    except Exception:                                        # noqa: BLE001
        return []


def device_status() -> dict:
    devs = list_sony()
    msc = (paths.SONY_VID, 0x0E76) in devs
    return {
        "devices": [{"pid": "0x%04X" % p, "name": paths.PID_NAMES.get((v, p), "未知")}
                    for v, p in devs],
        "msc_ready": msc,
    }


# ---------------------------------------------------------------- 模式
def wait_normal_mode(timeout: float = 6.0) -> bool:
    """轮询等待相机回到正常模式（0x0E76）。

    对应 POWERFUL backend 的 normal_mode_observed —— 退出服务模式后相机会
    重新枚举，等它回来就能直接开下一次会话，不需要拔插 USB。
    """
    try:
        from senser.legacy import normal_mode_observed
        if normal_mode_observed(timeout):
            return True
    except Exception:                                        # noqa: BLE001
        pass
    deadline = time.time() + 3.0
    # 第一段：先等设备从服务模式**消失**（重新枚举开始）
    while time.time() < deadline:
        if not list_sony():
            break
        time.sleep(0.1)
    # 第二段：等它以正常模式**回来**
    deadline = time.time() + timeout
    while time.time() < deadline:
        if (paths.SONY_VID, 0x0E76) in list_sony():
            time.sleep(0.3)          # 给它一点时间稳定
            return True
        time.sleep(0.2)
    return False

# ---------------------------------------------------------------- 通道
def _load_sdk():
    """加载相机 SDK：优先用内置的完整包 a6700_unlock，回退到本机 senser。

    打包成 exe 后 pyusb 找不到 libusb-1.0.dll（没在 PATH 上），
    所以先把 libusb_package 里的后端**预置**给 pyusb，SDK 内部才能枚举设备。
    """
    try:
        import os
        import libusb_package
        pkg = Path(libusb_package.__file__).resolve().parent
        # SDK 用自己的 ctypes 加载器找 libusb-1.0.dll，必须进 DLL 搜索路径
        try:
            os.add_dll_directory(str(pkg))
        except Exception:                                 # noqa: BLE001
            pass
        os.environ["PATH"] = str(pkg) + os.pathsep + os.environ.get("PATH", "")
        meipass = getattr(sys, "_MEIPASS", None)
        if meipass:
            try:
                os.add_dll_directory(meipass)
            except Exception:                             # noqa: BLE001
                pass
            os.environ["PATH"] = meipass + os.pathsep + os.environ.get("PATH", "")
    except Exception:                                     # noqa: BLE001
        pass
    try:
        import usb.backend.libusb1 as _lb
        import libusb_package
        if getattr(_lb, "_backend", None) is None:
            be = _lb.get_backend(find_library=libusb_package.find_library)
            if be is not None:
                _lb._backend = be          # pyusb 会复用这个缓存
    except Exception:                                     # noqa: BLE001
        pass
    vendor = paths.ROOT / "_lib" / "vendor"
    roots = [paths.ROOT, vendor, Path(__file__).resolve().parent / "vendor", paths.CHAN]
    for p in roots:
        if (Path(p) / "a6700_unlock" / "usb" / "legacy.py").is_file():
            sys.path.insert(0, str(p))
            from a6700_unlock.usb import legacy as L
            from a6700_unlock.usb import packet_builder as P
            return L, P
    for p in roots:
        if (Path(p) / "senser" / "legacy.py").is_file():
            sys.path.insert(0, str(p))
            from senser import legacy as L          # type: ignore
            from senser import packet_builder as P  # type: ignore
            return L, P
    raise RuntimeError("找不到相机 SDK（a6700_unlock 或 senser）")


@dataclass
class Channel:
    timeout: float = 180.0
    _t: object = None
    _ch: object = None
    _cat: int = 0
    last_error: str = ""
    _m: dict = field(default_factory=dict)

    def open(self) -> bool:
        L, P = _load_sdk()
        self._m = dict(PFUNC=L.PFUNC_ADJUST_CONTROL, STOP=L.STOP_SENSER,
                       close=L.close_target, auth=L.run_authentication,
                       out=L.vendor_request_out, normal=L.normal_mode_observed)
        self._cat = P.A6700_JIRITSU_CATEGORY
        self.last_error = ""
        for _ in range(3):
            try:
                self._t, self._ch = self._m["auth"](None, None, self.timeout, True)
                return True
            except Exception as e:                           # noqa: BLE001
                self.last_error = "%s: %s" % (type(e).__name__, e)
                self._ch = None
                time.sleep(1.5)
        return False

    def cmd(self, code: int, ident: int = 0, data: bytes = b""):
        body = struct.pack("<HHBBB", self._cat, code, 0, ident, 0) + data
        return self._ch.send(self._m["PFUNC"], body)

    def mount(self) -> None:
        self.cmd(0x4002)

    def get(self, fid: int) -> bytes:
        return self.cmd(0x4008, fid)[1]

    def set(self, fid: int, content: bytes) -> None:
        self.cmd(0x4010, fid, content)

    def exec_(self, fid: int, content: bytes):
        return self.cmd(0x4007, fid, content)

    def repoint(self) -> None:
        self.cmd(0x400F)

    def close(self) -> None:
        """退出服务模式并**等待回到 MSC**（对应 POWERFUL 的 msc-observed）。"""
        stop_ok = False
        try:
            try:
                self._m["out"](self._t.device, self._m["STOP"], strict=True)
            except TypeError:
                self._m["out"](self._t.device, self._m["STOP"])
            stop_ok = True
        except Exception:                                    # noqa: BLE001
            pass
        try:
            self._m["close"](self._t)
        except Exception:                                    # noqa: BLE001
            pass
        self._t = None
        self._ch = None
        # 关键：等相机重新枚举回 0x0E76，下一次会话就不需要拔插
        if stop_ok:
            wait_normal_mode()


@dataclass
class Snapshot:
    """执行前备份的两份服务文件。"""
    file0: bytes
    file2: bytes

    def to_disk(self, tag: str) -> list[Path]:
        ts = time.strftime("%Y%m%d_%H%M%S")
        paths.ensure_dirs()
        out = []
        for fid, data in ((0, self.file0), (2, self.file2)):
            p = paths.BACKUP / ("%s_service-%d_%s.before" % (tag, fid, ts))
            p.write_bytes(data)
            out.append(p)
        return out


def snapshot(ch: Channel) -> Snapshot:
    a0 = ch.get(0)
    time.sleep(0.05)
    b0 = ch.get(0)
    if a0 != b0:
        raise RuntimeError("file 0 两次读取不一致")
    a2 = ch.get(2)
    time.sleep(0.05)
    b2 = ch.get(2)
    if a2 != b2:
        raise RuntimeError("file 2 两次读取不一致")
    return Snapshot(a0, a2)


def restore(ch: Channel, snap: Snapshot) -> dict:
    body2 = snap.file2[4:] if len(snap.file2) > 39280 else snap.file2
    ch.exec_(2, body2)                       # M7
    ch.set(0, snap.file0[4:] if len(snap.file0) > 4 else snap.file0)   # M5
    ch.repoint()
    return {"file0_ok": ch.get(0) == snap.file0,
            "file2_ok": ch.get(2) == snap.file2}


@contextmanager
def session(require_msc: bool = True):
    """一次完整的会话：探测 → 认证 → mount → 用 → 还原。

    用法：
        with session() as (ch, snap):
            ch.exec_(2, payload)
            ...
    """
    st = device_status()
    if require_msc and not st["msc_ready"]:
        raise RuntimeError("需要 MSC 模式（054C:0E76）；当前: %s"
                           % (st["devices"] or "无设备"))
    ch = Channel()
    if not ch.open():
        raise RuntimeError("认证失败 —— 请拔插 USB 线后重试")
    ch.mount()                               # M2
    snap = snapshot(ch)
    try:
        yield ch, snap
    finally:
        try:
            restore(ch, snap)
        finally:
            ch.close()


def run_payload(payload: Path) -> bytes:
    """投递一个载荷，返回它的 16 字节摘要；**每次投递都写台账**。"""
    if not ALLOW_WRITE and payload.name in WRITE_PAYLOADS:
        raise RuntimeError(
            "写类载荷 %s 已被熔断开关拦下：_lib/channel.py 的 ALLOW_WRITE 为 False。"
            % payload.name)
    from . import ledger as _lg
    lg = _lg.Ledger()
    entry = lg.begin(operation="payload", payload=payload,
                     plan={"name": payload.name})
    err = None
    summary = b""
    restore = {}
    try:
        with session() as (ch, _snap):
            ch.exec_(2, payload.read_bytes())
            ch.repoint()
            got = ch.get(0)
        if len(got) < 24:
            raise RuntimeError("结果通道只有 %d 字节" % len(got))
        summary = got[4:][8:24]
        return summary
    except Exception as e:                                   # noqa: BLE001
        err = "%s: %s" % (type(e).__name__, e)
        raise
    finally:
        lg.finish(entry,
                  result={"summary_hex": summary.hex() if summary else "",
                          "status": "0x%02X" % summary[0] if summary else "0x00"},
                  restore=restore, error=err)
