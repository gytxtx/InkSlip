#!/usr/bin/env python3
"""
Generate InkSlip built-in PROGMEM font data files:
  1) firmware/lib/gfx/builtin_ui_cjk_font_data.inc   (12px UI ASCII + CJK font)
  2) firmware/lib/gfx/builtin_full_cjk_font_data.inc (16px Full CJK + ASCII font)

Generated .inc files are gitignored and invoked automatically by PlatformIO
via firmware/scripts/gen_fonts_pre.py.

Environment variables:
  INKSLIP_FONT                 Shared TTF/TTC/OTF font path (or "none" to emit empty stubs)
  INKSLIP_FONT_INDEX           Shared face index inside TTC (default: 0)
  INKSLIP_FONT_MODE            Shared mode: "auto" (default), "mono", or "aa" (4x grid-aligned)
  INKSLIP_FONT_THRESHOLD       Shared AA binarization threshold 0..255 (default: 90)
  INKSLIP_FONT_GAMMA           Shared AA stroke gamma (>0, default: 1.0; <1 thickens thin strokes)
  INKSLIP_UI_FONT              Optional 12px UI font override (falls back to INKSLIP_FONT)
  INKSLIP_UI_FONT_INDEX        Optional UI face index override
  INKSLIP_UI_FONT_MODE         Optional UI mode override ("auto" | "mono" | "aa")
  INKSLIP_UI_FONT_THRESHOLD    Optional UI AA threshold override
  INKSLIP_UI_FONT_GAMMA        Optional UI AA gamma override
  INKSLIP_BODY_FONT            Optional 16px body font override (falls back to INKSLIP_FONT)
  INKSLIP_BODY_FONT_INDEX      Optional body face index override
  INKSLIP_BODY_FONT_MODE       Optional body mode override ("auto" | "mono" | "aa")
  INKSLIP_BODY_FONT_THRESHOLD  Optional body AA threshold override
  INKSLIP_BODY_FONT_GAMMA      Optional body AA gamma override
  INKSLIP_FULL_FONT            "0" / "false" / "none" to skip 16px full font (keep 12px UI only)

The default UI uses bundled Fusion Pixel 12px (monospaced, Simplified Chinese).
The body uses the system CJK font (SimSun first on Windows). Matching drop-in fonts
in tools/fonts/ take precedence over these defaults.

Usage:
  python tools/gen_builtin_fonts.py
  python tools/gen_builtin_fonts.py --font C:/Windows/Fonts/simsun.ttc
  python tools/gen_builtin_fonts.py --ui-font C:/Windows/Fonts/simhei.ttf --body-font C:/Windows/Fonts/simsun.ttc
  python tools/gen_builtin_fonts.py --no-full
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import pathlib
import sys

GENERATOR_VERSION = "v5"
AA_OVERSAMPLE = 4

LOCAL_UI_FONT_PATTERNS = (
    "ui.*",
    "*fusion-pixel*12*",
    "*boutique*12*",
    "*ark-pixel*12*",
    "*zpix*",
    "*wqy*zenhei*",
    "*NotoSans*",
)

LOCAL_BODY_FONT_PATTERNS = (
    "body.*",
    "*bitmapsong*",
    "*wenkai*",
    "*NotoSerif*",
    "*wqy*zenhei*",
    "*simsun*",
    "*song*",
)

FONT_FILE_SUFFIXES = {".ttf", ".otf", ".ttc"}

UI_EXTRA_CHARS = (
    "°±晴阴多云雨雪雾霾风雷阵小中大暴转冻冰雹沙尘扬浮微轻度冷热温今明后天昨日时分"
)

CANDIDATE_FONTS = [
    # Windows (embedded crisp 12px/16px bitmaps first)
    "C:/Windows/Fonts/simsun.ttc",
    "C:/Windows/Fonts/simhei.ttf",
    "C:/Windows/Fonts/msyh.ttc",
    "C:/Windows/Fonts/NotoSerifSC-VF.ttf",
    "C:/Windows/Fonts/NotoSansSC-VF.ttf",
    # Linux (WenQuanYi Zen Hei has embedded 12px/16px WenQuanYi bitmap song strokes)
    "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
    "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
    "/usr/share/fonts/opentype/noto/NotoSerifCJK-Regular.ttc",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/arphic/uming.ttc",
    # macOS
    "/Library/Fonts/Songti.ttc",
    "/System/Library/Fonts/Supplemental/Songti.ttc",
    "/System/Library/Fonts/STHeiti Light.ttc",
    "/System/Library/Fonts/PingFang.ttc",
]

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


def fnv1a_32(data: bytes) -> int:
    h = 2166136261
    for b in data:
        h ^= b
        h = (h * 16777619) & 0xFFFFFFFF
    return h


def resolve_font_path(
    role_cli: str | None,
    role_env: str,
    shared_cli: str | None,
    shared_env: str = "INKSLIP_FONT",
    candidates: list[str] | None = None,
) -> tuple[pathlib.Path | None, bool]:
    """Return (resolved_path, explicitly_disabled) with precedence: role CLI > shared CLI > role env > shared env."""
    raw = ""
    if role_cli is not None and role_cli.strip():
        raw = role_cli.strip()
    elif shared_cli is not None and shared_cli.strip():
        raw = shared_cli.strip()
    elif os.environ.get(role_env, "").strip():
        raw = os.environ.get(role_env, "").strip()
    elif os.environ.get(shared_env, "").strip():
        raw = os.environ.get(shared_env, "").strip()

    if raw:
        if raw.lower() in ("none", "off", "0", "false"):
            return None, True
        p = pathlib.Path(raw)
        if p.is_file():
            return p, False
        print(f"[FONT] WARNING: Configured font not found: {raw}", file=sys.stderr)
        return None, False

    for cand in (candidates if candidates is not None else CANDIDATE_FONTS):
        p = pathlib.Path(cand)
        if p.is_file():
            return p, False
    return None, False


def resolve_int_option(
    role_cli: int | None,
    role_env: str,
    shared_cli: int | None,
    shared_env: str,
    default: int,
) -> int:
    if role_cli is not None:
        return role_cli
    if shared_cli is not None:
        return shared_cli
    val = os.environ.get(role_env, "").strip()
    if val:
        return int(val)
    val = os.environ.get(shared_env, "").strip()
    if val:
        return int(val)
    return default


def discover_local_fonts(repo_root: pathlib.Path, role: str) -> list[str]:
    """Return matching drop-in open-source font paths inside tools/fonts/."""
    fonts_dir = repo_root / "tools" / "fonts"
    if not fonts_dir.is_dir():
        return []
    patterns = LOCAL_UI_FONT_PATTERNS if role == "ui" else LOCAL_BODY_FONT_PATTERNS
    found: list[str] = []
    seen: set[pathlib.Path] = set()
    for pat in patterns:
        for p in sorted(fonts_dir.glob(pat)):
            if p.is_file() and p.suffix.lower() in FONT_FILE_SUFFIXES and p not in seen:
                seen.add(p)
                found.append(str(p))
    return found


def resolve_float_option(
    role_cli: float | None,
    role_env: str,
    shared_cli: float | None,
    shared_env: str,
    default: float,
) -> float:
    if role_cli is not None:
        return role_cli
    if shared_cli is not None:
        return shared_cli
    val = os.environ.get(role_env, "").strip()
    if val:
        return float(val)
    val = os.environ.get(shared_env, "").strip()
    if val:
        return float(val)
    return default


def resolve_str_option(
    role_cli: str | None,
    role_env: str,
    shared_cli: str | None,
    shared_env: str,
    default: str,
) -> str:
    if role_cli is not None and role_cli.strip():
        return role_cli.strip()
    if shared_cli is not None and shared_cli.strip():
        return shared_cli.strip()
    val = os.environ.get(role_env, "").strip()
    if val:
        return val
    val = os.environ.get(shared_env, "").strip()
    if val:
        return val
    return default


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


def env_bool_enabled(name: str, default: bool = True) -> bool:
    val = os.environ.get(name)
    if val is None or val.strip() == "":
        return default
    return val.strip().lower() not in ("0", "false", "no", "off", "none")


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


def compute_stamp(
    role: str,
    font_path: pathlib.Path | None,
    explicitly_disabled: bool,
    face_index: int,
    mode: str,
    threshold: int,
    gamma: float,
    enabled: bool,
    input_files: list[pathlib.Path],
) -> str:
    h = hashlib.sha256()
    h.update(f"ver={GENERATOR_VERSION};role={role}\n".encode())
    h.update(f"disabled={explicitly_disabled};enabled={enabled}\n".encode())
    h.update(f"index={face_index};mode={mode};thr={threshold};gamma={gamma:.4f}\n".encode())
    if font_path is not None and font_path.is_file():
        st = font_path.stat()
        h.update(f"font={font_path.resolve()};sz={st.st_size};mt={st.st_mtime_ns}\n".encode())
    else:
        h.update(b"font=NONE\n")
    for p in input_files:
        if p.is_file():
            h.update(p.name.encode("utf-8"))
            h.update(p.read_bytes())
    return h.hexdigest()[:32]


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


def write_ui_stub(out_path: pathlib.Path, stamp: str, reason: str) -> None:
    code = f"""// GENERATOR_STAMP: {stamp}
