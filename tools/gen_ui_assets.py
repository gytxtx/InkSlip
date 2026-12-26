#!/usr/bin/env python3
"""
Generate 1-bit monochrome PROGMEM UI assets for InkSlip:
  1. firmware/lib/gfx/icons.{h,cpp}            — Official Lucide SVG icons (24x24, 20x20, 16x16, 12x12)
  2. firmware/lib/gfx/display_numerals.{h,cpp} — Modern bold sans numerals (46px & 24px)

Usage:
    python tools/gen_ui_assets.py
    python tools/gen_ui_assets.py --preview out/icons_preview.png
    python tools/gen_ui_assets.py --icons-only --preview out/icons_preview.png
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import math
import pathlib
import re
from typing import Dict, List, Optional, Sequence, Tuple

from PIL import Image, ImageDraw, ImageFont


# ---------------------------------------------------------------------------
# Minimal SVG path parser (M/L/H/V/C/S/Q/A/Z, absolute & relative) for Lucide
# ---------------------------------------------------------------------------

TOKEN_RE = re.compile(r"[A-Za-z]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")


def sample_cubic(p0, p1, p2, p3, steps=28):
    pts = []
    for i in range(1, steps + 1):
        t = i / steps
        mt = 1.0 - t
        x = mt**3 * p0[0] + 3 * mt**2 * t * p1[0] + 3 * mt * t**2 * p2[0] + t**3 * p3[0]
        y = mt**3 * p0[1] + 3 * mt**2 * t * p1[1] + 3 * mt * t**2 * p2[1] + t**3 * p3[1]
        pts.append((x, y))
    return pts


def sample_quad(p0, p1, p2, steps=20):
    pts = []
    for i in range(1, steps + 1):
        t = i / steps
        mt = 1.0 - t
        x = mt**2 * p0[0] + 2 * mt * t * p1[0] + t**2 * p2[0]
        y = mt**2 * p0[1] + 2 * mt * t * p1[1] + t**2 * p2[1]
        pts.append((x, y))
    return pts


def sample_arc(p0, rx, ry, x_rot_deg, large_arc, sweep, p1, steps=28):
    x1, y1 = p0
    x2, y2 = p1
    if abs(x1 - x2) < 1e-6 and abs(y1 - y2) < 1e-6:
        return []
    rx, ry = abs(rx), abs(ry)
    if rx < 1e-6 or ry < 1e-6:
        return [p1]

    phi = math.radians(x_rot_deg % 360.0)
    cphi, sphi = math.cos(phi), math.sin(phi)
    dx2, dy2 = (x1 - x2) / 2.0, (y1 - y2) / 2.0
    x1p = cphi * dx2 + sphi * dy2
    y1p = -sphi * dx2 + cphi * dy2

    lam = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry)
    if lam > 1.0:
        s = math.sqrt(lam)
        rx *= s
        ry *= s

    num = max(0.0, rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p)
    den = rx * rx * y1p * y1p + ry * ry * x1p * x1p
    coef = math.sqrt(num / den) if den > 1e-12 else 0.0
    if large_arc == sweep:
        coef = -coef
    cxp = coef * (rx * y1p / ry)
    cyp = coef * (-ry * x1p / rx)

    cx = cphi * cxp - sphi * cyp + (x1 + x2) / 2.0
    cy = sphi * cxp + cphi * cyp + (y1 + y2) / 2.0

    def vec_angle(ux, uy, vx, vy):
        dot = ux * vx + uy * vy
        mag = math.hypot(ux, uy) * math.hypot(vx, vy)
        c = max(-1.0, min(1.0, dot / mag)) if mag > 1e-12 else 1.0
        ang = math.acos(c)
        return -ang if (ux * vy - uy * vx) < 0 else ang

    ux, uy = (x1p - cxp) / rx, (y1p - cyp) / ry
    vx, vy = (-x1p - cxp) / rx, (-y1p - cyp) / ry
    theta1 = vec_angle(1.0, 0.0, ux, uy)
    dtheta = vec_angle(ux, uy, vx, vy)
    if not sweep and dtheta > 0:
        dtheta -= 2.0 * math.pi
    elif sweep and dtheta < 0:
        dtheta += 2.0 * math.pi

    pts = []
    for i in range(1, steps + 1):
        t = theta1 + dtheta * (i / steps)
        ct, st = math.cos(t), math.sin(t)
        x = cphi * (rx * ct) - sphi * (ry * st) + cx
        y = sphi * (rx * ct) + cphi * (ry * st) + cy
        pts.append((x, y))
    return pts


def parse_svg_path(d: str) -> List[List[Tuple[float, float]]]:
    tokens = TOKEN_RE.findall(d)
    polylines: List[List[Tuple[float, float]]] = []
    cur_poly: List[Tuple[float, float]] = []
    idx = 0
    cmd = ""
    cx, cy = 0.0, 0.0
    sx, sy = 0.0, 0.0
    prev_ctrl = None
    prev_cmd = ""

    def next_f() -> float:
        nonlocal idx
        val = float(tokens[idx])
        idx += 1
        return val

    while idx < len(tokens):
        if tokens[idx].isalpha():
            cmd = tokens[idx]
            idx += 1
        elif not cmd:
            break

        rel = cmd.islower()
        uc = cmd.upper()

        if uc == "M":
            x, y = next_f(), next_f()
            if rel:
                x += cx
                y += cy
            if cur_poly:
                polylines.append(cur_poly)
            cur_poly = [(x, y)]
            cx, cy = x, y
            sx, sy = x, y
            prev_ctrl = None
            prev_cmd = uc
            cmd = "l" if rel else "L"
        elif uc == "L":
            x, y = next_f(), next_f()
            if rel:
                x += cx
                y += cy
            cur_poly.append((x, y))
            cx, cy = x, y
            prev_ctrl = None
            prev_cmd = uc
        elif uc == "H":
            x = next_f()
            if rel:
                x += cx
            cur_poly.append((x, cy))
            cx = x
            prev_ctrl = None
            prev_cmd = uc
        elif uc == "V":
            y = next_f()
            if rel:
                y += cy
            cur_poly.append((cx, y))
            cy = y
            prev_ctrl = None
            prev_cmd = uc
        elif uc == "C":
            x1, y1 = next_f(), next_f()
            x2, y2 = next_f(), next_f()
            x, y = next_f(), next_f()
            if rel:
                x1 += cx; y1 += cy
                x2 += cx; y2 += cy
                x += cx; y += cy
            cur_poly.extend(sample_cubic((cx, cy), (x1, y1), (x2, y2), (x, y)))
            prev_ctrl = (x2, y2)
            cx, cy = x, y
            prev_cmd = uc
        elif uc == "S":
            x2, y2 = next_f(), next_f()
            x, y = next_f(), next_f()
            if rel:
                x2 += cx; y2 += cy
                x += cx; y += cy
            if prev_cmd in ("C", "S") and prev_ctrl is not None:
                x1 = 2 * cx - prev_ctrl[0]
                y1 = 2 * cy - prev_ctrl[1]
            else:
                x1, y1 = cx, cy
            cur_poly.extend(sample_cubic((cx, cy), (x1, y1), (x2, y2), (x, y)))
            prev_ctrl = (x2, y2)
            cx, cy = x, y
            prev_cmd = uc
        elif uc == "Q":
            x1, y1 = next_f(), next_f()
            x, y = next_f(), next_f()
            if rel:
                x1 += cx; y1 += cy
                x += cx; y += cy
            cur_poly.extend(sample_quad((cx, cy), (x1, y1), (x, y)))
            prev_ctrl = (x1, y1)
            cx, cy = x, y
            prev_cmd = uc
        elif uc == "A":
            rx, ry = next_f(), next_f()
            xrot = next_f()
            large = int(round(next_f())) != 0
            sweep = int(round(next_f())) != 0
            x, y = next_f(), next_f()
            if rel:
                x += cx; y += cy
            cur_poly.extend(sample_arc((cx, cy), rx, ry, xrot, large, sweep, (x, y)))
            cx, cy = x, y
            prev_ctrl = None
            prev_cmd = uc
        elif uc == "Z":
            if cur_poly:
                cur_poly.append((sx, sy))
                polylines.append(cur_poly)
                cur_poly = []
            cx, cy = sx, sy
            prev_ctrl = None
            prev_cmd = uc
        else:
            break

    if cur_poly:
        polylines.append(cur_poly)
    return polylines


def load_lucide_nodes(icon_name: str, icons_dir: pathlib.Path) -> List[Tuple[str, Dict[str, str]]]:
    src = (icons_dir / f"{icon_name}.mjs").read_text(encoding="utf-8")
    m = re.search(r"node:\s*(\[[\s\S]*?\])\s*(?:,\s*aliases|\};)", src)
    if not m:
        raise RuntimeError(f"Could not parse Lucide node list in {icon_name}.mjs")
    raw = m.group(1)
    nodes: List[Tuple[str, Dict[str, str]]] = []
    for tag, body in re.findall(r'\[\s*"(\w+)"\s*,\s*\{([\s\S]*?)\}\s*\]', raw):
        attrs: Dict[str, str] = {}
        for k, v in re.findall(r'(\w+)\s*:\s*"([^"]*)"', body):
            if k != "key":
                attrs[k] = v
        nodes.append((tag, attrs))
    return nodes


def _parse_points(points_str: str) -> List[Tuple[float, float]]:
    nums = [float(t) for t in re.findall(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?", points_str)]
    return [(nums[i], nums[i + 1]) for i in range(0, len(nums) - 1, 2)]


def _rounded_rect_poly(x: float, y: float, w: float, h: float, rx: float, ry: float) -> List[Tuple[float, float]]:
    rx = max(0.0, min(rx, w / 2.0))
    ry = max(0.0, min(ry, h / 2.0))
    if rx < 1e-4 and ry < 1e-4:
        return [(x, y), (x + w, y), (x + w, y + h), (x, y + h), (x, y)]
    pts: List[Tuple[float, float]] = [(x + rx, y), (x + w - rx, y)]
    pts.extend(sample_arc((x + w - rx, y), rx, ry, 0.0, False, True, (x + w, y + ry), steps=10))
    pts.append((x + w, y + h - ry))
    pts.extend(sample_arc((x + w, y + h - ry), rx, ry, 0.0, False, True, (x + w - rx, y + h), steps=10))
    pts.append((x + rx, y + h))
    pts.extend(sample_arc((x + rx, y + h), rx, ry, 0.0, False, True, (x, y + h - ry), steps=10))
    pts.append((x, y + ry))
    pts.extend(sample_arc((x, y + ry), rx, ry, 0.0, False, True, (x + rx, y), steps=10))
    return pts


def nodes_to_polylines(nodes: Sequence[Tuple[str, Dict[str, str]]]) -> List[List[Tuple[float, float]]]:
    """Convert all Lucide SVG primitives into sampled polylines in 24x24 viewBox coordinates."""
    polylines: List[List[Tuple[float, float]]] = []
    for tag, attrs in nodes:
        if tag == "path":
            polylines.extend(parse_svg_path(attrs["d"]))
        elif tag == "line":
            polylines.append([
                (float(attrs["x1"]), float(attrs["y1"])),
                (float(attrs["x2"]), float(attrs["y2"])),
            ])
        elif tag == "circle":
            cx, cy, r = float(attrs["cx"]), float(attrs["cy"]), float(attrs["r"])
            pts = [
                (cx + r * math.cos(2.0 * math.pi * k / 72), cy + r * math.sin(2.0 * math.pi * k / 72))
                for k in range(73)
            ]
            polylines.append(pts)
        elif tag == "ellipse":
            cx, cy = float(attrs["cx"]), float(attrs["cy"])
            rx, ry = float(attrs["rx"]), float(attrs["ry"])
            pts = [
                (cx + rx * math.cos(2.0 * math.pi * k / 72), cy + ry * math.sin(2.0 * math.pi * k / 72))
                for k in range(73)
            ]
            polylines.append(pts)
        elif tag == "rect":
            x, y = float(attrs.get("x", "0")), float(attrs.get("y", "0"))
            rw, rh = float(attrs["width"]), float(attrs["height"])
            rx = float(attrs.get("rx", attrs.get("ry", "0")))
            ry = float(attrs.get("ry", attrs.get("rx", "0")))
            polylines.append(_rounded_rect_poly(x, y, rw, rh, rx, ry))
        elif tag == "polyline":
            pts = _parse_points(attrs["points"])
            if pts:
                polylines.append(pts)
        elif tag == "polygon":
            pts = _parse_points(attrs["points"])
            if pts:
                pts.append(pts[0])
                polylines.append(pts)
    return polylines


# ---------------------------------------------------------------------------
# Crisp 1-bit SDF + Symmetry-Preserving Stem Hinting Rasterizer
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class IconTune:
    """Declarative per-icon rasterization overrides (still 100% Lucide SVG-derived)."""
    stroke_px: Optional[int] = None      # 1 or 2 (defaults: 1 for <=16, 2 for >=20)
    radius: Optional[float] = None       # SDF half-width in output pixels
    scale_boost: float = 1.0             # Optional zoom around center (12, 12)
    ox: float = 0.0                      # Output-pixel X shift before snapping
    oy: float = 0.0                      # Output-pixel Y shift before snapping
    hint_x: bool = True                  # Snap vertical stems to pixel grid
    hint_y: bool = True                  # Snap horizontal stems to pixel grid
    min_stem_gap: Optional[float] = None # Override minimum gap between adjacent stems (px)
    thin_diagonals: bool = True          # Prune 2x2 diagonal staircase elbows (1px mode)
    pixel_add: Tuple[Tuple[int, int], ...] = ()  # Surgical 1-bit pixel polish (set)
    pixel_del: Tuple[Tuple[int, int], ...] = ()  # Surgical 1-bit pixel polish (clear)


# Per-(size, cpp_name) declarative tuning overrides for complex/tight icons.
ICON_TUNING: Dict[Tuple[int, str], IconTune] = {
    # 12x12 status bar icons (1px crisp wireframe)
    (12, "kBookmark12"): IconTune(
        scale_boost=1.04, oy=0.0, radius=0.47,
        pixel_del=((5, 9), (6, 9), (4, 10), (7, 10)),
        pixel_add=((5, 8), (6, 8), (4, 9), (7, 9)),  # Crisp closed 1px V-notch
    ),
    (12, "kPlay12"): IconTune(scale_boost=1.04, ox=0.35, radius=0.48),

    # 16x16 UI icons (1px crisp wireframe)
    (16, "kBookOpen16"): IconTune(
        scale_boost=1.0, radius=0.46,
        pixel_del=(
            (6, 2), (8, 2), (7, 3), (8, 3),
            (6, 12), (7, 12), (8, 12), (6, 13), (7, 13), (8, 13),
        ),
        pixel_add=(
            (6, 3), (8, 3),
            (7, 12), (6, 13), (8, 13), (7, 14),
        ),  # Mirror-symmetric open-book page curves and clean 1px spine apex
    ),
    (16, "kParent16"): IconTune(
        scale_boost=1.0, radius=0.44,
        pixel_del=((5, 3), (7, 3), (4, 4), (5, 4), (7, 4), (8, 4)),
        pixel_add=((5, 3), (7, 3), (4, 4), (8, 4)),  # Crisp hollow 1px upward chevron
    ),
    (16, "kFile16"): IconTune(scale_boost=1.04, radius=0.45),
    (16, "kCloudSun16"): IconTune(scale_boost=1.05, ox=-0.5, radius=0.49, hint_x=False, hint_y=True),
    (16, "kCloud16"): IconTune(scale_boost=1.04, ox=-0.5, radius=0.48, hint_x=False, hint_y=True),
    (16, "kCloudRain16"): IconTune(scale_boost=1.05, ox=-0.5, radius=0.47, hint_x=False, hint_y=False),
    (16, "kCloudSnow16"): IconTune(scale_boost=1.05, ox=-0.5, radius=0.48, hint_x=False, hint_y=False),
    (16, "kCloudLightning16"): IconTune(scale_boost=1.05, ox=-0.5, radius=0.47, hint_x=False, hint_y=False),
    (16, "kSun16"): IconTune(scale_boost=1.04, ox=-0.5, oy=-0.5, radius=0.48, hint_x=False, hint_y=False),
    (16, "kWind16"): IconTune(scale_boost=1.04, radius=0.47),
    (16, "kMoon16"): IconTune(scale_boost=1.04, radius=0.48, hint_x=False, hint_y=False),
    (16, "kRotateCcw16"): IconTune(scale_boost=1.06, radius=0.46, hint_x=False, hint_y=False),
    (16, "kWifi16"): IconTune(scale_boost=1.08, ox=-0.5, oy=-0.35, radius=0.47, hint_x=False, hint_y=False),
    (16, "kLink16"): IconTune(scale_boost=1.05, oy=-0.5, radius=0.48, hint_y=True),
    (16, "kPower16"): IconTune(
        scale_boost=1.04, ox=-0.5, oy=-0.5, radius=0.47, hint_x=False, hint_y=False,
        pixel_del=((12, 12),),  # Exact bilateral mirror symmetry with left arc
    ),
    (16, "kClock16"): IconTune(
        scale_boost=1.04, ox=-0.5, oy=-0.5, radius=0.46, hint_x=False, hint_y=False,
        pixel_del=((8, 7), (10, 8)),
        pixel_add=((10, 9),),  # Connected crisp 1px 4-o'clock minute hand
    ),
    (16, "kInfo16"): IconTune(scale_boost=1.04, ox=-0.5, oy=-0.5, radius=0.48, hint_x=False, hint_y=False),
    (16, "kLibrary16"): IconTune(scale_boost=1.04, min_stem_gap=3.0, radius=0.48),
    (16, "kBookmark16"): IconTune(scale_boost=1.06, radius=0.47),
    (16, "kBookmarkCheck16"): IconTune(
        scale_boost=1.06, radius=0.47,
        pixel_del=((9, 5), (6, 6), (8, 6), (7, 7)),
        pixel_add=((10, 6), (5, 7), (9, 7), (6, 8), (8, 8), (7, 9)),  # Centered wide-open 1px checkmark
    ),
    (16, "kTrash16"): IconTune(scale_boost=1.04, radius=0.47, hint_x=False, hint_y=True),
    (16, "kChevronRight16"): IconTune(scale_boost=1.0, radius=0.47),

    # 20x20 reader menu tiles (2px uniform stroke)
    (20, "kBook20"): IconTune(
        scale_boost=1.04, min_stem_gap=4.0, radius=0.95,
        pixel_add=((15, 4),),  # Uniform 2px top cap on slanted 4th book spine
    ),
    (20, "kBookmark20"): IconTune(scale_boost=1.06, radius=0.89),
    (20, "kMoon20"): IconTune(scale_boost=1.06, radius=0.93, hint_x=False, hint_y=False),
    (20, "kBookmarkCheck20"): IconTune(
        scale_boost=1.06, radius=0.89,
        pixel_del=(
            (11, 6), (12, 6),
            (7, 7), (10, 7), (11, 7), (12, 7),
            (7, 8), (8, 8), (9, 8), (10, 8), (11, 8),
            (7, 9), (8, 9), (9, 9), (10, 9),
            (8, 10), (9, 10),
        ),
        pixel_add=(
            (12, 6), (13, 6),
            (11, 7), (12, 7),
            (6, 8), (10, 8), (11, 8),
            (6, 9), (7, 9), (9, 9), (10, 9),
            (7, 10), (8, 10), (9, 10),
            (8, 11),
        ),  # Crisp open-V 2px checkmark centered inside bookmark
    ),
    (20, "kToc20"): IconTune(scale_boost=1.06, radius=0.90),
    (20, "kProgress20"): IconTune(
        scale_boost=1.06, radius=0.92,
        pixel_del=((10, 4), (10, 15)),  # Remove 3px wing-tip hooks -> clean 45-deg 2px arrowhead
    ),
    (20, "kLayout20"): IconTune(scale_boost=1.04, radius=0.90),

    # 24x24 hero & mode tile icons (2px uniform stroke, zero 3px curve blobs or 1px pinches)
    (24, "kClock24"): IconTune(radius=0.88),
    (24, "kSun24"): IconTune(radius=0.88),
    (24, "kWeather24"): IconTune(radius=0.94, hint_x=False, hint_y=False),
    (24, "kCloud24"): IconTune(radius=0.95, hint_x=False, hint_y=False),
    (24, "kCloudRain24"): IconTune(radius=0.95, hint_x=True, hint_y=False),
    (24, "kCloudSnow24"): IconTune(radius=0.95, hint_x=False, hint_y=False),
    (24, "kCloudLightning24"): IconTune(radius=0.95, hint_x=False, hint_y=False),
    (24, "kWind24"): IconTune(radius=0.93),
    (24, "kMoon24"): IconTune(radius=0.93, hint_x=False, hint_y=False),
    (24, "kBookOpen24"): IconTune(radius=0.88),
    (24, "kTransfer24"): IconTune(radius=0.88),
    (24, "kSettings24"): IconTune(radius=0.90, hint_x=False, hint_y=False),
    (24, "kFolder24"): IconTune(radius=0.90),
    (24, "kBatteryLow24"): IconTune(radius=0.90),
}


def _collect_stems(polylines: Sequence[Sequence[Tuple[float, float]]], axis: int, min_len: float = 1.5) -> List[float]:
    """Detect axis-aligned stroke coordinates (axis=0 -> vertical stems x, axis=1 -> horizontal stems y)."""
    raw: List[Tuple[float, float]] = []  # (coord, weight)
    for poly in polylines:
        if len(poly) == 1:
            # Isolated dot (like list bullets or exclamation dot)
            raw.append((poly[0][axis], 1.5))
            continue
        # Detect very short dot-segments (Lucide uses e.g. M3 5h.01)
        total_len = sum(math.hypot(poly[i + 1][0] - poly[i][0], poly[i + 1][1] - poly[i][1]) for i in range(len(poly) - 1))
        if total_len < 0.15:
            raw.append((poly[0][axis], 1.5))
            continue
        for i in range(len(poly) - 1):
            p0, p1 = poly[i], poly[i + 1]
            d_same = abs(p1[axis] - p0[axis])
            d_orth = abs(p1[1 - axis] - p0[1 - axis])
            if d_same < 1e-3 and d_orth >= min_len:
                raw.append(((p0[axis] + p1[axis]) * 0.5, d_orth))

    if not raw:
        return []
    raw.sort(key=lambda item: item[0])
    merged: List[Tuple[float, float]] = []
    for coord, w in raw:
        if merged and abs(coord - merged[-1][0]) < 0.25:
            prev_c, prev_w = merged[-1]
            merged[-1] = ((prev_c * prev_w + coord * w) / (prev_w + w), prev_w + w)
        else:
            merged.append((coord, w))
    return [c for c, _ in merged]


def _snap_val(v: float, stroke_px: int) -> float:
    """Snap coordinate to crisp 1-bit pixel phase (half-integer for 1px, integer for 2px)."""
    if stroke_px == 1:
        return math.floor(v) + 0.5
    return float(round(v))


def _build_axis_warp(
    stems: List[float],
    size: int,
    stroke_px: int,
    scale_boost: float,
    offset: float,
    min_gap: float,
) -> Tuple[List[float], List[float]]:
    """
    Build a monotonic, symmetry-preserving 1D coordinate warp from SVG [0, 24] -> output [0, size].
    """
    base_scale = (size / 24.0) * scale_boost

    def raw_map(v: float) -> float:
        return (v - 12.0) * base_scale + (size * 0.5) + offset

    if not stems:
        return [0.0, 24.0], [raw_map(0.0), raw_map(24.0)]

    # For 1px stroke on an even canvas, if there is a stem right on the SVG center (12.0),
    # shift the virtual center by -0.5px so center stems AND symmetric side pairs all hit exact pixel centers!
    center_shift = 0.0
    if stroke_px == 1 and size % 2 == 0 and abs(offset) < 1e-6:
        if any(abs(s - 12.0) < 0.25 for s in stems):
            center_shift = -0.5

    def map_pos(v: float) -> float:
        return raw_map(v) + center_shift

    # Snap stems with bilateral symmetry awareness
    n = len(stems)
    snapped: List[Optional[float]] = [None] * n
    center_px = size * 0.5 + offset + center_shift
    # Bounds inside canvas so strokes never clip outside [0, size]
    lo_bound = 0.5 if stroke_px == 1 else 1.0
    hi_bound = (size - 0.5) if stroke_px == 1 else (size - 1.0)

    # First handle symmetric pairs around x/y = 12.0
    for i in range(n):
        if snapped[i] is not None:
            continue
        # Check if stem is on centerline 12.0
        if abs(stems[i] - 12.0) < 0.25:
            snapped[i] = max(lo_bound, min(hi_bound, _snap_val(map_pos(12.0), stroke_px)))
            continue
        # Find symmetric partner (s_i + s_j ≈ 24.0)
        partner = None
        for j in range(i + 1, n):
            if snapped[j] is None and abs((stems[i] + stems[j]) - 24.0) < 0.35:
                partner = j
                break
        if partner is not None:
            # Mirror snapped distance around center_px so both sides land on exact matching pixel phases
            half_span = abs(map_pos(stems[partner]) - center_px)
            if stroke_px == 1:
                # If center_px is half-integer (e.g. 7.5), half_span must be integer; if integer (8.0), half-integer.
                if abs((center_px - math.floor(center_px)) - 0.5) < 1e-4:
                    q = max(1.0, float(round(half_span)))
                else:
                    q = max(0.5, math.floor(half_span) + 0.5)
            else:
                q = max(1.0, float(round(half_span)))
            left_p = center_px - q
            right_p = center_px + q
            if left_p >= lo_bound and right_p <= hi_bound:
                snapped[i] = left_p
                snapped[partner] = right_p
                continue
        snapped[i] = max(lo_bound, min(hi_bound, _snap_val(map_pos(stems[i]), stroke_px)))

    targets = [float(v) for v in snapped]  # type: ignore[arg-type]

    # Enforce strict monotonic ordering and minimum stem separation (prevents parallel bars from merging)
    if n >= 2:
        for i in range(1, n):
            if targets[i] - targets[i - 1] < min_gap:
                targets[i] = targets[i - 1] + min_gap
        # If pushed past right/bottom bound, shift back while preserving spacing
        overflow = targets[-1] - hi_bound
        if overflow > 0:
            shift = math.ceil(overflow) if stroke_px == 2 else math.ceil(overflow)
            targets = [t - shift for t in targets]
            if targets[0] < lo_bound:
                # Compress uniformly into [lo_bound, hi_bound] if genuinely overpacked
                span_svg = max(1e-6, stems[-1] - stems[0])
                for i in range(n):
                    frac = (stems[i] - stems[0]) / span_svg
                    targets[i] = _snap_val(lo_bound + frac * (hi_bound - lo_bound), stroke_px)

    # Anchor endpoints outside the stem range with natural linear slope
    xs = [0.0] + list(stems) + [24.0]
    ys = [
        targets[0] - (stems[0] - 0.0) * base_scale,
        *targets,
        targets[-1] + (24.0 - stems[-1]) * base_scale,
    ]
    return xs, ys


def _apply_warp(val: float, xs: Sequence[float], ys: Sequence[float]) -> float:
    if val <= xs[0]:
        return ys[0] + (val - xs[0]) * ((ys[1] - ys[0]) / max(1e-6, xs[1] - xs[0]))
    if val >= xs[-1]:
        return ys[-1] + (val - xs[-1]) * ((ys[-1] - ys[-2]) / max(1e-6, xs[-1] - xs[-2]))
    for i in range(len(xs) - 1):
        if xs[i] <= val <= xs[i + 1]:
            dx = xs[i + 1] - xs[i]
            if dx < 1e-9:
                return ys[i]
            t = (val - xs[i]) / dx
            return ys[i] + t * (ys[i + 1] - ys[i])
    return ys[-1]


def _point_seg_dist_sq(px: float, py: float, x0: float, y0: float, x1: float, y1: float) -> float:
    dx = x1 - x0
    dy = y1 - y0
    l2 = dx * dx + dy * dy
    if l2 < 1e-12:
        ex, ey = px - x0, py - y0
        return ex * ex + ey * ey
    t = ((px - x0) * dx + (py - y0) * dy) / l2
    if t < 0.0:
        t = 0.0
    elif t > 1.0:
        t = 1.0
    proj_x = x0 + t * dx
    proj_y = y0 + t * dy
    ex, ey = px - proj_x, py - proj_y
    return ex * ex + ey * ey


def _thin_1px_diagonals(grid: List[List[bool]], dists: List[List[float]]) -> None:
    """
    Remove redundant 2x2 diagonal staircase 'elbow' pixels in 1px-stroke bitmaps without
    ever breaking 8-connectivity or eroding legitimate solid endpoints/intersections.
    """
    h = len(grid)
    w = len(grid[0]) if h else 0
    # Iteratively prune the weakest pixel in any 3-pixel L-corner that sits on a diagonal
    # (only when the corner pixel has high SDF distance compared to its two orthogonal neighbors).
    changed = True
    passes = 0
    while changed and passes < 3:
        changed = False
        passes += 1
        to_clear: List[Tuple[int, int]] = []
        for y in range(h):
            for x in range(w):
                if not grid[y][x]:
                    continue
                d = dists[y][x]
                if d < 0.24:
                    # Pixel sits right on the stroke centerline — never prune!
                    continue
                n_up = y > 0 and grid[y - 1][x]
                n_dn = y + 1 < h and grid[y + 1][x]
                n_lt = x > 0 and grid[y][x - 1]
                n_rt = x + 1 < w and grid[y][x + 1]
                # Check if (x, y) is a pure L-elbow connecting two orthogonal neighbors
                # whose opposite diagonal is empty (classic diagonal staircase bump).
                elbows = [
                    (n_up and n_lt and not n_dn and not n_rt and (y + 1 >= h or x + 1 >= w or not grid[y + 1][x + 1]),
                     (y - 1, x), (y, x - 1)),
                    (n_up and n_rt and not n_dn and not n_lt and (y + 1 >= h or x - 1 < 0 or not grid[y + 1][x - 1]),
                     (y - 1, x), (y, x + 1)),
                    (n_dn and n_lt and not n_up and not n_rt and (y - 1 < 0 or x + 1 >= w or not grid[y - 1][x + 1]),
                     (y + 1, x), (y, x - 1)),
                    (n_dn and n_rt and not n_up and not n_lt and (y - 1 < 0 or x - 1 < 0 or not grid[y - 1][x - 1]),
                     (y + 1, x), (y, x + 1)),
                ]
                for cond, (y1, x1), (y2, x2) in elbows:
                    if cond and d > dists[y1][x1] + 0.08 and d > dists[y2][x2] + 0.08:
                        # Verify removing (x, y) does not disconnect its 8-neighborhood
                        # (neighbors (y1, x1) and (y2, x2) are already diagonally adjacent to each other!).
                        # Make sure no other 8-neighbor depends exclusively on (x, y).
                        diag_y = y1 if y1 != y else y2
                        diag_x = x1 if x1 != x else x2
                        # Count 8-neighbors of (x, y) not adjacent to (y1,x1) or (y2,x2)
                        isolated = False
                        for ny in range(max(0, y - 1), min(h, y + 2)):
                            for nx in range(max(0, x - 1), min(w, x + 2)):
                                if (nx == x and ny == y) or not grid[ny][nx]:
                                    continue
                                adj1 = abs(nx - x1) <= 1 and abs(ny - y1) <= 1
                                adj2 = abs(nx - x2) <= 1 and abs(ny - y2) <= 1
                                if not (adj1 or adj2):
                                    isolated = True
                                    break
                            if isolated:
                                break
                        if not isolated:
                            to_clear.append((x, y))
                            break
        if to_clear:
            # Clear in descending rounded-distance order so symmetric elbows behave identically
            to_clear.sort(key=lambda pt: round(dists[pt[1]][pt[0]], 4), reverse=True)
            cleared = set()
            for x, y in to_clear:
                if any((x + dx, y + dy) in cleared for dx in (-1, 0, 1) for dy in (-1, 0, 1)):
                    continue
                grid[y][x] = False
                cleared.add((x, y))
                changed = True


def rasterize_lucide(
    icon_name: str,
    size: int,
    icons_dir: pathlib.Path,
    cpp_name: str = "",
) -> bytes:
    nodes = load_lucide_nodes(icon_name, icons_dir)
    polylines = nodes_to_polylines(nodes)
    tune = ICON_TUNING.get((size, cpp_name), IconTune())

    stroke_px = tune.stroke_px if tune.stroke_px is not None else (1 if size <= 16 else 2)
    radius = tune.radius if tune.radius is not None else (0.48 if stroke_px == 1 else 0.88)
    min_gap = tune.min_stem_gap if tune.min_stem_gap is not None else (2.0 if stroke_px == 1 else 3.0)

    x_stems = _collect_stems(polylines, axis=0) if tune.hint_x else []
    y_stems = _collect_stems(polylines, axis=1) if tune.hint_y else []

    xs, x_map = _build_axis_warp(x_stems, size, stroke_px, tune.scale_boost, tune.ox, min_gap)
    ys, y_map = _build_axis_warp(y_stems, size, stroke_px, tune.scale_boost, tune.oy, min_gap)

    # Warp every polyline into output pixel space
    segments: List[Tuple[float, float, float, float]] = []
    for poly in polylines:
        warped = [(_apply_warp(px, xs, x_map), _apply_warp(py, ys, y_map)) for px, py in poly]
        if len(warped) == 1:
            x0, y0 = warped[0]
            segments.append((x0, y0, x0, y0))
        else:
            for i in range(len(warped) - 1):
                x0, y0 = warped[i]
                x1, y1 = warped[i + 1]
                segments.append((x0, y0, x1, y1))

    # Evaluate exact Euclidean SDF at every pixel center (x + 0.5, y + 0.5)
    dists: List[List[float]] = [[1e9] * size for _ in range(size)]
    grid: List[List[bool]] = [[False] * size for _ in range(size)]
    r_sq = radius * radius
    for y in range(size):
        py = y + 0.5
        for x in range(size):
            px = x + 0.5
            best_d2 = 1e9
            for x0, y0, x1, y1 in segments:
                d2 = _point_seg_dist_sq(px, py, x0, y0, x1, y1)
                if d2 < best_d2:
                    best_d2 = d2
            dists[y][x] = math.sqrt(best_d2)
            if best_d2 <= r_sq:
                grid[y][x] = True

    # Ensure no diagonal stroke has an accidental 1-pixel gap in 1px mode
    if stroke_px == 1:
        # Bridge narrow ridge pixels that sit strictly on a stroke crossing between pixel centers
        bridge: List[Tuple[int, int]] = []
        for y in range(size):
            for x in range(size):
                if grid[y][x]:
                    continue
                d = dists[y][x]
                if d <= 0.56:
                    # Check if this pixel is a local SDF minimum along either horizontal or vertical axis
                    dl = dists[y][x - 1] if x > 0 else 1e9
                    dr = dists[y][x + 1] if x + 1 < size else 1e9
                    du = dists[y - 1][x] if y > 0 else 1e9
                    dd = dists[y + 1][x] if y + 1 < size else 1e9
                    if (d < dl and d < dr) or (d < du and d < dd):
                        # Only bridge if no 4-neighbor is already ON (prevents thickening existing strokes)
                        has_4n = (
                            (x > 0 and grid[y][x - 1])
                            or (x + 1 < size and grid[y][x + 1])
                            or (y > 0 and grid[y - 1][x])
                            or (y + 1 < size and grid[y + 1][x])
                        )
                        if not has_4n:
                            bridge.append((x, y))
        for x, y in bridge:
            grid[y][x] = True

        if tune.thin_diagonals:
            _thin_1px_diagonals(grid, dists)

    for px_x, px_y in tune.pixel_del:
        if 0 <= px_x < size and 0 <= px_y < size:
            grid[px_y][px_x] = False
    for px_x, px_y in tune.pixel_add:
        if 0 <= px_x < size and 0 <= px_y < size:
            grid[px_y][px_x] = True

    # Guarantee exact bounding-box centering inside the size x size canvas
    # (even-parity glyphs -> L==R & T==B; odd-parity glyphs -> consistent L==R-1 & T==B-1 so lists never wobble).
    xs_on = [x for y in range(size) for x in range(size) if grid[y][x]]
    ys_on = [y for y in range(size) for x in range(size) if grid[y][x]]
    if xs_on and ys_on:
        min_x, max_x = min(xs_on), max(xs_on)
        min_y, max_y = min(ys_on), max(ys_on)
        w_box = max_x - min_x + 1
        h_box = max_y - min_y + 1
        target_min_x = (size - w_box) // 2
        target_min_y = (size - h_box) // 2
        dx = target_min_x - min_x
        dy = target_min_y - min_y
        if dx != 0 or dy != 0:
            shifted = [[False] * size for _ in range(size)]
            for y in range(size):
                for x in range(size):
                    if grid[y][x]:
                        nx, ny = x + dx, y + dy
                        if 0 <= nx < size and 0 <= ny < size:
                            shifted[ny][nx] = True
            grid = shifted

    row_bytes = (size + 7) // 8
    out = bytearray(row_bytes * size)
    for y in range(size):
        for x in range(size):
            if grid[y][x]:
                out[y * row_bytes + (x >> 3)] |= (0x80 >> (x & 7))
    return bytes(out)


def format_byte_array(data: bytes, indent: str = "    ") -> List[str]:
    lines = []
    for i in range(0, len(data), 12):
        chunk = ", ".join(f"0x{b:02X}" for b in data[i:i + 12])
        lines.append(f"{indent}{chunk},")
    return lines


def get_icon_specs() -> List[Tuple[str, int, List[Tuple[str, str]]]]:
    spec_24 = [
        ("kFolder24", "folder-closed"),
        ("kClock24", "clock"),
        ("kWeather24", "cloud-sun"),
        ("kTransfer24", "arrow-up-down"),
        ("kSettings24", "sliders-horizontal"),
        ("kSun24", "sun"),
        ("kCloud24", "cloud"),
        ("kCloudRain24", "cloud-rain"),
        ("kCloudSnow24", "cloud-snow"),
        ("kCloudLightning24", "cloud-lightning"),
        ("kWind24", "wind"),
        ("kBookOpen24", "book-open"),
        ("kMoon24", "moon"),
        ("kBatteryLow24", "battery-exclamation-point"),
    ]
    spec_20 = [
        ("kToc20", "list"),
        ("kProgress20", "arrow-right-to-line"),
        ("kLayout20", "type"),
        ("kBook20", "library"),
        ("kBookmark20", "bookmark"),
        ("kBookmarkCheck20", "bookmark-check"),
        ("kMoon20", "moon"),
    ]
    spec_16 = [
        ("kFolder16", "folder"),
        ("kParent16", "corner-left-up"),
        ("kBookOpen16", "book-open"),
        ("kFile16", "file"),
        ("kType16", "type"),
        ("kRotateCcw16", "rotate-ccw"),
        ("kTrash16", "trash"),
        ("kBookmark16", "bookmark"),
        ("kBookmarkCheck16", "bookmark-check"),
        ("kSun16", "sun"),
        ("kCloudSun16", "cloud-sun"),
        ("kCloud16", "cloud"),
        ("kCloudRain16", "cloud-rain"),
        ("kCloudFog16", "cloud-fog"),
        ("kCloudDrizzle16", "cloud-drizzle"),
        ("kCloudSnow16", "cloud-snow"),
        ("kCloudLightning16", "cloud-lightning"),
        ("kWind16", "wind"),
        ("kThermometer16", "thermometer"),
        ("kWifi16", "wifi"),
        ("kLink16", "link-horizontal"),
        ("kPower16", "power"),
        ("kClock16", "clock"),
        ("kInfo16", "info"),
        ("kMoon16", "moon"),
        ("kList16", "list"),
        ("kJump16", "arrow-right-to-line"),
        ("kLibrary16", "library"),
        ("kChevronRight16", "chevron-right"),
        ("kMonitor16", "monitor"),
        ("kCpu16", "cpu"),
        ("kGlobe16", "globe"),
        ("kHardDrive16", "hard-drive"),
        ("kBattery16", "battery"),
        ("kImage16", "image"),
        ("kEraser16", "eraser"),
        ("kRefreshCw16", "refresh-cw"),
        ("kGauge16", "gauge"),
    ]
    spec_12 = [
        ("kBookmark12", "bookmark"),
        ("kPlay12", "play"),
    ]
    return [
        ("24x24 icons (3 bytes/row, 72 bytes each)", 24, spec_24),
        ("20x20 icons (3 bytes/row, 60 bytes each)", 20, spec_20),
        ("16x16 icons (2 bytes/row, 32 bytes each)", 16, spec_16),
        ("12x12 icons (2 bytes/row, 24 bytes each)", 12, spec_12),
    ]


def generate_icons_header(
    repo_root: pathlib.Path,
    check_only: bool = False,
) -> Dict[Tuple[int, str], Tuple[str, bytes]]:
    icons_dir = repo_root / "web/node_modules/lucide-preact/dist/esm/icons"
    groups = get_icon_specs()

    h_lines = [
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace gfx {",
        "namespace icons {",
        "",
        "// Official Lucide SVG icons rasterized to 1-bit monochrome MSB-first bitmaps.",
        "// Generated by tools/gen_ui_assets.py (see LUCIDE-LICENSE.txt).",
        "// Defined in icons.cpp with PROGMEM on ESP8266 (0 B static RAM).",
        "",
    ]

    cpp_lines = [
        '#include "icons.h"',
        '#include "progmem.h"',
        "",
        "#define INKSLIP_ICON_PROGMEM INKSLIP_PROGMEM",
        "",
        "namespace gfx {",
        "namespace icons {",
        "",
    ]

    generated: Dict[Tuple[int, str], Tuple[str, bytes]] = {}
    total_bytes = 0
    total_count = 0
    for group_title, size, spec in groups:
        h_lines.append(f"// {group_title}")
        cpp_lines.append(f"// {group_title}")
        for cpp_name, lucide_name in spec:
            data = rasterize_lucide(lucide_name, size, icons_dir, cpp_name=cpp_name)
            generated[(size, cpp_name)] = (lucide_name, data)
            total_bytes += len(data)
            total_count += 1
            h_lines.append(f"extern const uint8_t {cpp_name}[{len(data)}];  // lucide: {lucide_name}")
            cpp_lines.append(f"// lucide: {lucide_name}")
            cpp_lines.append(f"const uint8_t {cpp_name}[{len(data)}] INKSLIP_ICON_PROGMEM = {{")
            cpp_lines.extend(format_byte_array(data))
            cpp_lines.append("};")
            cpp_lines.append("")
        h_lines.append("")

    h_lines.append("}  // namespace icons")
    h_lines.append("}  // namespace gfx")
    h_lines.append("")
    cpp_lines.append("}  // namespace icons")
    cpp_lines.append("}  // namespace gfx")
    cpp_lines.append("")

    h_path = repo_root / "firmware/lib/gfx/icons.h"
    cpp_path = repo_root / "firmware/lib/gfx/icons.cpp"
    h_text = "\n".join(h_lines)
    cpp_text = "\n".join(cpp_lines)
    if check_only:
        ok = True
        for p, expected in ((h_path, h_text), (cpp_path, cpp_text)):
            actual = p.read_text(encoding="utf-8").replace("\r\n", "\n") if p.is_file() else ""
            if actual != expected:
                print(f"OUT OF DATE: {p}")
                ok = False
        if not ok:
            raise SystemExit(1)
        print(f"OK: {total_count} Lucide icons ({total_bytes} B PROGMEM) up to date.")
        return generated

    h_path.write_text(h_text, encoding="utf-8", newline="\n")
    cpp_path.write_text(cpp_text, encoding="utf-8", newline="\n")
    print(f"Generated {h_path} & {cpp_path}: {total_count} Lucide icons, {total_bytes} B Flash (PROGMEM)")
    return generated


def export_icons_preview(
    generated: Dict[Tuple[int, str], Tuple[str, bytes]],
    out_path: pathlib.Path,
) -> None:
    """Export a high-clarity contact sheet PNG (normal + inverted, 4x zoomed + 1x native)."""
    groups = get_icon_specs()
    paper = (242, 241, 236)
    ink = (18, 18, 18)
    grid_bg = (228, 226, 220)
    border_col = (170, 168, 160)

    zoom = 4
    cols = 7
    cell_w = 172
    cell_h = 152
    header_h = 34
    pad = 16

    total_h = pad
    for _, _, spec in groups:
        rows = (len(spec) + cols - 1) // cols
        total_h += header_h + rows * cell_h + pad
    total_w = pad * 2 + cols * cell_w

    img = Image.new("RGB", (total_w, total_h), (255, 255, 255))
    draw = ImageDraw.Draw(img)

    try:
        title_font = ImageFont.truetype("C:/Windows/Fonts/consolab.ttf", 16)
        label_font = ImageFont.truetype("C:/Windows/Fonts/consola.ttf", 11)
    except OSError:
        title_font = ImageFont.load_default()
        label_font = ImageFont.load_default()

    def blit_icon(x0: int, y0: int, data: bytes, size: int, scale: int, inverted: bool) -> None:
        rb = (size + 7) // 8
        bg = ink if inverted else paper
        fg = paper if inverted else ink
        draw.rectangle([x0, y0, x0 + size * scale - 1, y0 + size * scale - 1], fill=bg)
        for y in range(size):
            for x in range(size):
                on = (data[y * rb + (x >> 3)] & (0x80 >> (x & 7))) != 0
                if on:
                    px = x0 + x * scale
                    py = y0 + y * scale
                    draw.rectangle([px, py, px + scale - 1, py + scale - 1], fill=fg)

    cur_y = pad
    for group_title, size, spec in groups:
        draw.text((pad, cur_y + 6), f"{group_title} ({len(spec)} icons)", fill=ink, font=title_font)
        draw.line([(pad, cur_y + 28), (total_w - pad, cur_y + 28)], fill=border_col, width=1)
        cur_y += header_h

        for idx, (cpp_name, lucide_name) in enumerate(spec):
            r = idx // cols
            c = idx % cols
            cx = pad + c * cell_w
            cy = cur_y + r * cell_h
            draw.rectangle([cx + 2, cy + 2, cx + cell_w - 4, cy + cell_h - 4], fill=grid_bg, outline=border_col)

            _, data = generated[(size, cpp_name)]
            box_px = size * zoom
            # Centered top row: 4x normal (left) + 4x inverted (right)
            gap_x = 8
            pair_w = box_px * 2 + gap_x
            # If 24*4*2 + 8 = 200 > cell_w, use 3x for 24px so both normal & inverted fit side-by-side!
            eff_zoom = 3 if size >= 24 else zoom
            box_px = size * eff_zoom
            pair_w = box_px * 2 + gap_x
            sx = cx + (cell_w - pair_w) // 2
            sy = cy + 12 + (24 * 3 - box_px) // 2
            blit_icon(sx, sy, data, size, eff_zoom, inverted=False)
            blit_icon(sx + box_px + gap_x, sy, data, size, eff_zoom, inverted=True)

            # 1x native preview (normal + inverted) below
            ny = cy + 94
            blit_icon(cx + 12, ny, data, size, 1, inverted=False)
            blit_icon(cx + 16 + size, ny, data, size, 1, inverted=True)

            # Labels
            draw.text((cx + 8, cy + 122), cpp_name, fill=ink, font=label_font)
            draw.text((cx + 8, cy + 135), lucide_name, fill=(90, 90, 90), font=label_font)

        rows = (len(spec) + cols - 1) // cols
        cur_y += rows * cell_h + pad

    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path)
    print(f"Exported icon preview contact sheet: {out_path} ({total_w}x{total_h})")


# ---------------------------------------------------------------------------
# Modern Bold Sans Display Numerals (PROGMEM)
# ---------------------------------------------------------------------------

def pack_1bit(img: Image.Image, thresh: int = 128) -> bytes:
    w, h = img.size
    rb = (w + 7) // 8
    out = bytearray(rb * h)
    px = img.load()
    for y in range(h):
        for x in range(w):
            if px[x, y] >= thresh:
                out[y * rb + (x >> 3)] |= (0x80 >> (x & 7))
    return bytes(out)


def rasterize_glyph_set(font_path: str, px_size: int, chars: str):
    font = ImageFont.truetype(font_path, size=px_size)
    ref_bb = font.getbbox("08")
    top_y = ref_bb[1]
    bot_y = ref_bb[3]
    cap_h = bot_y - top_y

    digit_adv = max(int(round(font.getlength(str(d)))) for d in range(10))

    entries = []
    bitmaps = bytearray()
    for ch in chars:
        bb = font.getbbox(ch)
        if not bb:
            continue
        x0, y0, x1, y1 = bb
        gw, gh = max(1, x1 - x0), max(1, y1 - y0)
        img = Image.new("L", (gw, gh), 0)
        draw = ImageDraw.Draw(img)
        draw.text((-x0, -y0), ch, fill=255, font=font)
        packed = pack_1bit(img, thresh=118)
        off_y = y0 - top_y
        adv = digit_adv if ("0" <= ch <= "9") else max(gw + 2, int(round(font.getlength(ch))))
        off_x = max(0, (adv - gw) // 2) if ("0" <= ch <= "9") else max(0, x0)
        entries.append((ord(ch), len(bitmaps), gw, gh, adv, off_x, off_y))
        bitmaps.extend(packed)

    return cap_h, entries, bytes(bitmaps)


def generate_display_numerals(repo_root: pathlib.Path) -> None:
    font_candidates = [
        "C:/Windows/Fonts/segoeuib.ttf",
        "C:/Windows/Fonts/arialbd.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
    ]
    font_path = next((p for p in font_candidates if pathlib.Path(p).exists()), None)
    if not font_path:
        raise RuntimeError("No bold sans TTF font found")

    large_chars = "0123456789:-"
    med_chars = "0123456789:-+.%°CUT"

    large_h, large_entries, large_bmp = rasterize_glyph_set(font_path, 60, large_chars)
    med_h, med_entries, med_bmp = rasterize_glyph_set(font_path, 28, med_chars)

    header = """#pragma once

