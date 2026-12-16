#!/usr/bin/env python3
"""Generate source/font_data.h: embedded bitmap fonts for gh-updater.

Four bundled OFL fonts, each baked at exactly the pixel sizes the GUI
draws (SIZES; gui_part.h maps every call site onto one of them), so
drawing is a 1:1 texel copy with integer pen positions -- no
draw-time scaling, which is what blurred v1.0.0 text (single 40 px
master atlas scaled to every size).  The framebuffer is fixed at
1920x1080 (Switch 2 handheld and docked 1080p), so baked pixels land
1:1 on screen.

Per font and size: glyphs rendered with PIL (FreeType), trimmed to
their non-zero alpha box, shelf-packed (1 px padding) into an atlas,
alpha stored 4-bit packed (two pixels per byte, high nibble first,
value = round(alpha/17); GUI expands nibble*17), then the packed
atlas is zlib-compressed and embedded; the GUI inflates only the
selected font.  Codepoints missing from a font fall back to DejaVu
Sans at bake time (currently U+2715); codepoints missing from both
are skipped with a warning and drawn as a hollow box (or, for the
runtime custom font, taken from the bundled default font).

Font files: Noto Sans CJK JP from the system TTC; M PLUS 1p, BIZ
UDPGothic and Zen Maru Gothic from tools/fonts/ (downloaded from
google/fonts, OFL 1.1; licenses in tools/licenses/).  If a file is
missing the script downloads it from the pinned URL below.

Deterministic and re-runnable:

    python3 tools/make_font.py
"""

import hashlib
import math
import os
import sys
import urllib.request
import zlib

from PIL import Image, ImageDraw, ImageFont
from fontTools.ttLib import TTCollection, TTFont

SIZES = [26, 30, 34, 38, 44, 48]  # every size the GUI draws
ATLAS_W = 1024
PADDING = 1

DEJAVU_TTF = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"

# id, display name, local path (relative to repo), TTC index or None,
# download URL if missing.
FONTS = [
    ("noto", "Noto Sans CJK JP",
     "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", 0, None),
    ("mplus1p", "M PLUS 1p", "tools/fonts/MPLUS1p-Regular.ttf", None,
     "https://github.com/google/fonts/raw/main/ofl/mplus1p/"
     "MPLUS1p-Regular.ttf"),
    ("bizudp", "BIZ UDPGothic", "tools/fonts/BIZUDPGothic-Regular.ttf",
     None,
     "https://github.com/google/fonts/raw/main/ofl/bizudpgothic/"
     "BIZUDPGothic-Regular.ttf"),
    ("zenmaru", "Zen Maru Gothic",
     "tools/fonts/ZenMaruGothic-Regular.ttf", None,
     "https://github.com/google/fonts/raw/main/ofl/zenmarugothic/"
     "ZenMaruGothic-Regular.ttf"),
]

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



def render_glyph(font, cp, pixel_size):
    """Render one glyph; return dict with trimmed bitmap and metrics."""
    ch = chr(cp)
    advance = int(math.floor(font.getlength(ch) + 0.5))
    origin = pixel_size * 2
    canvas = Image.new("L", (pixel_size * 4, pixel_size * 4), 0)
    ImageDraw.Draw(canvas).text(
        (origin, origin), ch, font=font, fill=255, anchor="ls"
    )
    bbox = canvas.getbbox()
    if bbox is None:
        return {"cp": cp, "x": 0, "y": 0, "w": 0, "h": 0,
                "bearing_x": 0, "bearing_y": 0, "advance": advance,
                "bitmap": b""}
    if bbox[0] == 0 or bbox[1] == 0 or bbox[2] == canvas.width \
            or bbox[3] == canvas.height:
        raise RuntimeError(f"U+{cp:04X} touches render canvas edge")
    trimmed = canvas.crop(bbox)
    return {"cp": cp, "x": 0, "y": 0,
            "w": trimmed.width, "h": trimmed.height,
            "bearing_x": bbox[0] - origin,
            "bearing_y": origin - bbox[1],
            "advance": advance, "bitmap": trimmed.tobytes()}


def pack(glyphs):
    """Shelf-pack glyphs (tallest first) into an 8-bit alpha atlas."""
    order = sorted((g for g in glyphs if g["w"] > 0 and g["h"] > 0),
                   key=lambda g: (-g["h"], g["cp"]))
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


