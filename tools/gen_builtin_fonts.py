#!/usr/bin/env python3
"""Build InkSlip v2's embedded Emergency Font (~14 KB) and standalone 12px full CJK .rfnt asset.

Per ADR-0002:
  - Firmware embeds ONLY the minimal Emergency Font (`firmware/lib/gfx/emergency_font_data.inc`),
    covering printable ASCII + firmware UI strings (~14 KB Flash).
  - Full 12px CJK coverage is built as a standalone `.rfnt` v1 asset (`--rfnt-out`) for
    `/usr/fonts/fusion12.rfnt` on LittleFS or `/mnt/sd/fonts/` on MicroSD.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import struct

AA_OVERSAMPLE = 4

# Extra glyphs needed by dynamic firmware widgets (weather, clock, v2 bootstrap prompts)
UI_EXTRA_CHARS = (
    "°±晴阴多云雨雪雾霾风雷阵小中大暴转冻冰雹沙尘扬浮微轻度冷热温今明后天昨日时分"
    "配对码外置字库待机画面电子纸条收纳清屏管理台补全缺失默认加载"
)

MONO_PREFERRED_STEMS = (
    "simsun",
    "simhei",
    "simkai",
    "wqy-zenhei",
    "uming",
    "unifont",
    "fusion-pixel",
    "boutiquebitmap",
    "zpix",
    "ark-pixel",
)


def resolve_mode(raw_mode: str, font_path: pathlib.Path | None) -> str:
    m = raw_mode.strip().lower()
    if m in ("mono", "aa"):
        return m
    if font_path is not None:
        stem = font_path.stem.lower()
        for hint in MONO_PREFERRED_STEMS:
            if hint in stem:
                return "mono"
    return "aa"


def collect_gb2312_chars() -> set[int]:
    cps: set[int] = set()
    for lead in range(0xA1, 0xF8):
        for trail in range(0xA1, 0xFF):
            try:
                ch = bytes([lead, trail]).decode("gb2312")
                if len(ch) == 1:
                    cp = ord(ch)
                    if 0x80 <= cp <= 0xFFFF:
                        cps.add(cp)
            except UnicodeDecodeError:
                pass
    return cps


def collect_extra_chars(extra_file: pathlib.Path) -> set[int]:
    cps: set[int] = set()
    if not extra_file.is_file():
        return cps
    for line in extra_file.read_text(encoding="utf-8").splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        for ch in stripped:
            cp = ord(ch)
            if not ch.isspace() and 0x20 <= cp <= 0xFFFF:
                cps.add(cp)
    return cps


def collect_locale_ui_strings(locale_files: list[pathlib.Path]) -> list[str]:
    """Collect every firmware-facing UI string (excluding long sampleBook.body and web copy)."""
    parts: list[str] = []

    def walk(obj) -> None:
        if isinstance(obj, str):
            parts.append(obj)
        elif isinstance(obj, list):
            for item in obj:
                walk(item)
        elif isinstance(obj, dict):
            for v in obj.values():
                walk(v)

    for lf in locale_files:
        if not lf.is_file():
            continue
        data = json.loads(lf.read_text(encoding="utf-8"))
        meta = data.get("_meta", {})
        walk(meta.get("nativeName", ""))
        walk(meta.get("shortLabel", ""))
        walk(data.get("shared", {}))
        fw = data.get("firmware", {})
        for key, val in fw.items():
            if key == "sampleBook" and isinstance(val, dict):
                walk(val.get("title", ""))
                walk(val.get("fallbackLines", []))
            else:
                walk(val)
    return parts


def collect_ui_chars(ui_sources: list[pathlib.Path], locale_files: list[pathlib.Path]) -> list[int]:
    parts = [UI_EXTRA_CHARS]
    parts.extend(collect_locale_ui_strings(locale_files))
    for src in ui_sources:
        if src.is_file():
            parts.append(src.read_text(encoding="utf-8"))
    text = "\n".join(parts)
    cps = set(range(0x20, 0x7F))
    cps.update(ord(ch) for ch in text if 0x80 <= ord(ch) <= 0xFFFF)
    return sorted(cps)


def read_existing_stamp(path: pathlib.Path) -> str | None:
    if not path.is_file():
        return None
    try:
        with path.open("r", encoding="utf-8") as f:
            first = f.readline().strip()
        prefix = "// GENERATOR_STAMP: "
        if first.startswith(prefix):
            return first[len(prefix):].strip()
    except OSError:
        return None
    return None


def pack_1bit_rows(img, threshold: int) -> bytes:
    w, h = img.size
    row_bytes = (w + 7) // 8
    out = bytearray(row_bytes * h)
    px = img.load()
    for y in range(h):
        base = y * row_bytes
        for x in range(w):
            if px[x, y] >= threshold:
                out[base + (x >> 3)] |= (0x80 >> (x & 7))
    return bytes(out)


def compute_vertical_shift(font, pixel_size: int, mode: str) -> int:
    sample_chars = ["\u56fd", "\u6c38", "\u58a8", "\u4e00", "H", "g"]
    y0s, y1s = [], []
    for ch in sample_chars:
        bb = font.getbbox(ch, mode="1" if mode == "mono" else "L")
        if bb:
            y0s.append(bb[1])
            y1s.append(bb[3])
    if not y0s:
        return 0
    top, bottom = min(y0s), max(y1s)
    if bottom > pixel_size and top > 0:
        return min(top, bottom - pixel_size)
    return 0


def build_gamma_lut(gamma: float) -> list[int] | None:
    if abs(gamma - 1.0) <= 1e-4 or gamma <= 0.0:
        return None
    return [min(255, max(0, int(round(255.0 * ((i / 255.0) ** gamma))))) for i in range(256)]


def trim_and_pack_1bit(img, threshold: int) -> tuple[int, int, int, int, bytes]:
    """Binarize L-mode image at threshold, trim empty borders, return (trim_x, trim_y, w, h, packed)."""
    w, h = img.size
    px = img.load()
    min_x, min_y = w, h
    max_x, max_y = -1, -1
    for y in range(h):
        for x in range(w):
            if px[x, y] >= threshold:
                if x < min_x:
                    min_x = x
                if x > max_x:
                    max_x = x
                if y < min_y:
                    min_y = y
                if y > max_y:
                    max_y = y
    if max_x < min_x or max_y < min_y:
        return 0, 0, 0, 0, b""
    tw = max_x - min_x + 1
    th = max_y - min_y + 1
    row_bytes = (tw + 7) // 8
    out = bytearray(row_bytes * th)
    for sy in range(th):
        base = sy * row_bytes
        py = min_y + sy
        for sx in range(tw):
            if px[min_x + sx, py] >= threshold:
                out[base + (sx >> 3)] |= (0x80 >> (sx & 7))
    return min_x, min_y, tw, th, bytes(out)


def render_glyph(
    font,
    font_aa,
    ch: str,
    mode: str,
    threshold: int,
    v_shift: int,
    Image,
    ImageDraw,
    gamma_lut: list[int] | None = None,
):
    """Return (gw, gh, adv, off_x, off_y, packed_bytes)."""
    adv = max(1, min(255, int(round(font.getlength(ch)))))
    if mode == "mono":
        bbox = font.getbbox(ch, mode="1")
        if bbox is None:
            return 0, 0, adv, 0, 0, b""
        x0, y0, x1, y1 = bbox
        gw = max(0, x1 - x0)
        gh = max(0, y1 - y0)
        if gw == 0 or gh == 0:
            return 0, 0, adv, 0, 0, b""
        img = Image.new("L", (gw, gh), 0)
        draw = ImageDraw.Draw(img)
        draw.fontmode = "1"
        draw.text((-x0, -y0), ch, fill=255, font=font)
        packed = pack_1bit_rows(img, 128)
        off_y = max(-128, min(127, y0 - v_shift))
        return min(255, gw), min(255, gh), adv, x0, off_y, packed

    os_n = AA_OVERSAMPLE
    bbox_hi = font_aa.getbbox(ch, mode="L")
    if bbox_hi is None:
        return 0, 0, adv, 0, 0, b""
    x0, y0, x1, y1 = bbox_hi
    if x1 <= x0 or y1 <= y0:
        return 0, 0, adv, 0, 0, b""
    x0a = (x0 // os_n) * os_n
    y0a = (y0 // os_n) * os_n
    x1a = ((x1 + os_n - 1) // os_n) * os_n
    y1a = ((y1 + os_n - 1) // os_n) * os_n
    gw_hi = x1a - x0a
    gh_hi = y1a - y0a
    img_hi = Image.new("L", (gw_hi, gh_hi), 0)
    draw_hi = ImageDraw.Draw(img_hi)
    draw_hi.fontmode = "L"
    draw_hi.text((-x0a, -y0a), ch, fill=255, font=font_aa)
    gw_box = max(1, gw_hi // os_n)
    gh_box = max(1, gh_hi // os_n)
    img = img_hi.resize((gw_box, gh_box), Image.Resampling.BOX)
    if gamma_lut is not None:
        img = img.point(gamma_lut)
    trim_x, trim_y, gw, gh, packed = trim_and_pack_1bit(img, threshold)
    if gw == 0 or gh == 0:
        return 0, 0, adv, 0, 0, b""
    off_x = (x0a // os_n) + trim_x
    off_y = max(-128, min(127, (y0a // os_n) + trim_y - v_shift))
    return min(255, gw), min(255, gh), adv, off_x, off_y, packed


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


def fusion_codepoints(font_path: pathlib.Path) -> set[int]:
    """Read the bundled TTF's Unicode format-12 cmap, including non-BMP Han."""
    data = font_path.read_bytes()
    table_count = struct.unpack_from(">H", data, 4)[0]
    for i in range(table_count):
        tag, _, base, length = struct.unpack_from(">4sIII", data, 12 + 16 * i)
        if tag != b"cmap":
            continue
        cmap = memoryview(data)[base:base + length]
        count = struct.unpack_from(">H", cmap, 2)[0]
        for j in range(count):
            platform, encoding, offset = struct.unpack_from(">HHI", cmap, 4 + 8 * j)
            if (platform, encoding) != (3, 10) or struct.unpack_from(">H", cmap, offset)[0] != 12:
                continue
            groups = struct.unpack_from(">I", cmap, offset + 12)[0]
            result = set()
            for k in range(groups):
                first, last, glyph = struct.unpack_from(">III", cmap, offset + 16 + k * 12)
                if first > last or last > 0x10FFFF:
                    raise ValueError("Invalid Fusion Pixel cmap group")
                result.update(range(first + (glyph == 0), last + 1))
            return result
    raise ValueError("Bundled Fusion Pixel font has no Unicode format-12 cmap")


