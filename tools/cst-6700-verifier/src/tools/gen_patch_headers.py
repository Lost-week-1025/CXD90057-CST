#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""gen_patch_headers.py -- 生成载荷用的 C 头文件（真实换行，避免转义问题）。

产物
    probe_assets.h   patch_sectors + patch_before           （只读探测用）
    write_assets.h   patch_sectors + patch_before + patch_after（写入用）
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

DEC = Path(r"D:\A6700-FB\dump\dec")
PATCH_BIN = DEC / "baseline_patch.bin"
PATCH_JSON = DEC / "baseline_patch.json"
RESTORE_BIN = DEC / "restore_patch.bin"
CUR_IMGS = {"nflasha15": DEC / "nflasha15.img", "nflasha5": DEC / "nflasha5.img"}
PART_START = {"nflasha15": 0x1BE000, "nflasha5": 0x41800}


def arr(name: str, blob: bytes, n: int) -> list[str]:
    out = ["static const unsigned char %s[PATCH_SECTOR_COUNT][512] = {" % name]
    for i in range(n):
        chunk = blob[i * 512:(i + 1) * 512]
        out.append("  {")
        for j in range(0, 512, 16):
            out.append("    " + ",".join("0x%02x" % b for b in chunk[j:j + 16]) + ",")
        out.append("  },")
    out.append("};")
    return out


def main() -> int:
    from Crypto.Cipher import AES

    meta = json.loads(PATCH_JSON.read_text(encoding="utf-8"))
    key = bytes.fromhex(meta["key_k1"]) + bytes.fromhex(meta["key_k2"])
    sectors = [s["sector"] for s in meta["sectors"]]
    after = PATCH_BIN.read_bytes()
    assert len(after) == len(sectors) * 512

    # before = 当前状态（12-03）的密文
    before = RESTORE_BIN.read_bytes()
    assert len(before) == len(sectors) * 512

    head = ["/* 自动生成，勿手改 */", "#define PATCH_SECTOR_COUNT %d" % len(sectors),
            "static const unsigned int patch_sectors[PATCH_SECTOR_COUNT] = {"]
    for i in range(0, len(sectors), 6):
        head.append("    " + ", ".join("0x%06Xu" % s for s in sectors[i:i + 6]) + ",")
    head.append("};")

    probe = list(head)
    probe += arr("patch_before", before, len(sectors))
    probe += arr("patch_after", after, len(sectors))
    (DEC / "probe_assets.h").write_text("\n".join(probe) + "\n", encoding="utf-8")

    write = list(head)
    write += arr("patch_before", before, len(sectors))
    write += arr("patch_after", after, len(sectors))
    (DEC / "write_assets.h").write_text("\n".join(write) + "\n", encoding="utf-8")

    print("probe_assets.h  %d B" % (DEC / "probe_assets.h").stat().st_size)
    print("write_assets.h  %d B" % (DEC / "write_assets.h").stat().st_size)
    print("扇区 %d 个" % len(sectors))
    return 0


if __name__ == "__main__":
    sys.exit(main())
