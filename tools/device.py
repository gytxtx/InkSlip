"""InkSlip esp8266 service operations. Requires esptool 5.x and PlatformIO."""
import argparse
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "firmware/.pio/build/esp8266"
PACKAGES = Path(os.getenv("PLATFORMIO_PACKAGES_DIR", Path.home() / ".platformio/packages"))
SIZE, SECTOR = 0x400000, 4096
FS_START, FS_END = 0x200000, 0x3FA000
APP_MAX = 1044464  # conservative esp12e project limit, including eboot
BLOCK, PAGE = 8192, 256


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def ota_space(current, candidate):
    def aligned(n):
        return (n + SECTOR - 1) // SECTOR * SECTOR
    free = FS_START - aligned(current)
    require(0 < current <= APP_MAX and 0 < candidate <= APP_MAX and aligned(candidate) <= free,
            "invalid image or OTA overlap")
    return free


def firmware():
    nm = PACKAGES / "toolchain-xtensa/bin/xtensa-lx106-elf-nm"
    symbols = subprocess.check_output([nm, BUILD / "firmware.elf"], text=True)
    for key, value in dict(start=0x40200000 + FS_START, end=0x40200000 + FS_END,
                           block=BLOCK, page=PAGE).items():
        require(f"{value:08x} A _FS_{key}" in symbols.splitlines(), "unexpected linked FS geometry")
    data = (BUILD / "firmware.bin").read_bytes()
    require(data[:4] == bytes.fromhex("e902024f") and data[4096] == 0xe9,
            "expected 4M DIO 80MHz eboot + application")
    length, crc = struct.unpack_from("<II", data, 0x1010)
    # Use the installed Core's own eboot CRC algorithm.
    import runpy
    elf2bin = runpy.run_path(str(PACKAGES / "framework-arduinoespressif8266/tools/elf2bin.py"))
    require(length == len(data) and
            crc == elf2bin["crc8266"](data[:0x1010] + bytes(8) + data[0x1018:]), "bad eboot CRC")
    print("BIN", length, "OTA staging", ota_space(length, APP_MAX), "SHA256", digest(data))
    return data


def filesystem():
    tool = PACKAGES / "tool-mklittlefs/mklittlefs"
    BUILD.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "data"
        font = root / "usr/fonts/fusion12.rfnt"
        subprocess.run([sys.executable, ROOT / "tools/gen_builtin_fonts.py", "--rfnt-only",
                        "--rfnt-charset", "full", "--rfnt-out", font], check=True)
        books = root / "books"
        books.mkdir()
        (books / "welcome.txt").write_text("InkSlip v2\n" + "".join(
            f"Chapter {i}\n第 {i} 章  阅读测试\nInkSlip v2  Page test 0123456789\n" * 3
            for i in range(1, 13)), encoding="utf-8")
        out = BUILD / "littlefs.bin"
        opts = ["-b", str(BLOCK), "-p", str(PAGE), "-s", str(FS_END - FS_START)]
        subprocess.run([tool, "-c", root, *opts, out], check=True)
        check = Path(tmp) / "check"
        check.mkdir()
        subprocess.run([tool, "-u", "check", *opts, out], cwd=tmp, check=True)
        for path in root.rglob("*"):
            if path.is_file():
                require(path.read_bytes() == (check / path.relative_to(root)).read_bytes(),
                        "resource roundtrip failed")
        data = out.read_bytes()
        require(len(data) == FS_END - FS_START and b"littlefs" in data[:64], "bad FS image")
        out.with_suffix(".sha256").write_text(digest(data), encoding="ascii")
        print("LittleFS", len(data), "SHA256", digest(data))
        return data


def packaged_filesystem():
    data = (BUILD / "littlefs.bin").read_bytes()
    expected = (BUILD / "littlefs.sha256").read_text(encoding="ascii").strip()
    require(len(data) == FS_END - FS_START and b"littlefs" in data[:64]
            and digest(data) == expected, "regenerate images before uploading")
    return data


def digest(data):
    return hashlib.sha256(data).hexdigest()


def verified_backup(folder, mac, fid):
    meta = json.loads((folder / "device.json").read_text())
    data = (folder / "original.bin").read_bytes()
    require(meta["mac"] == mac and meta["flash_id"] == fid and meta["size"] == len(data) == SIZE
            and digest(data) == meta["sha256"] and data == (folder / "repeat.bin").read_bytes(),
            "backup identity, size, digest or duplicate mismatch")
    return data