def bitmap_lines(name: str, data: bytes) -> list[str]:
    lines = [f"static const uint8_t {name}[] INKSLIP_PROGMEM = {{"]
    for i in range(0, len(data), 16):
        lines.append("    " + ", ".join(f"0x{v:02X}" for v in data[i:i + 16]) + ",")
    return lines + ["};", ""]


def generate_emergency_font(repo_root: pathlib.Path, force: bool = False) -> int:
    """Generate the ~14 KB embedded Emergency Font (`firmware/lib/gfx/emergency_font_data.inc`)."""
    font_path = repo_root / "tools/fonts/fusion-pixel/fusion-pixel-12px-monospaced-zh_hans.ttf"
    if not font_path.is_file():
        raise FileNotFoundError(f"Required Fusion Pixel font missing: {font_path}")

    locales = sorted((repo_root / "locales").glob("*.json"))
    out_path = repo_root / "firmware/lib/gfx/emergency_font_data.inc"

    digest = hashlib.sha256(b"inkslip-v2-emergency-font")
    for path in (pathlib.Path(__file__), font_path, *locales):
        digest.update(path.read_bytes())
    stamp = digest.hexdigest()[:32]

    if not force and read_existing_stamp(out_path) == stamp:
        print("[FONT] Emergency Font 12px up to date")
        return 0

    from PIL import Image, ImageDraw, ImageFont

    font = ImageFont.truetype(str(font_path), size=12)
    shift = compute_vertical_shift(font, 12, "mono")
    required = set(collect_ui_chars([], locales))
    missing = render_glyph(font, None, "\uFFFE", "mono", 128, shift, Image, ImageDraw)

    entries = []
    variable = bytearray()
    blocks: dict[int, list[int]] = {}
    fixed = bytearray()
    fixed_count = 0
    pending = bits = 0
    glyph_hash = hashlib.sha256()

    for cp in sorted(required):
        ch = chr(cp)
        w, h, advance, x, y, bitmap = render_glyph(font, None, ch, "mono", 128, shift, Image, ImageDraw)
        if (
            advance not in (6, 12)
            or w > 12
            or h > 12
            or (not ch.isspace() and (not any(bitmap) or (w, h, bitmap) == (missing[0], missing[1], missing[5])))
        ):
            raise ValueError(f"Fusion Pixel is missing required Emergency Font UI glyph U+{cp:04X}")
        w, bitmap = bake_left_bearing(w, h, x, advance, 12, bitmap)
        glyph_hash.update(struct.pack("<IBBBb", cp, w, h, advance, y))
        glyph_hash.update(bitmap)

        # Pack full-width 12x12 glyphs with blank top row and right column into 11x11 bitstream.
        if (
            advance == w == 12
            and y >= 1
            and y + h <= 12
            and not any(v & 0x1F for v in bitmap[1::2])
        ):
            block = blocks.setdefault(cp >> 5, [fixed_count, 0])
            block[1] |= 1 << (cp & 31)
            fixed_count += 1
            for row in range(1, 12):
                value = struct.unpack_from(">H", bitmap, 2 * (row - y))[0] >> 5 if y <= row < y + h else 0
                pending = (pending << 11) | value
                bits += 11
                while bits >= 8:
                    bits -= 8
                    fixed.append(pending >> bits)
                    pending &= (1 << bits) - 1
        else:
            entries.append((cp, len(variable), w, h, advance, y))
            variable.extend(bitmap)

    if bits:
        fixed.append(pending << (8 - bits))
    fixed.extend(b"\0\0")  # safe read-ahead for the last packed row

    count = fixed_count + len(entries)
    if count > 65535 or len(variable) > 65535:
        raise ValueError("Emergency Font exceeds 16-bit index capacity")

    lines = [
        f"// GENERATOR_STAMP: {stamp}",
        "// Generated by tools/gen_builtin_fonts.py. Do not edit.",
        f"constexpr uint16_t kEmergencyGlyphCount = {count}u;",
        f"constexpr uint32_t kEmergencyFontHash = 0x{glyph_hash.hexdigest()[:8]}u;",
        "",
        "static const GlyphEntry kEmergencyVariable[] INKSLIP_PROGMEM = {",
    ]
    for cp, off, w, h, advance, y in entries:
        lines.append(f"    {{0x{cp:X}u, {off}u, {w}u, {h}u, {advance}u, {y}}},")
    lines += ["};", ""] + bitmap_lines("kEmergencyVariableBits", variable)
    lines += ["static const GlyphBlock kEmergencyBlocks[] INKSLIP_PROGMEM = {"]
    for block, (index, mask) in blocks.items():
        lines.append(f"    {{{block}u, {index}u, 0x{mask:08X}u}},")
    lines += ["};", ""] + bitmap_lines("kEmergencyPackedBits", fixed)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    size = len(fixed) + len(variable) + 8 * len(blocks) + 12 * len(entries)
    print(f"[FONT] Emergency Font 12px: {count} glyphs ({fixed_count} packed), {size} B Flash")
    return 0


