#!/usr/bin/env python3
"""Reproducible Flash and static RAM resource budget inspector and CI gate for InkSlip v2."""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import shutil
import subprocess
import sys
from typing import Dict, List, Optional, Tuple


# Default per-target regression ceilings (bytes).
# Derived from actual M2.0 hardware-target builds + documented safety margins in architecture-v2.md.
# Override via CLI flags or update intentionally alongside ADR/budget doc updates.
TARGET_PROFILES: Dict[str, Dict[str, object]] = {
    "esp8266": {
        "toolchain_dir": "toolchain-xtensa",
        "prefix": "xtensa-lx106-elf-",
        "flash_limit": 1044464,      # 1,044,464 B usable sketch slot (4m2m)
        "ram_limit": 81920,          # 80 KB DRAM
        "max_flash_bytes": 678900,   # <= 65% of 1,044,464 B (leaves ~365 KB for M3/M4)
        "max_ram_bytes": 53248,      # <= 65% of 81,920 B (leaves >= 28 KB for 4 KB stack + Wi-Fi/HTTP heap)
        "rodata_in_dram": True,      # On ESP8266 non-PROGMEM .rodata occupies DRAM
    },
    "esp32": {
        "toolchain_dir": "toolchain-xtensa-esp32",
        "prefix": "xtensa-esp32-elf-",
        "flash_limit": 1507328,      # 4 MB dual-OTA app slot
        "ram_limit": 327680,         # 320 KB DRAM
        "max_flash_bytes": 1055130,  # <= 70% of 1,507,328 B
        "max_ram_bytes": 114688,     # <= 35% of 327,680 B
        "rodata_in_dram": False,
    },
    "esp32c3": {
        "toolchain_dir": "toolchain-riscv32-esp",
        "prefix": "riscv32-esp-elf-",
        "flash_limit": 1507328,
        "ram_limit": 327680,
        "max_flash_bytes": 1055130,  # <= 70%
        "max_ram_bytes": 114688,     # <= 35%
        "rodata_in_dram": False,
    },
    "esp32s3": {
        "toolchain_dir": "toolchain-xtensa-esp32s3",
        "prefix": "xtensa-esp32s3-elf-",
        "flash_limit": 1507328,
        "ram_limit": 327680,
        "max_flash_bytes": 1055130,  # <= 70%
        "max_ram_bytes": 114688,     # <= 35%
        "rodata_in_dram": False,
    },
}


def find_tool(env_name: str, tool_name: str) -> Optional[str]:
    profile = TARGET_PROFILES.get(env_name, {})
    prefix = str(profile.get("prefix", ""))
    tc_dir = str(profile.get("toolchain_dir", ""))

    # 1. Check PlatformIO home packages directory
    pio_home = pathlib.Path.home() / ".platformio" / "packages"
    for suffix in (".exe", ""):
        cand = pio_home / tc_dir / "bin" / f"{prefix}{tool_name}{suffix}"
        if cand.is_file():
            return str(cand)
        # Also search versioned toolchain dirs (e.g. toolchain-xtensa@2.100300.220621)
        if pio_home.is_dir():
            for d in sorted(pio_home.glob(f"{tc_dir}*")):
                c2 = d / "bin" / f"{prefix}{tool_name}{suffix}"
                if c2.is_file():
                    return str(c2)

    # 2. Fall back to PATH
    found = shutil.which(f"{prefix}{tool_name}") or shutil.which(tool_name)
    return found


def parse_size_sections(size_exe: str, elf_path: pathlib.Path) -> Dict[str, int]:
    out = subprocess.check_output([size_exe, "-A", str(elf_path)], text=True)
    sections: Dict[str, int] = {}
    for line in out.splitlines():
        m = re.match(r"^(\.[A-Za-z0-9_.-]+)\s+(\d+)\s+", line.strip())
        if m:
            sections[m.group(1)] = int(m.group(2))
    return sections


def top_ram_symbols(
    objdump_exe: str, elf_path: pathlib.Path, env_name: str, limit: Optional[int]
) -> List[Tuple[int, str, str]]:
    out = subprocess.check_output([objdump_exe, "-t", "-C", str(elf_path)], text=True)
    ram_sections = {".data", ".bss", ".rodata"} if env_name == "esp8266" else {".dram0.data", ".dram0.bss"}
    items: List[Tuple[int, str, str]] = []
    # GNU objdump -t format: "<addr> <7-char flags> <section>\t<hex-size> <symbol>"
    for line in out.splitlines():
        if "\t" not in line:
            continue
        left, right = line.split("\t", 1)
        left_parts = left.split()
        if not left_parts:
            continue
        sec = left_parts[-1]
        if sec not in ram_sections:
            continue
        right_parts = right.strip().split(None, 1)
        if len(right_parts) < 2:
            continue
        try:
            sz = int(right_parts[0], 16)
        except ValueError:
            continue
        if sz == 0:
            continue
        name = right_parts[1].strip()
        if name.startswith(".hidden "):
            name = name[len(".hidden "):].strip()
        items.append((sz, sec, name))
    items.sort(key=lambda t: t[0], reverse=True)
    return items[:limit] if limit is not None else items


