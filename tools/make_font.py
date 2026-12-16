#!/usr/bin/env python3
"""Generate source/font_data.h: an embedded 8-bit alpha bitmap font.

Master pixel size is 40.  Glyphs are rendered with PIL (FreeType) from
Noto Sans CJK JP (index 0 of the TTC), trimmed to their non-zero alpha
bounding box, and shelf-packed (1 px padding) into a single atlas.

Codepoints missing from Noto Sans CJK JP fall back to DejaVu Sans
(currently only U+2715); codepoints missing from both are skipped with
a warning.  Bearings/advance are in master-size pixels, relative to the
pen origin on the baseline: bearing_x is the offset from the pen x to
the glyph's left edge, bearing_y is the distance from the baseline up
to the glyph's top edge.

The atlas is emitted with C99 designated initializers for runs of
non-zero bytes only; omitted bytes are zero-initialized by C.  This
keeps the header well under 1.5 MB (a plain decimal listing of every
byte, most of which are 0, would be ~1.64 MB) while sizeof(FONT_ATLAS)
is still exactly FONT_ATLAS_W * FONT_ATLAS_H.

Deterministic and re-runnable:

    python3 tools/make_font.py
"""

import math
import os
import sys

from PIL import Image, ImageDraw, ImageFont
from fontTools.ttLib import TTCollection, TTFont

PIXEL_SIZE = 40
ATLAS_W = 1024
PADDING = 1

NOTO_TTC = "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"
NOTO_JP_INDEX = 0  # verified: face 0 is "Noto Sans CJK JP"
DEJAVU_TTF = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"

JP_PUNCTUATION = "。、・「」『』（）【】：；！？〜…→←↑↓●○★✓✕＋−／＼｜＠＃％＆＊＝＜＞"
KANJI = (
    "更新候補追加検索設定一覧詳細戻選択決定取消実行確認警告実験安定最新現在入済"
    "未対応失敗成功完了情報注意削除保存登録名前説明言語星件数画面操作入力文字削除"
    "空白切替再起動終了開始停止進行状況容量速度時間分秒残容量不足接続通信切断再試"
    "行履歴復元退避上書書込読込生成検証展開圧縮形式種類対象範囲外許可拒否安全危険"
    "重要必須任意推奨非推奨互換環境本体画面表示非表示有効無効切換開閉進戻次前上下"
    "左右中央本家公式配布公開非公開無料有料購入価格円万千百十年月日時分秒週間今日"
    "明日昨日朝昼夜晩午前後今過去未来新古大小多少長短高低強弱明暗新旧良悪正誤真"
    "偽有無可否"
    # Kanji actually used by the v3 GUI strings (main.c/gui_part.h).
    "並付以使例先内別利制単厳参合回場変導待得性手押指探方既果気法照版用的目直立"
    "組結綴置能自葉蔵見触身達部限順"
)


def charset():
    cps = set()
    cps.update(range(0x20, 0x7F))          # ASCII printable 32..126
    cps.update(range(0x3041, 0x3097))      # hiragana U+3041..U+3096
    cps.update(range(0x30A1, 0x30FB))      # katakana U+30A1..U+30FA
    cps.update((0x30FB, 0x30FC))           # ・ and ー
    cps.update(ord(c) for c in JP_PUNCTUATION)
    cps.update(ord(c) for c in KANJI)
    return sorted(cps)


