#!/usr/bin/env python3
"""
Generate fixed-size 1-bit monochrome .rfnt v1 bitmap font files from a TTF/OTF/TTC font.
Requires Pillow (`pip install pillow`).

Render modes:
  - auto (default): selects mono for bitmap/pixel fonts (SimSun/SimHei/WQY/Fusion Pixel/etc.)
    and 4x grid-aligned aa for vector fonts (LXGW WenKai/Noto/Microsoft YaHei/PingFang/etc.).
  - mono: FreeType native 1-bit monochrome hinting (uses embedded bitmaps when available).
  - aa: 4x grid-aligned supersampled BOX downsampling + optional gamma & threshold.

Examples:
    # Single 16px file (full charset: GB2312 + tools/full_font_extra.txt + ASCII)
    python tools/gen_rfnt.py --font C:/Windows/Fonts/simsun.ttc --size 16 --out song16.rfnt

    # Multi-size family pack matching InkSlip's auto-sized font resolver (wenkai14..20.rfnt)
    python tools/gen_rfnt.py --font LXGWWenKai-Regular.ttf --sizes 14,16,18,20 --gamma 0.9 --out dist/wenkai.rfnt --preview dist/wenkai_preview.png
"""

from __future__ import annotations

import argparse
import pathlib
import struct
import sys

SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

from gen_builtin_fonts import (  # noqa: E402
    AA_OVERSAMPLE,
    bake_left_bearing,
    build_gamma_lut,
    collect_extra_chars,
    collect_gb2312_chars,
    compute_vertical_shift,
    render_glyph,
    resolve_mode,
)

PREVIEW_LINES = [
    "《墨笺》——2.9寸单色墨水屏阅读器，支持“中英混排”与标点对齐。",
    "「落霞与孤鹜齐飞，秋水共长天一色。」12:34  85%  UTC+08:00",
    "The quick brown fox jumps over 123 lazy dogs. (il1|0O)",
]


def collect_text_chars(paths: list[str]) -> set[int]:
    cps = set(range(0x20, 0x7F))
    for p in paths:
        text = pathlib.Path(p).read_text(encoding="utf-8", errors="ignore")
        for ch in text:
            if 0x20 <= ord(ch) <= 0xFFFF:
                cps.add(ord(ch))
    return cps


def resolve_sized_output_path(base_out: pathlib.Path, px_size: int) -> pathlib.Path:
    """Build <prefix><px>.rfnt matching services::buildSizedFontPath()."""
    if base_out.suffix.lower() == ".rfnt":
        stem = base_out.stem.rstrip("0123456789") or base_out.stem
        return base_out.with_name(f"{stem}{px_size}.rfnt")
    stem = base_out.name.rstrip("0123456789") or base_out.name
    return base_out.with_name(f"{stem}{px_size}.rfnt")