#include <cstdint>
#include "canvas.h"

namespace gfx {

// Modern bold sans display numerals stored in PROGMEM (0 B static RAM on ESP8266).
// Generated by tools/gen_ui_assets.py.
enum class DisplayNumeralSize : uint8_t {
    kMedium = 0,  // ~18px cap-height (Weather/Indoor temps, Jump %, Timezone)
    kLarge  = 1,  // ~38-42px cap-height (Clock HH:MM)
};

uint16_t measureDisplayNumerals(const char* text, DisplayNumeralSize size);
uint8_t displayNumeralsHeight(DisplayNumeralSize size);
uint16_t drawDisplayNumerals(Canvas& canvas, int16_t x, int16_t y,
                             const char* text, DisplayNumeralSize size,
                             bool black = true);

}  // namespace gfx
"""
    (repo_root / "firmware/lib/gfx/display_numerals.h").write_text(header, encoding="utf-8")

    cpp = [
        '#include "display_numerals.h"',
        "",
        "#include <cstring>",
        '#include "utf8.h"',
        "#if defined(FIRMWARE_TARGET_ESP8266)",
        "#include <pgmspace.h>",
        "#define DISP_NUM_PROGMEM PROGMEM",
        "#define DISP_NUM_MEMCPY(dst, src, n) memcpy_P((dst), (src), (n))",
        "#else",
        "#define DISP_NUM_PROGMEM",
        "#define DISP_NUM_MEMCPY(dst, src, n) std::memcpy((dst), (src), (n))",
        "#endif",
        "",
        "namespace gfx {",
        "",
        "namespace {",
        "",
        "struct NumeralGlyph {",
        "    uint16_t codepoint;",
        "    uint16_t bitmapOffset;",
        "    uint8_t width;",
        "    uint8_t height;",
        "    uint8_t advanceX;",
        "    int8_t offsetX;",
        "    int8_t offsetY;",
        "};",
        "",
        f"constexpr uint8_t kLargeHeight = {large_h}u;",
        f"constexpr uint8_t kLargeCount = {len(large_entries)}u;",
        "static const NumeralGlyph kLargeGlyphs[kLargeCount] DISP_NUM_PROGMEM = {",
    ]
    for cp, bo, gw, gh, adv, ox, oy in large_entries:
        cpp.append(f"    {{0x{cp:04X}u, {bo}u, {gw}u, {gh}u, {adv}u, {ox}, {oy}}},")
    cpp.append("};")
    cpp.append(f"static const uint8_t kLargeBitmaps[{len(large_bmp)}] DISP_NUM_PROGMEM = {{")
    cpp.extend(format_byte_array(large_bmp))
    cpp.append("};")
    cpp.append("")
    cpp.append(f"constexpr uint8_t kMedHeight = {med_h}u;")
    cpp.append(f"constexpr uint8_t kMedCount = {len(med_entries)}u;")
    cpp.append("static const NumeralGlyph kMedGlyphs[kMedCount] DISP_NUM_PROGMEM = {")
    for cp, bo, gw, gh, adv, ox, oy in med_entries:
        cpp.append(f"    {{0x{cp:04X}u, {bo}u, {gw}u, {gh}u, {adv}u, {ox}, {oy}}},")
    cpp.append("};")
    cpp.append(f"static const uint8_t kMedBitmaps[{len(med_bmp)}] DISP_NUM_PROGMEM = {{")
    cpp.extend(format_byte_array(med_bmp))
    cpp.append("};")
    cpp.append("")
    cpp.append("""bool findGlyph(uint32_t cp, DisplayNumeralSize size, NumeralGlyph& out, const uint8_t*& bmpBase) {
    const NumeralGlyph* table = (size == DisplayNumeralSize::kLarge) ? kLargeGlyphs : kMedGlyphs;
    const uint8_t count = (size == DisplayNumeralSize::kLarge) ? kLargeCount : kMedCount;
    bmpBase = (size == DisplayNumeralSize::kLarge) ? kLargeBitmaps : kMedBitmaps;
    for (uint8_t i = 0; i < count; ++i) {
        NumeralGlyph g{};
        DISP_NUM_MEMCPY(&g, &table[i], sizeof(NumeralGlyph));
        if (g.codepoint == cp) {
            out = g;
            return true;
        }
    }
    return false;
}

}  // namespace