// Auto-generated by tools/gen_builtin_fonts.py (stub: {reason})
// Do not edit by hand; this file is gitignored.

constexpr uint16_t kUiGlyphCount = 0u;
static const UiGlyphEntry kUiGlyphs[1] UI_FONT_PROGMEM = {{{{0u, 0u, 0u, 0u, 0u, 0}}}};
static const uint8_t kUiBitmaps[1] UI_FONT_PROGMEM = {{0x00}};
"""
    out_path.write_text(code, encoding="utf-8")


def write_full_stub(out_path: pathlib.Path, stamp: str, reason: str) -> None:
    code = f"""// GENERATOR_STAMP: {stamp}
// Auto-generated by tools/gen_builtin_fonts.py (stub: {reason})
// Do not edit by hand; this file is gitignored.

constexpr uint16_t kFullPropCount = 0u;
constexpr uint16_t kFullFixedCount = 0u;
constexpr uint32_t kFullDataHash = 0u;
constexpr uint32_t kFullStorageBytes = 0u;
static const FullPropEntry kFullPropEntries[1] FULL_FONT_PROGMEM = {{{{0u, 0u, 0u, 0u, 0u, 0}}}};
static const uint8_t kFullPropBitmaps[1] FULL_FONT_PROGMEM = {{0x00}};
static const uint16_t kFullFixedCps[1] FULL_FONT_PROGMEM = {{0u}};
static const uint8_t kFullFixedBitmaps[1][32] FULL_FONT_PROGMEM = {{{{0x00}}}};
"""
    out_path.write_text(code, encoding="utf-8")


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
    else:
        os_n = AA_OVERSAMPLE
        bbox_hi = font_aa.getbbox(ch, mode="L")
        if bbox_hi is None:
            return 0, 0, adv, 0, 0, b""
        x0, y0, x1, y1 = bbox_hi
        if x1 <= x0 or y1 <= y0:
            return 0, 0, adv, 0, 0, b""
        # Snap supersampled bounds to the output pixel grid so 4x4 BOX downsampling has zero phase blur.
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


def blit_into_16x16(gw: int, gh: int, off_x: int, off_y: int, packed: bytes) -> bytes:
    """Place a tight 1-bit glyph bitmap into a fixed 16x16 (32-byte) cell."""
    out = bytearray(32)
    row_bytes = (gw + 7) // 8
    dx = max(0, min(16 - gw, off_x))
    dy = max(0, min(16 - gh, off_y))
    for sy in range(gh):
        ty = dy + sy
        if ty < 0 or ty >= 16:
            continue
        src_row = sy * row_bytes
        dst_row = ty * 2
        for sx in range(gw):
            if packed[src_row + (sx >> 3)] & (0x80 >> (sx & 7)):
                tx = dx + sx
                if 0 <= tx < 16:
                    out[dst_row + (tx >> 3)] |= (0x80 >> (tx & 7))
    return bytes(out)


def generate_ui_data(
    font_path: pathlib.Path,
    face_index: int,
    mode: str,
    threshold: int,
    gamma: float,
    ui_cps: list[int],
    out_path: pathlib.Path,
    stamp: str,
    Image,
    ImageDraw,
    ImageFont,
) -> tuple[int, int]:
    size = 12
    font = ImageFont.truetype(str(font_path), size=size, index=face_index)
    font_aa = ImageFont.truetype(str(font_path), size=size * AA_OVERSAMPLE, index=face_index) if mode == "aa" else None
    gamma_lut = build_gamma_lut(gamma) if mode == "aa" else None
    v_shift = compute_vertical_shift(font, size, mode)

    notdef_sig = None
    try:
        nd = render_glyph(font, font_aa, "\uFFFE", mode, threshold, v_shift, Image, ImageDraw, gamma_lut)
        if nd[0] > 0 and nd[1] > 0 and nd[5]:
            notdef_sig = (nd[0], nd[1], nd[5])
    except Exception:
        notdef_sig = None

    entries = []
    bitmaps = bytearray()
    for cp in ui_cps:
        gw, gh, adv, off_x, off_y, packed = render_glyph(
            font, font_aa, chr(cp), mode, threshold, v_shift, Image, ImageDraw, gamma_lut
        )
        if (
            notdef_sig is not None
            and cp >= 0x80
            and cp not in (0x25A1, 0x3000)
            and (gw, gh, packed) == notdef_sig
        ):
            continue
        gw, packed = bake_left_bearing(gw, gh, off_x, adv, size, packed)
        bmp_off = len(bitmaps)
        if bmp_off > 0xFFFF:
            raise ValueError(f"12px UI bitmap pool exceeded uint16_t offset limit ({bmp_off} > 65535)")
        bitmaps.extend(packed)
        entries.append((cp, bmp_off, gw, gh, adv, off_y))

    lines = [
        f"// GENERATOR_STAMP: {stamp}",
        f"// Auto-generated by tools/gen_builtin_fonts.py from {font_path.name} (12px UI, mode={mode})",
        "// Do not edit by hand; this file is gitignored.",
        "",
        f"constexpr uint16_t kUiGlyphCount = {len(entries)}u;",
        "",
        f"static const UiGlyphEntry kUiGlyphs[{max(1, len(entries))}] UI_FONT_PROGMEM = {{",
    ]
    if entries:
        for cp, bmp_off, gw, gh, adv, off_y in entries:
            lines.append(f"    {{0x{cp:04X}u, {bmp_off}u, {gw}u, {gh}u, {adv}u, {off_y}}},")
    else:
        lines.append("    {0u, 0u, 0u, 0u, 0u, 0},")
    lines.append("};")
    lines.append("")
    lines.append(f"static const uint8_t kUiBitmaps[{max(1, len(bitmaps))}] UI_FONT_PROGMEM = {{")
    if bitmaps:
        for i in range(0, len(bitmaps), 16):
            chunk = ", ".join(f"0x{b:02X}" for b in bitmaps[i:i + 16])
            lines.append(f"    {chunk},")
    else:
        lines.append("    0x00,")
    lines.append("};")
    lines.append("")

    out_path.write_text("\n".join(lines), encoding="utf-8")
    total_bytes = len(entries) * 8 + len(bitmaps)
    return len(entries), total_bytes


def generate_full_data(
    font_path: pathlib.Path,
    face_index: int,
    mode: str,
    threshold: int,
    gamma: float,
    full_cps: list[int],
    out_path: pathlib.Path,
    stamp: str,
    Image,
    ImageDraw,
    ImageFont,
) -> tuple[int, int, int]:
    size = 16
    font = ImageFont.truetype(str(font_path), size=size, index=face_index)
    font_aa = ImageFont.truetype(str(font_path), size=size * AA_OVERSAMPLE, index=face_index) if mode == "aa" else None
    gamma_lut = build_gamma_lut(gamma) if mode == "aa" else None
    v_shift = compute_vertical_shift(font, size, mode)

    # Probe .notdef signature so missing glyphs in the source font are skipped rather than stored as tofu.
    notdef_sig = None
    try:
        nd = render_glyph(font, font_aa, "\uFFFE", mode, threshold, v_shift, Image, ImageDraw, gamma_lut)
        if nd[0] > 0 and nd[1] > 0 and nd[5]:
            notdef_sig = (nd[0], nd[1], nd[5])
    except Exception:
        notdef_sig = None

    prop_entries = []
    prop_bitmaps = bytearray()
    fixed_cps = []
    fixed_bitmaps = []
    skipped = 0

    for cp in full_cps:
        ch = chr(cp)
        gw, gh, adv, off_x, off_y, packed = render_glyph(
            font, font_aa, ch, mode, threshold, v_shift, Image, ImageDraw, gamma_lut
        )
        # Skip .notdef glyphs for non-ASCII, non-whitespace characters (preserve U+25A1 '□' and U+3000 ideographic space)
        if (
            notdef_sig is not None
            and cp >= 0x80
            and cp not in (0x25A1, 0x3000)
            and (gw, gh, packed) == notdef_sig
        ):
            skipped += 1
            continue

        # Route full-width 16px glyphs (adv == 16, fits in 16x16 cell) to compact fixed-cell table (34 B/glyph).
        if cp >= 0x80 and adv == 16 and gw <= 16 and gh <= 16 and off_y >= -2 and (off_y + gh) <= 18:
            cell = blit_into_16x16(gw, gh, off_x, off_y, packed) if (gw > 0 and gh > 0) else bytes(32)
            fixed_cps.append(cp)
            fixed_bitmaps.append(cell)
        else:
            gw, packed = bake_left_bearing(gw, gh, off_x, adv, size, packed)
            bmp_off = len(prop_bitmaps)
            prop_bitmaps.extend(packed)
            prop_entries.append((cp, bmp_off, gw, gh, adv, off_y))

    hasher = bytearray()
    hasher.extend(f"16:{len(prop_entries)}:{len(fixed_cps)}:{font_path.name}".encode("utf-8"))
    for cp in fixed_cps[:64]:
        hasher.extend(cp.to_bytes(2, "little"))
    if fixed_bitmaps:
        hasher.extend(fixed_bitmaps[0])
        hasher.extend(fixed_bitmaps[-1])
    data_hash = fnv1a_32(bytes(hasher)) or 1

    storage_bytes = (
        len(prop_entries) * 10
        + len(prop_bitmaps)
        + len(fixed_cps) * 2
        + len(fixed_bitmaps) * 32
    )

    lines = [
        f"// GENERATOR_STAMP: {stamp}",
        f"// Auto-generated by tools/gen_builtin_fonts.py from {font_path.name} (16px Full, mode={mode}, skipped={skipped})",
        "// Do not edit by hand; this file is gitignored.",
        "",
        f"constexpr uint16_t kFullPropCount = {len(prop_entries)}u;",
        f"constexpr uint16_t kFullFixedCount = {len(fixed_cps)}u;",
        f"constexpr uint32_t kFullDataHash = 0x{data_hash:08X}u;",
        f"constexpr uint32_t kFullStorageBytes = {storage_bytes}u;",
        "",
        f"static const FullPropEntry kFullPropEntries[{max(1, len(prop_entries))}] FULL_FONT_PROGMEM = {{",
    ]
    if prop_entries:
        for cp, bmp_off, gw, gh, adv, off_y in prop_entries:
            lines.append(f"    {{0x{cp:04X}u, {bmp_off}u, {gw}u, {gh}u, {adv}u, {off_y}}},")
    else:
        lines.append("    {0u, 0u, 0u, 0u, 0u, 0},")
    lines.append("};")
    lines.append("")
    lines.append(f"static const uint8_t kFullPropBitmaps[{max(1, len(prop_bitmaps))}] FULL_FONT_PROGMEM = {{")
    if prop_bitmaps:
        for i in range(0, len(prop_bitmaps), 16):
            chunk = ", ".join(f"0x{b:02X}" for b in prop_bitmaps[i:i + 16])
            lines.append(f"    {chunk},")
    else:
        lines.append("    0x00,")
    lines.append("};")
    lines.append("")
    lines.append(f"static const uint16_t kFullFixedCps[{max(1, len(fixed_cps))}] FULL_FONT_PROGMEM = {{")
    if fixed_cps:
        for i in range(0, len(fixed_cps), 12):
            chunk = ", ".join(f"0x{cp:04X}u" for cp in fixed_cps[i:i + 12])
            lines.append(f"    {chunk},")
    else:
        lines.append("    0u,")
    lines.append("};")
    lines.append("")
    lines.append(f"static const uint8_t kFullFixedBitmaps[{max(1, len(fixed_bitmaps))}][32] FULL_FONT_PROGMEM = {{")
    if fixed_bitmaps:
        for cell in fixed_bitmaps:
            chunk = ",".join(f"0x{b:02X}" for b in cell)
            lines.append(f"    {{{chunk}}},")
    else:
        lines.append("    {0x00},")
    lines.append("};")
    lines.append("")

    out_path.write_text("\n".join(lines), encoding="utf-8")
    return len(prop_entries) + len(fixed_cps), storage_bytes, skipped


def run_generation(
    repo_root: pathlib.Path,
    cli_font: str | None = None,
    cli_index: int | None = None,
    cli_mode: str | None = None,
    cli_threshold: int | None = None,
    cli_gamma: float | None = None,
    cli_ui_font: str | None = None,
    cli_ui_index: int | None = None,
    cli_ui_mode: str | None = None,
    cli_ui_threshold: int | None = None,
    cli_ui_gamma: float | None = None,
    cli_body_font: str | None = None,
    cli_body_index: int | None = None,
    cli_body_mode: str | None = None,
    cli_body_threshold: int | None = None,
    cli_body_gamma: float | None = None,
    cli_no_full: bool = False,
    force: bool = False,
) -> int:
    locales_dir = repo_root / "locales"
    locale_files = sorted(locales_dir.glob("*.json")) if locales_dir.is_dir() else []
    ui_sources = [] if locale_files else [
        repo_root / "firmware" / "lib" / "ui" / "i18n.cpp",
        repo_root / "firmware" / "lib" / "services" / "lunar_calendar.cpp",
    ]
    extra_file = repo_root / "tools" / "full_font_extra.txt"
    gfx_dir = repo_root / "firmware" / "lib" / "gfx"
    ui_out = gfx_dir / "builtin_ui_cjk_font_data.inc"
    full_out = gfx_dir / "builtin_full_cjk_font_data.inc"

    bundled_ui = repo_root / "tools/fonts/fusion-pixel/fusion-pixel-12px-monospaced-zh_hans.ttf"
    ui_candidates = [*discover_local_fonts(repo_root, "ui"), str(bundled_ui), *CANDIDATE_FONTS]
    body_candidates = [*discover_local_fonts(repo_root, "body"), *CANDIDATE_FONTS]

    ui_font_path, ui_disabled = resolve_font_path(
        cli_ui_font, "INKSLIP_UI_FONT", cli_font, candidates=ui_candidates
    )
    ui_index = resolve_int_option(cli_ui_index, "INKSLIP_UI_FONT_INDEX", cli_index, "INKSLIP_FONT_INDEX", 0)
    ui_raw_mode = resolve_str_option(cli_ui_mode, "INKSLIP_UI_FONT_MODE", cli_mode, "INKSLIP_FONT_MODE", "auto")
    ui_mode = resolve_mode(ui_raw_mode, ui_font_path)
    ui_threshold = resolve_int_option(
        cli_ui_threshold, "INKSLIP_UI_FONT_THRESHOLD", cli_threshold, "INKSLIP_FONT_THRESHOLD", 90
    )
    ui_gamma = resolve_float_option(
        cli_ui_gamma, "INKSLIP_UI_FONT_GAMMA", cli_gamma, "INKSLIP_FONT_GAMMA", 1.0
    )

    body_font_path, body_disabled = resolve_font_path(
        cli_body_font, "INKSLIP_BODY_FONT", cli_font, candidates=body_candidates
    )
    body_index = resolve_int_option(cli_body_index, "INKSLIP_BODY_FONT_INDEX", cli_index, "INKSLIP_FONT_INDEX", 0)
    body_raw_mode = resolve_str_option(cli_body_mode, "INKSLIP_BODY_FONT_MODE", cli_mode, "INKSLIP_FONT_MODE", "auto")
    body_mode = resolve_mode(body_raw_mode, body_font_path)
    body_threshold = resolve_int_option(
        cli_body_threshold, "INKSLIP_BODY_FONT_THRESHOLD", cli_threshold, "INKSLIP_FONT_THRESHOLD", 90
    )
    body_gamma = resolve_float_option(
        cli_body_gamma, "INKSLIP_BODY_FONT_GAMMA", cli_gamma, "INKSLIP_FONT_GAMMA", 1.0
    )
    enable_full = (not cli_no_full) and env_bool_enabled("INKSLIP_FULL_FONT", True)

    ui_stamp = compute_stamp(
        "ui", ui_font_path, ui_disabled, ui_index, ui_mode, ui_threshold, ui_gamma, True,
        [*locale_files, *ui_sources],
    )
    full_stamp = compute_stamp(
        "body", body_font_path, body_disabled, body_index, body_mode, body_threshold, body_gamma, enable_full,
        [extra_file],
    )

    need_ui = force or read_existing_stamp(ui_out) != ui_stamp
    need_full = force or read_existing_stamp(full_out) != full_stamp
    if not need_ui and not need_full:
        print(f"[FONT] Built-in font data up to date (ui={ui_stamp[:8]}, body={full_stamp[:8]})")
        return 0

    gfx_dir.mkdir(parents=True, exist_ok=True)

    pil_modules = None
    pil_missing = False

    def load_pil():
        nonlocal pil_modules, pil_missing
        if pil_modules is not None:
            return pil_modules
        if pil_missing:
            return None
        try:
            from PIL import Image, ImageDraw, ImageFont
            pil_modules = (Image, ImageDraw, ImageFont)
            return pil_modules
        except ImportError:
            pil_missing = True
            print(
                "[FONT] WARNING: Python Pillow (PIL) is not installed; generating empty built-in CJK stubs.\n"
                "       Run `pip install pillow` to enable built-in 12px UI and 16px full CJK fonts.",
                file=sys.stderr,
            )
            return None

    if need_ui:
        if ui_disabled:
            print("[FONT] WARNING: UI font disabled -> generating empty 12px UI stub.")
            write_ui_stub(ui_out, ui_stamp, "disabled")
        elif ui_font_path is None:
            print(
                "[FONT] WARNING: No system CJK font found for 12px UI; generating empty stub.\n"
                "       Set INKSLIP_UI_FONT=/path/to/font.ttc (or INKSLIP_FONT) for Chinese UI.",
                file=sys.stderr,
            )
            write_ui_stub(ui_out, ui_stamp, "no font found")
        else:
            pil = load_pil()
            if pil is None:
                write_ui_stub(ui_out, ui_stamp, "pillow missing")
            else:
                Image, ImageDraw, ImageFont = pil
                ui_cps = collect_ui_chars(ui_sources, locale_files)
                ui_count, ui_bytes = generate_ui_data(
                    ui_font_path, ui_index, ui_mode, ui_threshold, ui_gamma, ui_cps, ui_out, ui_stamp,
                    Image, ImageDraw, ImageFont,
                )
                print(
                    f"[FONT] Generated 12px UI font: {ui_count} glyphs (ASCII+CJK), "
                    f"{ui_bytes} B Flash ({ui_font_path.name}, mode={ui_mode})"
                )

    if need_full:
        if not enable_full:
            write_full_stub(full_out, full_stamp, "INKSLIP_FULL_FONT=0")
            print("[FONT] Skipped 16px Full CJK font (INKSLIP_FULL_FONT=0); 12px UI font active.")
        elif body_disabled:
            print("[FONT] WARNING: Body font disabled -> generating empty 16px full stub.")
            write_full_stub(full_out, full_stamp, "disabled")
        elif body_font_path is None:
            print(
                "[FONT] WARNING: No system CJK font found for 16px body; generating empty stub.\n"
                "       Set INKSLIP_BODY_FONT=/path/to/font.ttc (or INKSLIP_FONT) for built-in reading font.",
                file=sys.stderr,
            )
            write_full_stub(full_out, full_stamp, "no font found")
        else:
            pil = load_pil()
            if pil is None:
                write_full_stub(full_out, full_stamp, "pillow missing")
            else:
                Image, ImageDraw, ImageFont = pil
                full_cps = sorted(set(range(0x20, 0x7F)) | collect_gb2312_chars() | collect_extra_chars(extra_file))
                full_count, full_bytes, skipped = generate_full_data(
                    body_font_path, body_index, body_mode, body_threshold, body_gamma, full_cps, full_out, full_stamp,
                    Image, ImageDraw, ImageFont,
                )
                print(
                    f"[FONT] Generated 16px Full CJK font: {full_count} glyphs ({skipped} missing skipped), "
                    f"{full_bytes} B Flash ({body_font_path.name}, mode={body_mode})"
                )

    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate InkSlip built-in PROGMEM CJK font data.")
    parser.add_argument("--font", default=None, help="Shared TTF/TTC/OTF font path (or 'none' for empty stubs)")
    parser.add_argument("--index", type=int, default=None, help="Shared face index inside TTC")
    parser.add_argument("--mode", choices=["auto", "mono", "aa"], default=None)
    parser.add_argument("--threshold", type=int, default=None, help="Shared AA binarization threshold (0..255)")
    parser.add_argument("--gamma", type=float, default=None, help="Shared AA stroke gamma (>0, default 1.0)")
    parser.add_argument("--ui-font", default=None, help="Override 12px UI font path (or 'none')")
    parser.add_argument("--ui-index", type=int, default=None, help="Override 12px UI face index inside TTC")
    parser.add_argument("--ui-mode", choices=["auto", "mono", "aa"], default=None)
    parser.add_argument("--ui-threshold", type=int, default=None, help="Override 12px UI AA threshold (0..255)")
    parser.add_argument("--ui-gamma", type=float, default=None, help="Override 12px UI AA stroke gamma")
    parser.add_argument("--body-font", default=None, help="Override 16px body font path (or 'none')")
    parser.add_argument("--body-index", type=int, default=None, help="Override 16px body face index inside TTC")
    parser.add_argument("--body-mode", choices=["auto", "mono", "aa"], default=None)
    parser.add_argument("--body-threshold", type=int, default=None, help="Override 16px body AA threshold (0..255)")
    parser.add_argument("--body-gamma", type=float, default=None, help="Override 16px body AA stroke gamma")
    parser.add_argument("--no-full", action="store_true", help="Skip 16px full font (generate 12px UI only)")
    parser.add_argument("--force", action="store_true", help="Force regeneration ignoring cache stamp")
    args = parser.parse_args()

    repo_root = pathlib.Path(__file__).resolve().parent.parent
    return run_generation(
        repo_root=repo_root,
        cli_font=args.font,
        cli_index=args.index,
        cli_mode=args.mode,
        cli_threshold=args.threshold,
        cli_gamma=args.gamma,
        cli_ui_font=args.ui_font,
        cli_ui_index=args.ui_index,
        cli_ui_mode=args.ui_mode,
        cli_ui_threshold=args.ui_threshold,
        cli_ui_gamma=args.ui_gamma,
        cli_body_font=args.body_font,
        cli_body_index=args.body_index,
        cli_body_mode=args.body_mode,
        cli_body_threshold=args.body_threshold,
        cli_body_gamma=args.body_gamma,
        cli_no_full=args.no_full,
        force=args.force,
    )


if __name__ == "__main__":
    sys.exit(main())