def generate_system_rfnt(
    repo_root: pathlib.Path, out_path: pathlib.Path, charset: str = "standard"
) -> int:
    """Generate the standalone 12px CJK .rfnt v1 asset for /usr/fonts/fusion12.rfnt."""
    font_path = repo_root / "tools/fonts/fusion-pixel/fusion-pixel-12px-monospaced-zh_hans.ttf"
    if not font_path.is_file():
        raise FileNotFoundError(f"Required Fusion Pixel font missing: {font_path}")

    locales = sorted((repo_root / "locales").glob("*.json"))
    from PIL import Image, ImageDraw, ImageFont

    font = ImageFont.truetype(str(font_path), size=12)
    ascent, _descent = font.getmetrics()
    shift = compute_vertical_shift(font, 12, "mono")
    required = set(collect_ui_chars([], locales))
    cps = set(required)
    if charset == "full":
        # Full Fusion Pixel CJK/BMP/non-BMP Han minus precomposed Hangul syllables and C1 controls.
        cps.update(
            cp
            for cp in fusion_codepoints(font_path)
            if cp >= 0x20 and not (0xAC00 <= cp <= 0xD7A3) and not (0x7F <= cp <= 0x9F)
        )
    else:
        # Standard charset: GB2312 + General Standard Chinese Characters + typography + UI chars.
        cps.update(collect_gb2312_chars())
        cps.update(collect_extra_chars(repo_root / "tools/full_font_extra.txt"))

    missing = render_glyph(font, None, "\uFFFE", "mono", 128, shift, Image, ImageDraw)
    raw_entries = []
    bitmaps = bytearray()
    skipped = 0

    for cp in sorted(cps):
        ch = chr(cp)
        w, h, adv, off_x, off_y, packed = render_glyph(font, None, ch, "mono", 128, shift, Image, ImageDraw)
        if (
            adv not in (6, 12)
            or w > 12
            or h > 12
            or (not ch.isspace() and (not any(packed) or (w, h, packed) == (missing[0], missing[1], missing[5])))
        ):
            if cp in required:
                raise ValueError(f"Fusion Pixel is missing required glyph U+{cp:04X}")
            skipped += 1
            continue
        w, packed = bake_left_bearing(w, h, off_x, adv, 12, packed)
        rel_off = len(bitmaps)
        bitmaps.extend(packed)
        raw_entries.append((cp, rel_off, w, h, adv, off_y))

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
                12,
                14,
                min(255, max(1, ascent)),
                len(raw_entries),
                0,
            )
        )
        for cp, rel_off, w, h, adv, off_y in raw_entries:
            f.write(struct.pack("<IIBBBb", cp, base_offset + rel_off, w, h, adv, off_y))
        f.write(bitmaps)

    total_kb = out_path.stat().st_size / 1024.0
    print(
        f"[FONT] System External Font {out_path.name}: "
        f"{len(raw_entries)} glyphs (skipped {skipped}), {total_kb:.1f} KB"
    )
    return 0