def backup(esp, info):
    import esptool
    folder = ROOT / "backups" / info["mac"].replace(":", "") / dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    folder.mkdir(parents=True)
    print(folder)
    for name in ("original.bin", "repeat.bin"):
        data = esptool.read_flash(esp, 0, SIZE, no_progress=True)
        require(len(data) == SIZE, "short read")
        (folder / name).write_bytes(data)
    info.update(sha256=digest(data), header=data[:4].hex())
    (folder / "device.json").write_text(json.dumps(info, indent=2))
    verified_backup(folder, info["mac"], info["flash_id"])
    cmd = f'python tools/device.py restore --port {info["port"]} --mac {info["mac"]} --backup "{folder}"'
    (folder / "RESTORE.txt").write_text(
        "Private full SPI flash. Verify port and MAC first. From repo root run:\n" + cmd +
        "\nReplaces ALL internal flash. Never restore only the old filesystem.", encoding="utf-8")
    print("Verified SHA256", info["sha256"])


def monitor(port, seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        line = port.readline()
        if line:
            print(line.decode("ascii", "replace").rstrip(), flush=True)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("action", choices=["device-info", "monitor", "backup", "erase", "restore",
                                      "flash", "factory-reset", "upload-filesystem", "deploy", "images"])
    p.add_argument("--port")
    p.add_argument("--mac", type=str.lower)
    p.add_argument("--backup", type=Path)
    p.add_argument("--seconds", type=int, default=15)
    args = p.parse_args()
    op = args.action
    if op != "images" and not args.port:
        p.error("--port required")
    if op == "monitor":
        import serial
        with serial.Serial(port=None, baudrate=74880, timeout=0.3) as port:
            port.dtr = port.rts = False
            port.port = args.port
            port.open()
            monitor(port, args.seconds)
        return
    if op not in ("device-info", "images") and not args.mac:
        p.error("--mac required")
    if op in ("erase", "restore", "deploy", "factory-reset", "upload-filesystem") and not args.backup:
        p.error("--backup directory required")
    images = []
    if op in ("images", "flash", "deploy"):
        images.append((0, firmware()))
    if op == "upload-filesystem":
        images.append((FS_START, packaged_filesystem()))
    if op in ("images", "deploy", "factory-reset"):
        images.append((FS_START, filesystem()))
    if op == "images":
        packaged_filesystem()
        return
    import esptool as e
    esp = e.detect_chip(args.port)
    mac = bytes(esp.read_mac()).hex(":")
    xtal = esp.get_crystal_freq()
    require(esp.CHIP_NAME == "ESP8266" and xtal == 26 and (not args.mac or args.mac == mac),
            "wrong target")
    esp = esp.run_stub()
    esp.change_baud(460800)
    e.attach_flash(esp)
    fid = esp.flash_id()
    require(fid == 0x164020, "unexpected flash ID or size")
    info = dict(mac=mac, port=args.port, chip="ESP8266EX", xtal=xtal, flash_id=fid, size=SIZE,
                utc=dt.datetime.now(dt.timezone.utc).isoformat())
    print(info)
    if op == "device-info":
        header = e.read_flash(esp, 0, 4, no_progress=True)
        print("header", header.hex(), "4MiB DIO 80MHz" if header == bytes.fromhex("e902024f") else "")
        return
    if op == "backup":
        backup(esp, info)
        return
    if args.backup:
        raw = verified_backup(args.backup, mac, fid)
        if op == "restore":
            images = [(0, raw)]
        elif op in ("deploy", "erase", "factory-reset", "upload-filesystem"):
            require(esp.flash_md5sum(0, SIZE) == hashlib.md5(raw).hexdigest(),
                    "device changed since backup, take a fresh backup")
        if op in ("deploy", "erase"):
            e.erase_flash(esp)
            require(esp.flash_md5sum(0, SIZE) == hashlib.md5(b"\xff" * SIZE).hexdigest(),
                    "full-chip blank check failed")
            print("PASS erase-flash, 4 MiB all FF (stub MD5)")
            if op == "erase":
                return
    e.write_flash(esp, images, no_progress=True)
    e.verify_flash(esp, images)
    print("PASS verify-flash")
    # Keep this handle open through reset to capture the ROM log.
    port = esp._port
    port.baudrate = 74880
    port.timeout = 0.3
    port.reset_input_buffer()
    e.reset_chip(esp)
    monitor(port, args.seconds)


if __name__ == "__main__":
    main()
