#!/usr/bin/env python3
"""Dual-resolution (296x128 & 400x300) isomorphic native_sim regression gate for InkSlip v2."""

from __future__ import annotations

import json
import pathlib
import subprocess
import sys


def run_sim(exe: pathlib.Path, viewport: str, script: str, out_pbm: pathlib.Path) -> dict:
    cmd = [str(exe), "--viewport", viewport, "--out", str(out_pbm)]
    if script:
        cmd.extend(["--script", script])
    res = subprocess.run(cmd, capture_output=True, text=True, check=True)
    line = res.stdout.strip().splitlines()[-1]
    data = json.loads(line)

    # Validate PBM P4 header & exact payload length
    raw = out_pbm.read_bytes()
    header_end = raw.find(b"\n", raw.find(b"\n") + 1) + 1
    header = raw[:header_end].decode("ascii")
    w_s, h_s = viewport.split("x")
    w, h = int(w_s), int(h_s)
    expected_hdr = f"P4\n{w} {h}\n"
    assert header == expected_hdr, f"Bad PBM header {header!r}, expected {expected_hdr!r}"
    expected_bytes = ((w + 7) // 8) * h
    actual_bytes = len(raw) - header_end
    assert actual_bytes == expected_bytes, f"Bad PBM payload {actual_bytes} != {expected_bytes}"
    return data


def verify_viewport(exe: pathlib.Path, viewport: str, out_dir: pathlib.Path) -> None:
    w, h = (int(x) for x in viewport.split("x"))

    # 1. Cold boot on Launcher -> kFullClean (3) with crisp rendered tiles
    boot = run_sim(exe, viewport, "", out_dir / f"launcher_{viewport}.pbm")
    assert boot["viewport"] == viewport
    assert boot["activeApp"] == 0, f"Expected Launcher (0), got {boot}"
    assert boot["lastMode"] == 3, f"Expected kFullClean (3) on boot, got {boot}"
    assert boot["inkPixels"] > 200, f"Launcher appears blank: {boot}"

    # 2. Single focus step on Launcher -> kPartialRect (1) with 8px-aligned local damage < full area
    focus = run_sim(exe, viewport, "next", out_dir / f"launcher_next_{viewport}.pbm")
    assert focus["activeApp"] == 0
    assert focus["lastMode"] == 1, f"Expected local kPartialRect (1) on focus move, got {focus}"
    dx, dy, dw, dh = focus["lastDirty"]
    assert dx % 8 == 0 and dy % 8 == 0, f"Dirty rect not 8px aligned: {focus['lastDirty']}"
    assert dw * dh < w * h, f"Focus move damaged full screen instead of local tiles: {focus}"
    assert focus["frameHash"] != boot["frameHash"], "Focus move produced identical frame!"

    # 3. Files (Simple root) -> Internal Storage -> /books -> ActionSheet on welcome.txt -> Open -> Reader
    reader_p1 = run_sim(exe, viewport, "confirm,confirm,confirm,confirm,confirm", out_dir / f"reader_{viewport}.pbm")
    assert reader_p1["activeApp"] == 1, f"Expected Reader (1), got {reader_p1}"
    assert reader_p1["inkPixels"] > 150, f"Reader page appears blank: {reader_p1}"

    # 3b. Reader menu overlay (summary and six-tile dock) renders distinct pixels on top of Reader
    reader_menu = run_sim(exe, viewport, "confirm,confirm,confirm,confirm,confirm,confirm", out_dir / f"reader_menu_{viewport}.pbm")
    assert reader_menu["activeApp"] == 1, f"Expected Reader (1) under menu overlay, got {reader_menu}"
    assert reader_menu["frameHash"] != reader_p1["frameHash"], "Reader menu overlay did not change frame!"

    closed = run_sim(exe, viewport, "confirm,confirm,confirm,confirm,confirm,confirm,back",
                     out_dir / f"reader_closed_{viewport}.pbm")
    assert closed["frameHash"] == reader_p1["frameHash"], "Menu dismissal left stale pixels"

    # 4. Utility apps (Clock, Weather, Transfer, Settings) render distinct valid frames
    seen_hashes = {boot["frameHash"], reader_p1["frameHash"]}
    for app_cmd, expected_id in (
        ("app:clock", 3),
        ("app:weather", 4),
        ("app:transfer", 5),
        ("app:settings", 6),
    ):
        st = run_sim(exe, viewport, app_cmd, out_dir / f"{app_cmd.split(':')[1]}_{viewport}.pbm")
        assert st["activeApp"] == expected_id, f"{app_cmd}: {st}"
        assert st["inkPixels"] > 150, f"{app_cmd} appears blank: {st}"
        assert st["frameHash"] not in seen_hashes, f"{app_cmd} duplicate frame hash!"
        seen_hashes.add(st["frameHash"])

    # 5. Settings subpages: Hardware Info and Software Info replace old Device Info dialog
    settings_root = run_sim(exe, viewport, "app:settings", out_dir / f"settings_root_{viewport}.pbm")
    for page_cmd, name in (("settings:hw", "hw_info"), ("settings:sw", "sw_info")):
        st = run_sim(exe, viewport, page_cmd, out_dir / f"{name}_{viewport}.pbm")
        assert st["activeApp"] == 6, f"{page_cmd}: expected Settings (6), got {st}"
        assert st["inkPixels"] > 150, f"{page_cmd} appears blank: {st}"
        assert st["frameHash"] not in seen_hashes, f"{page_cmd} duplicate frame hash!"
        assert st["frameHash"] != settings_root["frameHash"], f"{page_cmd} did not render a subpage"
        seen_hashes.add(st["frameHash"])

    print(f"[SIM] {viewport}: OK (7 screens + hw/sw info pages + local partial dirty rect verified)")


def main() -> int:
    if len(sys.argv) < 2:
        print("Usage: python tools/check_sim.py <path/to/native_sim/program>", file=sys.stderr)
        return 2
    exe = pathlib.Path(sys.argv[1]).resolve()
    if not exe.is_file():
        print(f"[SIM] Simulator binary not found: {exe}", file=sys.stderr)
        return 1

    out_dir = exe.parent / "sim_checks"
    out_dir.mkdir(parents=True, exist_ok=True)

    verify_viewport(exe, "296x128", out_dir)
    verify_viewport(exe, "400x300", out_dir)

    # Also write default preview artifact at firmware/sim_preview.pbm for CI upload
    preview = pathlib.Path(__file__).resolve().parent.parent / "firmware" / "sim_preview.pbm"
    run_sim(exe, "296x128", "", preview)
    print(f"[SIM] All dual-resolution checks passed! Preview saved to {preview.name}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