def summarize_env(repo_root: pathlib.Path, env_name: str, top_n: int) -> Dict[str, object]:
    build_dir = repo_root / "firmware" / ".pio" / "build" / env_name
    elf_path = build_dir / "firmware.elf"
    bin_path = build_dir / "firmware.bin"
    if not elf_path.is_file():
        raise FileNotFoundError(f"ELF not found for {env_name}: {elf_path} (run `pio run -e {env_name}` first)")

    size_exe = find_tool(env_name, "size")
    if not size_exe:
        raise RuntimeError(f"Could not locate size tool for {env_name}")
    sections = parse_size_sections(size_exe, elf_path)

    profile = TARGET_PROFILES[env_name]
    if env_name == "esp8266":
        text_iram = sections.get(".text", 0) + sections.get(".text1", 0)
        text_flash = sections.get(".irom0.text", 0)
        text_total = text_iram + text_flash
        rodata = sections.get(".rodata", 0)
        data = sections.get(".data", 0)
        bss = sections.get(".bss", 0)
        # Matches PlatformIO ESP8266 memory accounting: DRAM = .data + .rodata + .bss
        static_ram = data + rodata + bss
    else:
        text_iram = sections.get(".iram0.text", 0) + sections.get(".iram0.vectors", 0)
        text_flash = sections.get(".flash.text", 0)
        text_total = text_iram + text_flash
        rodata = sections.get(".flash.rodata", 0) + sections.get(".flash.appdesc", 0)
        data = sections.get(".dram0.data", 0)
        bss = sections.get(".dram0.bss", 0)
        static_ram = data + bss

    flash_bytes = bin_path.stat().st_size if bin_path.is_file() else (text_total + rodata + data)

    top_syms: List[Tuple[int, str, str]] = []
    oversized_data: List[Tuple[int, str]] = []
    objdump_exe = find_tool(env_name, "objdump")
    if objdump_exe:
        all_ram = top_ram_symbols(objdump_exe, elf_path, env_name, None)
        top_syms = all_ram[:top_n] if top_n > 0 else []
        if env_name == "esp8266":
            # Guard ADR-0011: large (>1024 B) InkSlip buffers must reside in .bss, not .data.
            for sz, sec, name in all_ram:
                if sec == ".data" and sz > 1024:
                    oversized_data.append((sz, name))

    return {
        "env": env_name,
        "flash_bytes": flash_bytes,
        "flash_limit": profile["flash_limit"],
        "flash_budget": profile["max_flash_bytes"],
        "static_ram_bytes": static_ram,
        "ram_limit": profile["ram_limit"],
        "ram_budget": profile["max_ram_bytes"],
        "sections": {
            "text_total": text_total,
            "text_iram": text_iram,
            "text_flash": text_flash,
            "rodata": rodata,
            "data": data,
            "bss": bss,
        },
        "raw_sections": sections,
        "oversized_data_symbols": [{"bytes": sz, "name": nm} for sz, nm in oversized_data],
        "top_ram_symbols": [{"bytes": sz, "type": st, "name": nm} for sz, st, nm in top_syms],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Inspect and verify InkSlip v2 Flash & static RAM budgets.")
    parser.add_argument("envs", nargs="+", choices=sorted(TARGET_PROFILES.keys()), help="PlatformIO env(s) to inspect")
    parser.add_argument("--check", action="store_true", help="Fail with exit code 1 if any budget is exceeded")
    parser.add_argument("--top", type=int, default=0, help="Show top N static RAM (.data/.bss) symbols")
    parser.add_argument("--json", action="store_true", help="Emit JSON output")
    args = parser.parse_args()

    repo_root = pathlib.Path(__file__).resolve().parent.parent
    results: List[Dict[str, object]] = []
    failed = False

    for env_name in args.envs:
        info = summarize_env(repo_root, env_name, args.top)
        results.append(info)

        flash_ok = int(info["flash_bytes"]) <= int(info["flash_budget"])
        ram_ok = int(info["static_ram_bytes"]) <= int(info["ram_budget"])
        bss_ok = len(info["oversized_data_symbols"]) == 0
        info["pass"] = flash_ok and ram_ok and bss_ok
        if args.check and not info["pass"]:
            failed = True

    if args.json:
        print(json.dumps(results, indent=2))
    else:
        for r in results:
            sec = r["sections"]
            flash_b = int(r["flash_bytes"])
            flash_lim = int(r["flash_limit"])
            flash_bud = int(r["flash_budget"])
            ram_b = int(r["static_ram_bytes"])
            ram_lim = int(r["ram_limit"])
            ram_bud = int(r["ram_budget"])
            status = "PASS" if r["pass"] else "FAIL"
            print(
                f"[BUDGET] {r['env']:8s} {status} | "
                f"Flash {flash_b:7d} / {flash_lim:7d} ({100.0 * flash_b / flash_lim:5.1f}%, budget {flash_bud}) | "
                f"RAM {ram_b:6d} / {ram_lim:6d} ({100.0 * ram_b / ram_lim:5.1f}%, budget {ram_bud})"
            )
            print(
                f"         sections: .text={sec['text_total']} (iram={sec['text_iram']}, flash={sec['text_flash']}) "
                f".rodata={sec['rodata']} .data={sec['data']} .bss={sec['bss']}"
            )
            bad_data = r["oversized_data_symbols"]
            if bad_data:
                print("         ERROR: oversized symbols (>1024 B) in .data (violates ADR-0011 .bss rule):")
                for s in bad_data:
                    print(f"           {s['bytes']:6d} B  [.data]  {s['name']}")
            syms = r["top_ram_symbols"]
            if syms:
                print("         top static RAM symbols:")
                for s in syms:
                    print(f"           {s['bytes']:6d} B  [{s['type']}]  {s['name']}")

    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