def generate_single_rfnt(
    font_path: pathlib.Path,
    face_index: int,
    px_size: int,
    line_height_override: int,
    mode: str,
    threshold: int,
    gamma: float,
    sorted_cps: list[int],
    out_path: pathlib.Path,
    Image,
    ImageDraw,
    ImageFont,
) -> tuple[dict[int, tuple[int, int, int, int, bytes]], int, int]:
    """Generate one .rfnt v1 file and return (glyph_map_for_preview, glyph_count, skipped)."""
    font = ImageFont.truetype(str(font_path), size=px_size, index=face_index)
    ascent, _descent = font.getmetrics()
    line_height = line_height_override if line_height_override > 0 else (px_size + 2)
    v_shift = compute_vertical_shift(font, px_size, mode)
    font_aa = (
        ImageFont.truetype(str(font_path), size=px_size * AA_OVERSAMPLE, index=face_index)
        if mode == "aa"
        else None
    )
    gamma_lut = build_gamma_lut(gamma) if mode == "aa" else None

    # Probe .notdef so missing characters are omitted (letting Firmware fall back cleanly).
    notdef_sig = None
    try:
        nd = render_glyph(font, font_aa, "\uFFFE", mode, threshold, v_shift, Image, ImageDraw, gamma_lut)
        if nd[0] > 0 and nd[1] > 0 and nd[5]:
            notdef_sig = (nd[0], nd[1], nd[5])
    except Exception:
        notdef_sig = None

    preview_cps = {ord(ch) for line in PREVIEW_LINES for ch in line}
    preview_map: dict[int, tuple[int, int, int, int, bytes]] = {}

    raw_entries = []
    bitmaps = bytearray()
    skipped = 0

    for cp in sorted_cps:
        ch = chr(cp)
        gw, gh, adv, off_x, off_y, packed = render_glyph(
            font, font_aa, ch, mode, threshold, v_shift, Image, ImageDraw, gamma_lut
        )
        if (
            notdef_sig is not None
            and cp >= 0x80
            and cp not in (0x25A1, 0x3000)
            and (gw, gh, packed) == notdef_sig
        ):
            skipped += 1
            continue

        gw, packed = bake_left_bearing(gw, gh, off_x, adv, px_size, packed)
        rel_off = len(bitmaps)
        bitmaps.extend(packed)
        raw_entries.append((cp, rel_off, min(255, gw), min(255, gh), min(255, adv), off_y))
        if cp in preview_cps:
            preview_map[cp] = (min(255, gw), min(255, gh), min(255, adv), off_y, packed)

    header_size = 16
    table_size = len(raw_entries) * 12
    base_offset = header_size + table_size

    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("wb") as f:
        f.write(
            struct.pack(
                "<4sBBBBII",
                b"RFNT",
                1,
                px_size,
                min(255, line_height),
                min(255, ascent),
                len(raw_entries),
                0,
            )
        )
        for cp, rel_off, gw, gh, adv, off_y in raw_entries:
            f.write(struct.pack("<IIBBBb", cp, base_offset + rel_off, gw, gh, adv, off_y))
        f.write(bitmaps)

    print(
        f"Wrote {out_path} ({len(raw_entries)} glyphs, {skipped} missing skipped, "
        f"size={px_size}px, mode={mode}, v_shift={v_shift}, {out_path.stat().st_size} bytes)"
    )
    return preview_map, len(raw_entries), skipped