def run_generation(repo_root: pathlib.Path, force: bool = False) -> int:
    return generate_emergency_font(repo_root=repo_root, force=force)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--force", action="store_true", help="Regenerate Emergency Font even when cache matches")
    parser.add_argument(
        "--rfnt-out",
        type=pathlib.Path,
        default=None,
        help="Also generate the standalone full 12px CJK .rfnt asset (e.g., tools/fonts/fusion12.rfnt)",
    )
    parser.add_argument(
        "--rfnt-charset",
        choices=("standard", "full"),
        default="standard",
        help="Charset for --rfnt-out: 'standard' (GB2312 + General Standard Han, ~310 KB) or 'full' (~870 KB)",
    )
    parser.add_argument(
        "--rfnt-only",
        action="store_true",
        help="Skip Emergency Font generation and only generate --rfnt-out",
    )
    args = parser.parse_args()
    repo_root = pathlib.Path(__file__).resolve().parent.parent

    if not args.rfnt_only:
        rc = generate_emergency_font(repo_root, force=args.force)
        if rc != 0:
            return rc

    if args.rfnt_out is not None:
        out_path = args.rfnt_out if args.rfnt_out.is_absolute() else (repo_root / args.rfnt_out)
        return generate_system_rfnt(repo_root, out_path, charset=args.rfnt_charset)
    elif args.rfnt_only:
        return generate_system_rfnt(
            repo_root, repo_root / "tools/fonts/fusion12.rfnt", charset=args.rfnt_charset
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
