#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""make_baseline_ref_probe.py -- 生成"相对官方基线"的差分探针。

与 make_diff_probe.py 的区别
    make_diff_probe : 参考 = 12-03 dump（问"相机变了吗"）
    本脚本          : 参考 = **官方基线密文**（问"哪些地方与出厂不同"）← 回滚要找的就是这个

覆盖范围
    字段模型里所有 POWERFUL / FireHydrant / Wildcard 涉及的扇区（去重）
    + WBI 分区里 POWERFUL 涉及的扇区

产物
    probe_diff.so（分批编译，每批 ≤128 扇区）
    _data\\baseline_ref_plan.json  清单
"""
from __future__ import annotations

import json
import struct
import subprocess
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))

PLAIN = ROOT / r"_unpacked\a6700_fdat_plain.bin"
FIELDS = ROOT / "_data" / "a6700_fields.json"
ESRAM = Path(r"D:\A6700-FB\dump\esram_a6700.bin")
BROM = Path(r"E:\Agent\CXDD90057-6700-FP\ILCE-7M4-RE-main项目对比\ILCE-7M4-RE-main\bootrom\CXD90057_Mira_0xFFFF0000.bin")
DEC = Path(r"D:\A6700-FB\dump\dec")
BOOT = HERE / "boot0probe"

TAR_BASE = 1_253_888
PART_START = {"nflasha15": 0x1BE000, "nflasha5": 0x41800}
MAXB = 64

BIN = Path(r"D:\toolchains\arm-gnu-toolchain-13.3.rel1-mingw-w64-i686-aarch64-none-linux-gnu\bin")
GCC = BIN / "aarch64-none-linux-gnu-gcc.exe"
OBJDUMP = BIN / "aarch64-none-linux-gnu-objdump.exe"
FLAGS = ["-O2", "-ID:\\A6700-FB\\dump\\dec", "-fPIC", "-ffreestanding", "-fno-builtin",
         "-fno-stack-protector", "-fvisibility=hidden", "-nostdlib", "-shared",
         "-Wl,-init,_init", "-Wl,-z,defs", "-Wl,--no-undefined", "-Wl,--build-id=none",
         "-Wl,-z,max-page-size=0x1000", "-Wl,-z,common-page-size=0x1000",
         "-fno-asynchronous-unwind-tables", "-fno-unwind-tables", "-s"]


def build_key() -> bytes:
    esram = ESRAM.read_bytes()
    pad = BROM.read_bytes()[0xB800:0xBC00]
    return bytes(pad[struct.unpack_from("<I", esram, TABLE_OFF + 4 * i)[0] >> 16] for i in range(64))


TABLE_OFF = 0x243B0


def tar_index() -> dict[str, tuple[int, int]]:
    idx = {}
    with open(PLAIN, "rb") as f:
        pos = TAR_BASE
        while True:
            f.seek(pos)
            h = f.read(512)
            if len(h) < 512 or h == b"\0" * 512:
                break
            name = h[:100].split(b"\0")[0].decode("latin1")
            s = h[124:136].split(b"\0")[0]
            size = int(s.decode(), 8) if s else 0
            idx[name] = (pos + 512, size)
            pos += 512 + size + ((512 - size % 512) % 512)
    return idx


def main() -> int:
    from Crypto.Cipher import AES

    key = build_key()
    idx = tar_index()
    model = json.loads(FIELDS.read_text(encoding="utf-8"))

    # 收集所有字段涉及的扇区
    per_part: dict[str, set[int]] = {"nflasha15": set(), "nflasha5": set()}
    for f in model["fields"]:
        part = f.get("partition")
        sec = f.get("absolute_sector")
        if part in per_part and sec is not None:
            per_part[part].add(int(sec))
    for k, v in per_part.items():
        print("%s: %d 个字段扇区" % (k, len(v)))

    # 读基线镜像
    base: dict[str, bytes] = {}
    for part in per_part:
        boff, bsize = idx["0700_part_image/dev/" + part]
        with open(PLAIN, "rb") as f:
            f.seek(boff)
            base[part] = f.read(bsize)

    # 每扇区：取基线明文 -> 加密 -> CRC32
    entries = []
    for part, secs in per_part.items():
        start = PART_START[part]
        img = base[part]
        for sec in sorted(secs):
            po = (sec - start) * 512
            if po + 512 > len(img):
                continue
            pt = img[po:po + 512]
            if len(pt) < 512:
                continue
            ct = AES.new(key, AES.MODE_XTS, tweak=sec.to_bytes(16, "little")).encrypt(pt)
            entries.append(dict(partition=part, sector=sec, crc=zlib.crc32(ct) & 0xFFFFFFFF))

    print("总计需要核查 %d 个扇区" % len(entries))
    batches = [entries[i:i + MAXB] for i in range(0, len(entries), MAXB)]
    print("分 %d 批（每批 ≤%d）" % (len(batches), MAXB))

    out_dir = DEC / "baseline_probes"
    out_dir.mkdir(parents=True, exist_ok=True)
    plan = []
    for bi, batch in enumerate(batches, 1):
        L = ["/* 自动生成 */", "#define DIFF_SECTOR_COUNT %d" % len(batch)]
        L.append("static const unsigned int diff_sectors[DIFF_SECTOR_COUNT] = {")
        for i in range(0, len(batch), 6):
            L.append("    " + ", ".join("0x%06Xu" % e["sector"] for e in batch[i:i + 6]) + ",")
        L.append("};")
        L.append("static const unsigned int diff_crc[DIFF_SECTOR_COUNT] = {")
        for i in range(0, len(batch), 6):
            L.append("    " + ", ".join("0x%08Xu" % e["crc"] for e in batch[i:i + 6]) + ",")
        L.append("};")
        (DEC / "diff_assets.h").write_text("\n".join(L) + "\n", encoding="utf-8")

        out = out_dir / ("probe_baseline_ref_%d.so" % bi)
        p = subprocess.run([str(GCC)] + FLAGS + ["-I" + str(BOOT), str(BOOT / "probe_diff.c"),
                                                 "-o", str(out)], capture_output=True)
        if p.returncode != 0:
            print("批 %d 编译失败：" % bi)
            print(p.stderr.decode("utf-8", "replace")[:800])
            return 1
        t = subprocess.run([str(OBJDUMP), "-T", str(out)], capture_output=True, text=True,
                           encoding="utf-8", errors="replace").stdout
        print("  批 %d: %d 扇区 -> %s (%d B, 未定义 %d)"
              % (bi, len(batch), out.name, out.stat().st_size, t.count("*UND*")))
        plan.append(dict(batch=bi, file=out.name, count=len(batch), sectors=[e["sector"] for e in batch]))

    meta = dict(partitions=dict((k, sorted(v)) for k, v in per_part.items()),
                total_sectors=len(entries), batches=plan)
    (ROOT / "_data" / "baseline_ref_plan.json").write_text(
        json.dumps(meta, indent=1, ensure_ascii=False), encoding="utf-8")
    print("\n清单 -> _data/baseline_ref_plan.json")
    return 0


if __name__ == "__main__":
    sys.exit(main())