def render_glyph(font, cp):
    """Render one glyph; return dict with trimmed bitmap and metrics."""
    ch = chr(cp)
    advance = int(math.floor(font.getlength(ch) + 0.5))
    # Draw with the pen origin at (origin, origin) on the baseline
    # (anchor "ls" = left/baseline), on a canvas large enough that no
    # glyph at this size can touch the edge.
    origin = PIXEL_SIZE * 2
    canvas = Image.new("L", (PIXEL_SIZE * 4, PIXEL_SIZE * 4), 0)
    ImageDraw.Draw(canvas).text(
        (origin, origin), ch, font=font, fill=255, anchor="ls"
    )
    bbox = canvas.getbbox()  # tight box of non-zero alpha
    if bbox is None:  # e.g. space
        return {
            "cp": cp, "x": 0, "y": 0, "w": 0, "h": 0,
            "bearing_x": 0, "bearing_y": 0, "advance": advance,
            "bitmap": b"",
        }
    if bbox[0] == 0 or bbox[1] == 0 or bbox[2] == canvas.width \
            or bbox[3] == canvas.height:
        raise RuntimeError(f"U+{cp:04X} touches render canvas edge")
    trimmed = canvas.crop(bbox)
    return {
        "cp": cp, "x": 0, "y": 0,
        "w": trimmed.width, "h": trimmed.height,
        "bearing_x": bbox[0] - origin,
        "bearing_y": origin - bbox[1],
        "advance": advance,
        "bitmap": trimmed.tobytes(),
    }


def pack(glyphs):
    """Shelf-pack glyphs (tallest first for compactness) into the atlas.

    Returns (atlas_bytes, atlas_h).  Glyph dicts get x/y filled in;
    empty glyphs (space) keep x=y=0.
    """
    order = sorted(
        (g for g in glyphs if g["w"] > 0 and g["h"] > 0),
        key=lambda g: (-g["h"], g["cp"]),
    )
    x = y = shelf_h = 0
    for g in order:
        if x + g["w"] > ATLAS_W:
            x = 0
            y += shelf_h + PADDING
            shelf_h = 0
        g["x"], g["y"] = x, y
        x += g["w"] + PADDING
        shelf_h = max(shelf_h, g["h"])
    atlas_h = y + shelf_h

    atlas = bytearray(ATLAS_W * atlas_h)
    for g in order:
        w, h, data = g["w"], g["h"], g["bitmap"]
        for row in range(h):
            dst = (g["y"] + row) * ATLAS_W + g["x"]
            atlas[dst:dst + w] = data[row * w:(row + 1) * w]
    return bytes(atlas), atlas_h


def atlas_initializer(atlas):
    """C initializer text: designated runs of non-zero bytes only."""
    tokens = []
    i, n = 0, len(atlas)
    while i < n:
        if atlas[i] == 0:
            i += 1
            continue
        tokens.append(f"[{i}]={atlas[i]},")
        i += 1
        while i < n and atlas[i] != 0:
            tokens.append(f"{atlas[i]},")
            i += 1
    if atlas[-1] == 0:
        # Pin the array size to exactly W*H (omitted bytes are zero).
        tokens.append(f"[{n - 1}]=0,")
    lines, line = [], "    "
    for tok in tokens:
        if len(line) + len(tok) > 100:
            lines.append(line)
            line = "    "
        line += tok
    if line.strip():
        lines.append(line)
    return "\n".join(lines)