def render_preview_sheet(
    sections: list[tuple[str, int, dict[int, tuple[int, int, int, int, bytes]]]],
    preview_path: pathlib.Path,
    Image,
) -> None:
    """Render a 1-bit monochrome specimen PNG of the generated .rfnt glyph bitmaps."""
    width = 620
    pad_x = 12
    y_cursor = 12
    for _label, px_size, _gmap in sections:
        y_cursor += (px_size + 4) * len(PREVIEW_LINES) + 18
    height = max(64, y_cursor + 8)

    img = Image.new("1", (width, height), 1)  # 1 = white paper, 0 = black ink
    px = img.load()

    y = 12
    for _label, px_size, gmap in sections:
        step = px_size + 4
        for line in PREVIEW_LINES:
            cx = pad_x
            for ch in line:
                g = gmap.get(ord(ch))
                if g is None:
                    cx += px_size if ord(ch) >= 0x80 else (px_size // 2)
                    continue
                gw, gh, adv, off_y, packed = g
                rb = (gw + 7) // 8
                for sy in range(gh):
                    ty = y + off_y + sy
                    if ty < 0 or ty >= height:
                        continue
                    sbase = sy * rb
                    for sx in range(gw):
                        if packed[sbase + (sx >> 3)] & (0x80 >> (sx & 7)):
                            tx = cx + sx
                            if 0 <= tx < width:
                                px[tx, ty] = 0
                cx += adv
            y += step
        # Thin separator rule between sizes
        if y + 6 < height:
            for x in range(pad_x, width - pad_x, 2):
                px[x, y + 4] = 0
        y += 14

    preview_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(str(preview_path))
    print(f"Wrote preview {preview_path} ({width}x{height} 1-bit)")


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate InkSlip .rfnt v1 monochrome bitmap fonts.")
    parser.add_argument("--font", required=True, help="Path to TTF/OTF/TTC font file")
    parser.add_argument("--index", type=int, default=0, help="Face index inside TTC")
    parser.add_argument("--size", type=int, default=16, help="Single pixel size (ignored if --sizes is set)")
    parser.add_argument(
        "--sizes",
        default="",
        help="Comma-separated multi-size family export, e.g. 14,16,18,20 (names <prefix><px>.rfnt)",
    )
    parser.add_argument("--line-height", type=int, default=0, help="Line height override (default size+2)")
    parser.add_argument(
        "--mode",
        choices=["auto", "mono", "aa"],
        default="auto",
        help="auto (default), mono (native 1-bit hinting), or aa (4x grid-aligned BOX)",
    )
    parser.add_argument(
        "--threshold",
        type=int,
        default=90,
        help="Binarization threshold 0..255 for aa mode (default 90)",
    )
    parser.add_argument(
        "--gamma",
        type=float,
        default=1.0,
        help="Optional AA stroke gamma (>0, default 1.0; <1 thickens thin strokes)",
    )
    parser.add_argument(
        "--charset",
        choices=["ascii", "gb2312", "full"],
        default="full",
        help="full = GB2312 + tools/full_font_extra.txt + ASCII (default), gb2312, or ascii",
    )
    parser.add_argument("--from-text", nargs="*", default=[], help="Generate subset covering these UTF-8 text files")
    parser.add_argument("--out", required=True, help="Output .rfnt file path (or family prefix with --sizes)")
    parser.add_argument("--preview", default="", help="Optional path to save a 1-bit specimen PNG preview")
    args = parser.parse_args()

    try:
        from PIL import Image, ImageDraw, ImageFont
    except ImportError:
        print("Pillow is required: pip install pillow", file=sys.stderr)
        return 1

    font_path = pathlib.Path(args.font)
    if not font_path.is_file():
        print(f"Font file not found: {font_path}", file=sys.stderr)
        return 1

    mode = resolve_mode(args.mode, font_path)
    extra_file = SCRIPT_DIR / "full_font_extra.txt"

    if args.from_text:
        cps = collect_text_chars(args.from_text)
    elif args.charset == "full":
        cps = set(range(0x20, 0x7F)) | collect_gb2312_chars() | collect_extra_chars(extra_file)
    elif args.charset == "gb2312":
        cps = set(range(0x20, 0x7F)) | collect_gb2312_chars()
    else:
        cps = set(range(0x20, 0x7F))
    sorted_cps = sorted(cps)

    base_out = pathlib.Path(args.out)
    if args.sizes.strip():
        sizes = [int(tok.strip()) for tok in args.sizes.split(",") if tok.strip()]
        if not sizes:
            print("Invalid --sizes list", file=sys.stderr)
            return 1
        jobs = [(sz, resolve_sized_output_path(base_out, sz)) for sz in sizes]
    else:
        jobs = [(args.size, base_out)]

    preview_sections = []
    for px_size, out_path in jobs:
        pmap, _cnt, _skip = generate_single_rfnt(
            font_path=font_path,
            face_index=args.index,
            px_size=px_size,
            line_height_override=args.line_height,
            mode=mode,
            threshold=args.threshold,
            gamma=args.gamma,
            sorted_cps=sorted_cps,
            out_path=out_path,
            Image=Image,
            ImageDraw=ImageDraw,
            ImageFont=ImageFont,
        )
        if args.preview:
            preview_sections.append((out_path.name, px_size, pmap))

    if args.preview and preview_sections:
        render_preview_sheet(preview_sections, pathlib.Path(args.preview), Image)

    return 0


if __name__ == "__main__":
    sys.exit(main())