def pack4(atlas):
    """8-bit alpha -> 4-bit packed (high nibble first)."""
    out = bytearray((len(atlas) + 1) // 2)
    for i, a in enumerate(atlas):
        v = (a + 8) // 17
        if v > 15:
            v = 15
        if i & 1:
            out[i // 2] |= v
        else:
            out[i // 2] |= v << 4
    return bytes(out)


def byte_lines(data):
    lines, line = [], "    "
    for b in data:
        tok = f"{b},"
        if len(line) + len(tok) > 100:
            lines.append(line)
            line = "    "
        line += tok
    if line.strip():
        lines.append(line)
    return "\n".join(lines)


def load_cmap(path, index):
    if index is not None:
        with TTCollection(path) as ttc:
            return ttc.fonts[index].getBestCmap()
    with TTFont(path) as ttf:
        return ttf.getBestCmap()


def ensure_font(repo, rel_path, url):
    path = rel_path if os.path.isabs(rel_path) else os.path.join(repo, rel_path)
    if not os.path.exists(path):
        if not url:
            raise SystemExit(f"font file missing: {path}")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        print(f"downloading {url} -> {path}", file=sys.stderr)
        urllib.request.urlretrieve(url, path)
    return path


def main():
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_path = os.path.join(repo, "source", "font_data.h")
    dejavu_cmap = load_cmap(DEJAVU_TTF, None)
    cps = charset()

    out = []
    out.append("/* Generated by tools/make_font.py -- do not edit by hand.")
    out.append(" * Bundled OFL fonts baked at exact GUI pixel sizes")
    out.append(" * (no draw-time scaling); 4-bit packed alpha,")
    out.append(" * zlib-compressed atlases, inflated for the selected")
    out.append(" * font only.  See tools/make_font.py for details. */")
    out.append("#ifndef FONT_DATA_H")
    out.append("#define FONT_DATA_H")
    out.append("")
    out.append("#include <stdint.h>")
    out.append("")
    out.append("typedef struct { uint32_t cp; uint16_t x, y, w, h;")
    out.append("                 int16_t bearing_x, bearing_y;")
    out.append("                 uint16_t advance; } FontGlyph;")
    out.append("")
    out.append("typedef struct {")
    out.append("    int size;        /* nominal pixel size */")
    out.append("    int baseline;    /* baseline offset from line top */")
    out.append("    const FontGlyph* glyphs;")
    out.append("    int glyph_count;")
    out.append("    int atlas_w, atlas_h;")
    out.append("    const unsigned char* comp;  /* zlib stream */")
    out.append("    uint32_t comp_len;")
    out.append("    uint32_t raw_len;  /* 4-bit packed atlas bytes */")
    out.append("} FontFaceDef;")
    out.append("")
    out.append("typedef struct {")
    out.append("    const char* id;")
    out.append("    const char* name;")
    out.append("    const FontFaceDef* faces;")
    out.append("    int face_count;")
    out.append("} FontDef;")
    out.append("")

    font_defs = []
    for fid, name, rel_path, index, url in FONTS:
        path = ensure_font(repo, rel_path, url)
        cmap = load_cmap(path, index)
        face_entries = []
        for size in SIZES:
            font = ImageFont.truetype(path, size, index=index or 0)
            dejavu = ImageFont.truetype(DEJAVU_TTF, size)
            glyphs, fallback, missing = [], [], []
            for cp in cps:
                if cp in cmap:
                    glyphs.append(render_glyph(font, cp, size))
                elif cp in dejavu_cmap:
                    fallback.append(cp)
                    glyphs.append(render_glyph(dejavu, cp, size))
                else:
                    missing.append(cp)
            glyphs.sort(key=lambda g: g["cp"])
            atlas, atlas_h = pack(glyphs)
            packed = pack4(atlas)
            comp = zlib.compress(packed, 9)
            baseline = (size * 36 + 20) // 40
            gname = f"FONT_GLYPHS_{fid}_{size}"
            aname = f"FONT_ATLAS_{fid}_{size}"
            out.append(f"static const FontGlyph {gname}[] = {{")
            for g in glyphs:
                out.append(
                    "    { 0x%04X, %d, %d, %d, %d, %d, %d, %d },"
                    % (g["cp"], g["x"], g["y"], g["w"], g["h"],
                       g["bearing_x"], g["bearing_y"], g["advance"]))
            out.append("};")
            out.append(f"static const unsigned char {aname}[] = {{")
            out.append(byte_lines(comp))
            out.append("};")
            face_entries.append(
                "    { %d, %d, %s, (int)(sizeof(%s)/sizeof(%s[0])), "
                "%d, %d, %s, %d, %d },"
                % (size, baseline, gname, gname, gname,
                   ATLAS_W, atlas_h, aname, len(comp), len(packed)))
            print(f"{fid} {size}px: glyphs={len(glyphs)} "
                  f"fallback={[hex(c) for c in fallback]} "
                  f"missing={[hex(c) for c in missing]} "
                  f"atlas={ATLAS_W}x{atlas_h} packed={len(packed)} "
                  f"zlib={len(comp)}")
        out.append(f"static const FontFaceDef FONT_FACES_{fid}[] = {{")
        out.extend(face_entries)
        out.append("};")
        out.append("")
        font_defs.append(
            '    { "%s", "%s", FONT_FACES_%s, '
            '(int)(sizeof(FONT_FACES_%s)/sizeof(FONT_FACES_%s[0])) },'
            % (fid, name, fid, fid, fid))

    out.append("static const FontDef FONT_DEFS[] = {")
    out.extend(font_defs)
    out.append("};")
    # Charset list for the runtime custom-font renderer (stb_truetype).
    out.append("static const uint32_t FONT_CHARSET[] = {")
    line = "    "
    for cp in cps:
        tok = f"0x{cp:04X},"
        if len(line) + len(tok) > 100:
            out.append(line)
            line = "    "
        line += tok
    if line.strip():
        out.append(line)
    out.append("};")
    out.append("#define FONT_CHARSET_COUNT "
               "((int)(sizeof(FONT_CHARSET)/sizeof(FONT_CHARSET[0])))")
    out.append("")
    out.append("#define FONT_DEF_COUNT "
               "((int)(sizeof(FONT_DEFS)/sizeof(FONT_DEFS[0])))")
    out.append("")
    out.append("#endif /* FONT_DATA_H */")
    text = "\n".join(out) + "\n"
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print(f"wrote {out_path} ({len(text.encode('utf-8'))} bytes)")


if __name__ == "__main__":
    main()