uint8_t displayNumeralsHeight(DisplayNumeralSize size) {
    return (size == DisplayNumeralSize::kLarge) ? kLargeHeight : kMedHeight;
}

uint16_t measureDisplayNumerals(const char* text, DisplayNumeralSize size) {
    if (!text) return 0;
    const size_t len = std::strlen(text);
    size_t pos = 0;
    uint16_t total = 0;
    while (pos < len) {
        const auto dec = decodeUtf8(text + pos, len - pos);
        pos += dec.bytesConsumed;
        if (dec.codepoint == ' ') {
            total = static_cast<uint16_t>(total + ((size == DisplayNumeralSize::kLarge) ? 8u : 5u));
            continue;
        }
        NumeralGlyph g{};
        const uint8_t* bmpBase = nullptr;
        if (findGlyph(dec.codepoint, size, g, bmpBase)) {
            total = static_cast<uint16_t>(total + g.advanceX);
        }
    }
    return total;
}

uint16_t drawDisplayNumerals(Canvas& canvas, int16_t x, int16_t y,
                             const char* text, DisplayNumeralSize size, bool black) {
    if (!text) return 0;
    const size_t len = std::strlen(text);
    size_t pos = 0;
    int16_t curX = x;
    while (pos < len) {
        const auto dec = decodeUtf8(text + pos, len - pos);
        pos += dec.bytesConsumed;
        if (dec.codepoint == ' ') {
            curX = static_cast<int16_t>(curX + ((size == DisplayNumeralSize::kLarge) ? 8 : 5));
            continue;
        }
        NumeralGlyph g{};
        const uint8_t* bmpBase = nullptr;
        if (findGlyph(dec.codepoint, size, g, bmpBase)) {
            canvas.drawBitmap1BppProgmem(
                static_cast<int16_t>(curX + g.offsetX),
                static_cast<int16_t>(y + g.offsetY),
                bmpBase + g.bitmapOffset,
                g.width, g.height, black);
            curX = static_cast<int16_t>(curX + g.advanceX);
        }
    }
    return static_cast<uint16_t>(curX - x);
}

}  // namespace gfx
""")
    (repo_root / "firmware/lib/gfx/display_numerals.cpp").write_text("\n".join(cpp), encoding="utf-8")
    print(f"Generated display_numerals: large={large_h}px ({len(large_bmp)} B), med={med_h}px ({len(med_bmp)} B) Flash (PROGMEM)")


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate 1-bit monochrome UI assets for InkSlip.")
    parser.add_argument("--icons-only", action="store_true", help="Only regenerate icons.{h,cpp}.")
    parser.add_argument("--check", action="store_true", help="Verify icons.{h,cpp} are up to date without writing.")
    parser.add_argument("--preview", type=pathlib.Path, default=None,
                        help="Optional PNG path to export an icon contact sheet (normal + inverted).")
    args = parser.parse_args()

    root = pathlib.Path(__file__).resolve().parent.parent
    generated = generate_icons_header(root, check_only=args.check)
    if args.preview is not None:
        export_icons_preview(generated, args.preview)
    if not args.icons_only and not args.check:
        generate_display_numerals(root)


if __name__ == "__main__":
    main()
