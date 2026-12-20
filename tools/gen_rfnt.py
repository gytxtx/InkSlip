#!/usr/bin/env python3
"""
Generate fixed-size 1-bit monochrome .rfnt v1 bitmap font files from a TTF/TTC font.
Requires Pillow (`pip install pillow`).

Render modes:
  - mono (default): FreeType native 1-bit monochrome hinting (uses embedded bitmaps in
    SimSun/SimHei/SimKai when available, preserving crisp 1px strokes with zero dropout).
  - aa: 2x supersampled grayscale + configurable threshold (good for thin modern sans/serif).

Examples:
    python tools/gen_rfnt.py --font C:/Windows/Fonts/simsun.ttc --size 16 --out song16.rfnt
    python tools/gen_rfnt.py --font C:/Windows/Fonts/msyh.ttc   --size 16 --mode aa --threshold 85 --out yahei16.rfnt
"""

import argparse
import pathlib
import struct
import sys


def collect_gb2312_chars() -> set[int]:
    cps = set(range(0x20, 0x7F))
    for lead in range(0xA1, 0xF8):
        for trail in range(0xA1, 0xFF):
            try:
                ch = bytes([lead, trail]).decode("gb2312")
                if len(ch) == 1:
                    cps.add(ord(ch))
            except UnicodeDecodeError:
                pass
    return cps


def collect_text_chars(paths: list[str]) -> set[int]:
    cps = set(range(0x20, 0x7F))
    for p in paths:
        text = pathlib.Path(p).read_text(encoding="utf-8", errors="ignore")
        for ch in text:
            if ord(ch) >= 0x20:
                cps.add(ord(ch))
    return cps


def pack_1bit_rows(img, threshold: int) -> bytes:
    w, h = img.size
    row_bytes = (w + 7) // 8
    out = bytearray(row_bytes * h)
    px = img.load()
    for y in range(h):
        for x in range(w):
            if px[x, y] >= threshold:
                out[y * row_bytes + (x >> 3)] |= (0x80 >> (x & 7))
    return bytes(out)


def bake_left_bearing(
    gw: int, gh: int, off_x: int, adv: int, pixel_size: int, packed: bytes
) -> tuple[int, bytes]:
    """Bake positive horizontal left bearing (x0) into a 1-bit MSB-first glyph bitmap."""
    if gw <= 0 or gh <= 0 or off_x <= 0:
        return gw, packed
    limit = min(255, max(adv, pixel_size))
    pad_x = min(off_x, max(0, limit - gw))
    if pad_x <= 0:
        return gw, packed
    new_gw = gw + pad_x
    src_rb = (gw + 7) // 8
    dst_rb = (new_gw + 7) // 8
    out = bytearray(dst_rb * gh)
    for y in range(gh):
        sbase = y * src_rb
        dbase = y * dst_rb
        for sx in range(gw):
            if packed[sbase + (sx >> 3)] & (0x80 >> (sx & 7)):
                tx = sx + pad_x
                out[dbase + (tx >> 3)] |= (0x80 >> (tx & 7))
    return new_gw, bytes(out)