def main():
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_path = os.path.join(repo, "source", "font_data.h")

    noto = ImageFont.truetype(NOTO_TTC, PIXEL_SIZE, index=NOTO_JP_INDEX)
    dejavu = ImageFont.truetype(DEJAVU_TTF, PIXEL_SIZE)
    ascent, descent = noto.getmetrics()

    with TTCollection(NOTO_TTC) as ttc:
        noto_cmap = ttc.fonts[NOTO_JP_INDEX].getBestCmap()
    with TTFont(DEJAVU_TTF) as ttf:
        dejavu_cmap = ttf.getBestCmap()

    glyphs, fallback, missing = [], [], []
    for cp in charset():
        if cp in noto_cmap:
            glyphs.append(render_glyph(noto, cp))
        elif cp in dejavu_cmap:
            print(f"warning: U+{cp:04X} {chr(cp)!r} missing from "
                  f"Noto Sans CJK JP; using DejaVu Sans fallback",
                  file=sys.stderr)
            fallback.append(cp)
            glyphs.append(render_glyph(dejavu, cp))
        else:
            print(f"warning: U+{cp:04X} {chr(cp)!r} missing from "
                  f"both fonts; skipping", file=sys.stderr)
            missing.append(cp)

    glyphs.sort(key=lambda g: g["cp"])
    atlas, atlas_h = pack(glyphs)

    for g in glyphs:
        assert 0 <= g["x"] <= 0xFFFF and 0 <= g["y"] <= 0xFFFF
        assert 0 <= g["w"] <= 0xFFFF and 0 <= g["h"] <= 0xFFFF
        assert -0x8000 <= g["bearing_x"] <= 0x7FFF
        assert -0x8000 <= g["bearing_y"] <= 0x7FFF
        assert 0 <= g["advance"] <= 0xFFFF
        if g["w"] > 0:
            assert g["x"] + g["w"] <= ATLAS_W
            assert g["y"] + g["h"] <= atlas_h

    out = []
    out.append("/* Generated by tools/make_font.py -- do not edit by hand.")
    out.append(" * Embedded bitmap font, master pixel size "
               f"{PIXEL_SIZE}, 8-bit alpha.")
    out.append(" * Source: Noto Sans CJK JP (NotoSansCJK-Regular.ttc "
               f"index {NOTO_JP_INDEX});")
    if fallback:
        out.append(" * DejaVu Sans fallback for: "
                   + ", ".join(f"U+{cp:04X}" for cp in fallback) + ".")
    out.append(" * Glyph bitmaps are trimmed to their non-zero alpha box and")
    out.append(" * shelf-packed into FONT_ATLAS with 1 px padding.")
    out.append(" * bearing_y = pixels from baseline up to glyph top;")
    out.append(" * advance/bearings are at master size.")
    out.append(" * FONT_ATLAS uses C99 designated initializers for runs of")
    out.append(" * non-zero bytes; omitted bytes are zero.  Its size is")
    out.append(" * exactly FONT_ATLAS_W * FONT_ATLAS_H bytes, row-major. */")
    out.append("#ifndef FONT_DATA_H")
    out.append("#define FONT_DATA_H")
    out.append("")
    out.append("#include <stdint.h>")
    out.append("")
    out.append(f"#define FONT_PIXEL_SIZE {PIXEL_SIZE}")
    out.append(f"#define FONT_ASCENT {ascent}")
    out.append(f"#define FONT_ATLAS_W {ATLAS_W}")
    out.append(f"#define FONT_ATLAS_H {atlas_h}")
    out.append("")
    out.append("typedef struct { uint32_t cp; uint16_t x, y, w, h; "
               "int16_t bearing_x, bearing_y; uint16_t advance; } FontGlyph;")
    out.append("")
    out.append("static const FontGlyph FONT_GLYPHS[] = {")
    for g in glyphs:
        out.append(
            "    { 0x%04X, %d, %d, %d, %d, %d, %d, %d }, /* %s */"
            % (g["cp"], g["x"], g["y"], g["w"], g["h"],
               g["bearing_x"], g["bearing_y"], g["advance"], chr(g["cp"]))
        )
    out.append("};")
    out.append("#define FONT_GLYPH_COUNT "
               "(sizeof(FONT_GLYPHS)/sizeof(FONT_GLYPHS[0]))")
    out.append("")
    out.append("static const unsigned char FONT_ATLAS[] = {")
    out.append(atlas_initializer(atlas))
    out.append("};")
    out.append("")
    out.append("#endif /* FONT_DATA_H */")
    text = "\n".join(out) + "\n"

    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)

    print(f"Noto Sans CJK JP TTC index: {NOTO_JP_INDEX}")
    print(f"ascent={ascent} descent={descent} (descent not exported)")
    print(f"glyphs: {len(glyphs)} "
          f"(fallback: {[hex(cp) for cp in fallback]}, "
          f"missing/skipped: {[hex(cp) for cp in missing]})")
    print(f"atlas: {ATLAS_W} x {atlas_h} = {len(atlas)} bytes")
    print(f"wrote {out_path} ({len(text.encode('utf-8'))} bytes)")


if __name__ == "__main__":
    main()
