#!/usr/bin/env python3
# Copyright (c) 2026 The CXD90057-CST contributors
# SPDX-License-Identifier: MIT
# -*- coding: utf-8 -*-
"""verify_appfw.py -- AP（appFw.so）校验与改动量统计。

用途
    用户反馈"改出问题"时，让他把相机上的 appFw.so 交回来（或给一整个 dump），
    本工具能回答：
        ① 这个 appFw 是不是官方原版？
        ② 如果不是，**具体哪些字段被改了**（带功能名和用途）
        ③ 改动量与已知工具（POWERFUL / FireHydrant）是否吻合
        ④ 有没有**来历不明**的修改 —— 这才是最需要警惕的

输入（三选一）
    --file appFw.so          直接给文件
    --img  nflasha15.img     给解密后的分区镜像（自动按 ext2 取出 /lib/appFw.so）
    --dump nflasha_full.bin  给整盘密文（自动解密 + 取 ext2 + 取文件）

对照
    _unpacked\\appFw_stock.so            官方 2.00 原版（sha256 e65fd595…）
    _data\\a6700_fields.json             字段模型（739 条，带语义）

用法
    python verify_appfw.py --file D:\\x\\appFw.so
    python verify_appfw.py --img  D:\\A6700-FB\\dump\\dec\\nflasha15.img
    python verify_appfw.py --dump D:\\A6700-FB\\dump\\nflasha_full.bin --json out.json
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

from . import paths
HERE = paths.RT
ROOT = paths.ROOT

STOCK = paths.STOCK_APPFW
FIELDS = paths.FIELDS
ESRAM = Path(r"D:\A6700-FB\dump\esram_a6700.bin")
BROM = Path(r"E:\Agent\CXDD90057-6700-FP\ILCE-7M4-RE-main项目对比\ILCE-7M4-RE-main\bootrom\CXD90057_Mira_0xFFFF0000.bin")

TABLE_OFF = 0x243B0
SECTOR = 512
NF15_START = 0x1BE000


# ---------------------------------------------------------------- 取 appFw
def from_img(img: Path) -> bytes:
    from ext2tool import Ext2
    fs = Ext2(img)
    ino = fs.lookup("/lib/appFw.so")
    node = fs.inode(ino)
    return fs.read_file_blocks(node)


def from_dump(dump: Path) -> bytes:
    from Crypto.Cipher import AES

    esram = ESRAM.read_bytes()
    brom = BROM.read_bytes()
    pad = brom[0xB800:0xBC00]
    key = bytes(pad[struct.unpack_from("<I", esram, TABLE_OFF + 4 * i)[0] >> 16]
                for i in range(64))

    # 只解密前 715 MiB（nflasha15 的分区大小）
    tmp = dump.with_suffix(".nf15.tmp")
    count = 0x165800
    with open(dump, "rb") as src, open(tmp, "wb") as dst:
        for s in range(count):
            src.seek((NF15_START + s) * SECTOR)
            ct = src.read(SECTOR)
            if len(ct) < SECTOR:
                break
            dst.write(AES.new(key, AES.MODE_XTS, tweak=(NF15_START + s).to_bytes(16, "little")).decrypt(ct))
    try:
        return from_img(tmp)
    finally:
        tmp.unlink(missing_ok=True)


# ---------------------------------------------------------------- 字段归属
def load_fields() -> dict[int, dict]:
    if not FIELDS.is_file():
        return {}
    m = json.loads(FIELDS.read_text(encoding="utf-8"))
    out = {}
    for f in m["fields"]:
        if f.get("image") == "app" and "image_offset" in f:
            out[int(f["image_offset"])] = f
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--file")
    g.add_argument("--img")
    g.add_argument("--dump")
    ap.add_argument("--json", help="把报告写成 JSON")
    a = ap.parse_args(argv)

    if not STOCK.is_file():
        print("缺官方基准 %s" % STOCK, file=sys.stderr)
        return 2

    if a.file:
        data = Path(a.file).read_bytes()
    elif a.img:
        data = from_img(Path(a.img))
    else:
        print("正在解密整盘并提取 appFw（约 30 秒）…")
        data = from_dump(Path(a.dump))

    stock = STOCK.read_bytes()
    hs = hashlib.sha256(stock).hexdigest()
    hd = hashlib.sha256(data).hexdigest()

    print("== AP 校验 ==")
    print("  待检 appFw : %s B  sha256 %s" % (format(len(data), ","), hd))
    print("  官方基准   : %s B  sha256 %s" % (format(len(stock), ","), hs))
    print("  体积一致   : %s" % ("是" if len(data) == len(stock) else "否 ⚠"))

    if hd == hs:
        print("\n  结论: ✅ **未修改**，与官方 2.00 原版逐字节一致")
        return 0

    # 逐字节比对
    n = min(len(data), len(stock))
    diffs = [i for i in range(n) if data[i] != stock[i]]
    print("\n  结论: ⚠ **已修改**，%d 字节不同（占 %.4f%%）"
          % (len(diffs), len(diffs) * 100.0 / n))

    fmap = load_fields()
    known, unknown = [], []
    for off in diffs:
        f = fmap.get(off)
        if f:
            known.append((off, stock[off], data[off], f))
        else:
            unknown.append((off, stock[off], data[off]))

    print("\n== 改动明细 ==")
    if known:
        print("  【已知字段】%d 处" % len(known))
        for off, b, d, f in known:
            print("   0x%08X  %02X→%02X  %-10s %-20s %s"
                  % (off, b, d, f.get("source"), (f.get("source_id") or "")[:20],
                     (f.get("purpose") or "")[:40]))
    if unknown:
        print("  【来历不明】%d 处 ← 需要重点关注" % len(unknown))
        for off, b, d in unknown:
            print("   0x%08X  %02X→%02X" % (off, b, d))
    else:
        print("  【来历不明】0 处 ✅ 所有改动都能归属到已知工具")

    # 按功能汇总
    byfeat: dict[str, int] = {}
    for _o, _b, _d, f in known:
        k = f.get("feature") or f.get("source") or "?"
        byfeat[k] = byfeat.get(k, 0) + 1
    if byfeat:
        print("\n== 按功能汇总 ==")
        for k, v in sorted(byfeat.items(), key=lambda x: -x[1]):
            print("  %-20s %d 字节" % (k, v))

    report = dict(
        file_sha256=hd, stock_sha256=hs, size=len(data), stock_size=len(stock),
        diff_bytes=len(diffs),
        known=[dict(offset=o, before="%02X" % b, after="%02X" % d,
                    source=f.get("source"), id=f.get("source_id"),
                    feature=f.get("feature"), purpose=f.get("purpose"))
               for o, b, d, f in known],
        unknown=[dict(offset=o, before="%02X" % b, after="%02X" % d)
                 for o, b, d in unknown],
    )
    if a.json:
        Path(a.json).write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")
        print("\n报告已写入 %s" % a.json)
    return 0


if __name__ == "__main__":
    sys.exit(main())