def compute_vertical_shift(font, pixel_size: int, mode: str) -> int:
    """Normalize excessive top bearing (e.g. Microsoft YaHei) so CJK glyphs fit inside [0, pixel_size]."""
    sample_chars = ["\u56fd", "\u6c38", "\u58a8", "\u4e00", "H", "g"]  # 国 永 墨 一 H g
    y0s = []
    y1s = []
    for ch in sample_chars:
        bb = font.getbbox(ch, mode="1" if mode == "mono" else "L")
        if bb:
            y0s.append(bb[1])
            y1s.append(bb[3])
    if not y0s:
        return 0
    top = min(y0s)
    bottom = max(y1s)
    # Shift upward if glyphs sink past pixel_size while having unused top padding
    if bottom > pixel_size and top > 0:
        return min(top, bottom - pixel_size)
    return 0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--font", required=True, help="Path to TTF/OTF/TTC font file")
    parser.add_argument("--index", type=int, default=0, help="Face index inside TTC")
    parser.add_argument("--size", type=int, default=16, help="Pixel size (e.g. 12, 14, 16, 18, 20)")
    parser.add_argument("--line-height", type=int, default=0, help="Line height (default size+2)")
    parser.add_argument("--mode", choices=["mono", "aa"], default="mono",
                        help="mono=1-bit native hinting (best for SimSun/SimHei/SimKai), aa=2x supersampled")
    parser.add_argument("--threshold", type=int, default=90,
                        help="Binarization threshold 0..255 for aa mode (default 90 to preserve thin strokes)")
    parser.add_argument("--charset", choices=["ascii", "gb2312"], default="gb2312")
    parser.add_argument("--from-text", nargs="*", default=[], help="Extra UTF-8 text files to include")
    parser.add_argument("--out", required=True, help="Output .rfnt file path")
    args = parser.parse_args()

    try:
        from PIL import Image, ImageDraw, ImageFont
    except ImportError:
        print("Pillow is required: pip install pillow", file=sys.stderr)
        sys.exit(1)

    font = ImageFont.truetype(args.font, size=args.size, index=args.index)
    ascent, _descent = font.getmetrics()
    line_height = args.line_height if args.line_height > 0 else (args.size + 2)
    v_shift = compute_vertical_shift(font, args.size, args.mode)

    # For 2x supersampled AA mode
    font_2x = ImageFont.truetype(args.font, size=args.size * 2, index=args.index) if args.mode == "aa" else None

    if args.from_text:
        cps = collect_text_chars(args.from_text)
    elif args.charset == "gb2312":
        cps = collect_gb2312_chars()
    else:
        cps = set(range(0x20, 0x7F))

    sorted_cps = sorted(cps)
    entries = []
    bitmaps = bytearray()
    header_size = 16
    table_size = len(sorted_cps) * 12
    base_offset = header_size + table_size

    for cp in sorted_cps:
        ch = chr(cp)
        adv = max(1, int(round(font.getlength(ch))))

        if args.mode == "mono":
            bbox = font.getbbox(ch, mode="1")
            if bbox is None:
                entries.append((cp, base_offset + len(bitmaps), 0, 0, min(255, adv), 0))
                continue
            x0, y0, x1, y1 = bbox
            gw = max(0, x1 - x0)
            gh = max(0, y1 - y0)
            if gw == 0 or gh == 0:
                entries.append((cp, base_offset + len(bitmaps), 0, 0, min(255, adv), 0))
                continue
            img = Image.new("L", (gw, gh), 0)
            draw = ImageDraw.Draw(img)
            draw.fontmode = "1"
            draw.text((-x0, -y0), ch, fill=255, font=font)
            packed = pack_1bit_rows(img, 128)
            off_x = x0
            off_y = max(-128, min(127, y0 - v_shift))
        else:
            bbox2 = font_2x.getbbox(ch, mode="L")
            if bbox2 is None:
                entries.append((cp, base_offset + len(bitmaps), 0, 0, min(255, adv), 0))
                continue
            x0, y0, x1, y1 = bbox2
            gw2 = max(0, x1 - x0)
            gh2 = max(0, y1 - y0)
            if gw2 == 0 or gh2 == 0:
                entries.append((cp, base_offset + len(bitmaps), 0, 0, min(255, adv), 0))
                continue
            img2 = Image.new("L", (gw2, gh2), 0)
            draw2 = ImageDraw.Draw(img2)
            draw2.fontmode = "L"
            draw2.text((-x0, -y0), ch, fill=255, font=font_2x)
            gw = max(1, (gw2 + 1) // 2)
            gh = max(1, (gh2 + 1) // 2)
            img = img2.resize((gw, gh), Image.Resampling.BILINEAR)
            packed = pack_1bit_rows(img, args.threshold)
            off_x = int(round(x0 / 2.0))
            off_y = max(-128, min(127, int(round(y0 / 2.0)) - v_shift))

        gw, packed = bake_left_bearing(gw, gh, off_x, adv, args.size, packed)
        bmp_off = base_offset + len(bitmaps)
        bitmaps.extend(packed)
        entries.append((cp, bmp_off, min(255, gw), min(255, gh), min(255, adv), off_y))

    out_path = pathlib.Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("wb") as f:
        f.write(struct.pack("<4sBBBBII", b"RFNT", 1, args.size, line_height, min(255, ascent), len(entries), 0))
        for cp, off, gw, gh, adv, off_y in entries:
            f.write(struct.pack("<IIBBBb", cp, off, gw, gh, adv, off_y))
        f.write(bitmaps)

    print(f"Wrote {out_path} ({len(entries)} glyphs, mode={args.mode}, v_shift={v_shift}, {out_path.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
