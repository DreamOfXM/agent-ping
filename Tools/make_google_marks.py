#!/usr/bin/env python3
"""把 Gemini / Antigravity 两枚柱上剪影烘进 src/edge_marks2.h。

柱上的剪影是单色的（墨色染色，等价稿子 mask + currentColor），所以不能直接用
src/google_icons.h 那两枚 RGBA——它们是白底圆角徽板，alpha 是一整块方牌，抠出来只会
是个圆角方块。这里的做法是按彩度取形：徽板底板是白/浅灰（彩度≈0），标志本体是四色
渐变（彩度≥140），于是彩度只当种子，形状靠闭运算 + 填洞定，再取最大连通域、紧 bbox
方化、LANCZOS 重采样到 96——与 Tools/make_edge_marks.py 里 claude_alpha() 同一套
「从已内嵌位图取形」的路子，且输入全在仓库里，克隆下来也能重跑。

  python3 Tools/make_google_marks.py            写 src/edge_marks2.h
  python3 Tools/make_google_marks.py --preview  只出 /private/tmp 的对照图，不动仓库
"""
import math
import pathlib
import re
import sys

from PIL import Image, ImageFilter

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "src/google_icons.h"
OUT = ROOT / "src/edge_marks2.h"
N = 96
SENTINEL = "// [google-marks]"
SEED = 48.0                  # 彩度阈值：白底板≈0，标志本体≥140，48 只吃抗锯齿边缘
NAMES = {"gemini": "Gemini", "antigravity": "Antigravity"}


def rgba(name):
    src = SRC.read_text()
    m = re.search(r"static const char kGoogleIconHex%s\[\]\s*=\s*((?:\"[0-9a-fA-F]*\"\s*)+);" % name, src)
    if not m:
        raise SystemExit("kGoogleIconHex%s not found" % name)
    body = "".join(re.findall(r'"([0-9a-fA-F]*)"', m.group(1)))
    n = int(math.isqrt(len(body) // 8))
    return Image.frombytes("RGBA", (n, n), bytes.fromhex(body))


def chroma_mask(im):
    """彩度判「这是标志本体还是白底板」，闭运算补住渐变里发白的段落，再填掉内部空洞。

    四色渐变的中间过渡带会经过低彩度（偏白），逐像素取彩度会在徽形上咬出洞；所以彩度
    只当种子，形状靠「闭运算 + 从外向内洪泛填洞」定，边缘的柔和过渡交给后面 LANCZOS。
    """
    rb, gb, bb, ab = (c.tobytes() for c in im.split())
    out = bytearray(len(ab))
    for i, a in enumerate(ab):
        if a >= 8:
            c = max(rb[i], gb[i], bb[i]) - min(rb[i], gb[i], bb[i])
            if c >= SEED:
                out[i] = 255
    m = Image.frombytes("L", im.size, bytes(out))
    m = m.filter(ImageFilter.MaxFilter(3)).filter(ImageFilter.MinFilter(3))
    return fill_holes(m)


def fill_holes(m):
    """从四条边洪泛「非徽形」区域，洪泛不到的空白就是徽形内部，补成实心。"""
    w, h = m.size
    d = m.tobytes()
    total = w * h
    outside = bytearray(total)
    stack = [i for i in range(total)
             if not d[i] and (i < w or i >= total - w or i % w in (0, w - 1))]
    for i in stack:
        outside[i] = 1
    while stack:
        j = stack.pop()
        x, y = j % w, j // w
        for k in (j - 1 if x else -1, j + 1 if x < w - 1 else -1,
                  j - w if y else -1, j + w if y < h - 1 else -1):
            if 0 <= k < total and not d[k] and not outside[k]:
                outside[k] = 1
                stack.append(k)
    return Image.frombytes("L", (w, h),
                           bytes(255 if (d[i] or not outside[i]) else 0 for i in range(total)))


def largest_blob(a):
    """只留最大连通域，把徽板边缘残留的杂点/描边碎块清掉。"""
    w, h = a.size
    d = a.tobytes()
    total = w * h
    seen = bytearray(total)
    best, best_n = None, 0
    for i, v in enumerate(d):
        if v < 32 or seen[i]:
            continue
        stack, blob, n = [i], [], 0
        seen[i] = 1
        while stack:
            j = stack.pop()
            blob.append(j)
            n += 1
            x, y = j % w, j // w
            for k in (j - 1 if x else -1, j + 1 if x < w - 1 else -1,
                      j - w if y else -1, j + w if y < h - 1 else -1):
                if 0 <= k < total and d[k] >= 32 and not seen[k]:
                    seen[k] = 1
                    stack.append(k)
        if n > best_n:
            best, best_n = blob, n
    vals = bytearray(total)
    for j in best:
        vals[j] = d[j]
    return Image.frombytes("L", (w, h), bytes(vals)), best_n


def square_crop(a):
    """紧 bbox 方化（柱上其他几枚的 bbox 都吃满格子，满幅才是这里的规矩）。"""
    a = a.crop(a.getbbox())
    side = max(a.size)
    pad = Image.new("L", (side, side), 0)
    pad.paste(a, ((side - a.size[0]) // 2, (side - a.size[1]) // 2))
    return pad.resize((N, N), Image.LANCZOS)


def mark(name):
    a, _ = largest_blob(chroma_mask(rgba(NAMES[name])))
    return square_crop(a)


def emit(name, a):
    hexs = a.tobytes().hex().upper()
    lines = ['    "' + hexs[i:i + 96] + '"' for i in range(0, len(hexs), 96)]
    lines[-1] += ";"
    return "static const char* kMark2Hex%s =\n" % name.capitalize() + "\n".join(lines)


def preview(blobs):
    tile = Image.new("RGB", (N * 2 + 24, N * 2 + 24), (24, 26, 30))
    x = 12
    for a in blobs.values():
        white = Image.merge("RGB", [a, a, a])
        tile.paste(white, (x, 12))
        tile.paste(white.resize((72, 72), Image.LANCZOS), (x + 12, 12 + N + 12))
        x += N + 24
    tile.save("/private/tmp/google_marks_preview.png")
    for n, a in blobs.items():
        d = a.tobytes()
        print(n, "bbox", a.getbbox(), "fill", round(len([p for p in d if p]) / N / N, 3),
              "mean", round(sum(d) / N / N / 255, 3))
    print("/private/tmp/google_marks_preview.png")


def main():
    blobs = {n: mark(n) for n in NAMES}
    if "--preview" in sys.argv:
        preview(blobs)
        return
    text = OUT.read_text()
    cut = text.find(SENTINEL)
    text = (text[:cut].rstrip("\n") + "\n\n") if cut >= 0 else (text.rstrip("\n") + "\n\n")
    head = ("// [google-marks] 以下两枚由 Tools/make_google_marks.py 从 src/google_icons.h 的彩度\n"
            "// [google-marks] 抠出徽形（紧 bbox 方化 → 满幅 96），别手改这一段。\n")
    OUT.write_text(text + head + "\n".join(emit(n, a) for n, a in blobs.items()) + "\n")
    print(OUT, OUT.stat().st_size, "bytes")


main()
