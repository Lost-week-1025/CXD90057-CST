#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""make_brand.py -- 从线稿生成成套品牌素材（深色主题适配）。

输入：6700lostweek.jpg（白底黑线画）
输出：ui/assets/
    app.ico          多尺寸图标（深色圆角 + 发光线稿）
    avatar_96.png    侧栏头像
    avatar_192.png   高清头像（HiDPI）
    hero.png         概览页横幅装饰（线稿淡色，右侧出血）
    brand.json       主色抽取结果，供 UI 主题引用

做法
    1. 取灰度，线条 = 255 - gray 作为 alpha
    2. 线条染成主题色（默认 #7dd3fc 冷蓝）
    3. 叠到深色渐变圆角底板上
    4. 导出多尺寸
"""
from __future__ import annotations

import json
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

SRC = Path(r"E:\Agent\CXDD90057-6700-FP\作者头像和联系方式\ICON\6700lostweek.jpg")
OUT = Path(r"E:\Agent\CXDD90057-6700-FP\ui\assets")

LINE = (186, 230, 253)       # #bae6fd 更亮的冷蓝
BG_TOP = (12, 30, 54)        # #0c1e36 深海军蓝
BG_BOT = (34, 22, 60)        # #22163c 深紫
SIZE = 512                   # 母版尺寸


def rounded_mask(size: int, radius_ratio: float = 0.22) -> Image.Image:
    m = Image.new("L", (size, size), 0)
    d = ImageDraw.Draw(m)
    r = int(size * radius_ratio)
    d.rounded_rectangle((0, 0, size - 1, size - 1), radius=r, fill=255)
    return m


def gradient(size: int) -> Image.Image:
    """左上→右下 的对角渐变。"""
    g = Image.new("RGB", (size, size))
    px = g.load()
    for y in range(size):
        for x in range(size):
            t = (x + y) / (2.0 * (size - 1))
            px[x, y] = tuple(int(BG_TOP[i] + (BG_BOT[i] - BG_TOP[i]) * t) for i in range(3))
    return g


def line_layer(src: Path, size: int) -> Image.Image:
    """白底黑线 → 透明底彩色线稿。"""
    im = Image.open(src).convert("L")
    im = im.resize((size, size), Image.LANCZOS)
    # 黑线 → alpha 255；白底 → alpha 0
    alpha = im.point(lambda v: max(0, min(255, int((255 - v) * 1.9))))
    layer = Image.new("RGBA", (size, size), LINE + (0,))
    layer.putalpha(alpha)
    return layer


def build_icon(size: int) -> Image.Image:
    base = gradient(size)
    mask = rounded_mask(size)
    # 内描边
    edge = Image.new("RGBA", (size, size), (255, 255, 255, 26))
    em = Image.new("L", (size, size), 0)
    ImageDraw.Draw(em).rounded_rectangle(
        (1, 1, size - 2, size - 2), radius=int(size * 0.22), outline=255, width=max(1, size // 128))
    edge.putalpha(Image.composite(em, Image.new("L", (size, size), 0), mask))

    # 线稿缩到 74%，略上移
    inner = int(size * 0.80)
    art = line_layer(SRC, inner)
    canvas = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    off = (size - inner) // 2
    canvas.paste(art, (off, off - int(size * 0.02)), art)

    out = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    out.paste(base, (0, 0))
    out = Image.composite(out, Image.new("RGBA", (size, size), (0, 0, 0, 0)), mask)
    out = Image.alpha_composite(out, edge)
    out = Image.alpha_composite(out, canvas)
    return out


def build_hero(w: int, h: int) -> Image.Image:
    """概览页横幅：右侧淡线稿，左侧深色渐变。"""
    bg = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(bg)
    for x in range(w):
        t = x / max(1, w - 1)
        c = tuple(int(BG_TOP[i] + (BG_BOT[i] - BG_TOP[i]) * t) for i in range(3))
        d.line([(x, 0), (x, h)], fill=c + (255,))

    inner = int(h * 1.55)
    art = line_layer(SRC, inner)
    # 右侧裁切
    canvas = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ax = w - int(inner * 0.62)
    ay = -(inner - h) // 2
    canvas.paste(art, (ax, ay), art)
    # 降低不透明度
    a = canvas.getchannel("A").point(lambda v: int(v * 0.55))
    canvas.putalpha(a)
    return Image.alpha_composite(bg, canvas)


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    master = build_icon(SIZE)
    master.save(OUT / "icon_master.png")

    # 图标多尺寸
    master.save(OUT / "app.ico",
                sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    for s, name in ((96, "avatar_96.png"), (192, "avatar_192.png"), (256, "avatar_256.png")):
        master.resize((s, s), Image.LANCZOS).save(OUT / name)

    hero = build_hero(1200, 180)
    hero.save(OUT / "hero.png")

    (OUT / "brand.json").write_text(json.dumps({
        "line": "#%02X%02X%02X" % LINE,
        "bg_top": "#%02X%02X%02X" % BG_TOP,
        "bg_bot": "#%02X%02X%02X" % BG_BOT,
        "source": str(SRC),
    }, ensure_ascii=False, indent=1), encoding="utf-8")

    for p in sorted(OUT.glob("*")):
        if p.is_file():
            try:
                print("  %-18s %8d B" % (p.name, p.stat().st_size))
            except OSError:
                pass
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
