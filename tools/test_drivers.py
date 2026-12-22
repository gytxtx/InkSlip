"""Run the ESP8266 driver implementations on the host with deterministic device fakes."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class DriverTests(unittest.TestCase):
    def test_esp8266_drivers(self):
        root = Path(__file__).resolve().parents[1]
        fw = root / "firmware"
        test = root / "tools" / "driver_tests"
        sources = [
            "src/drivers/bus_manager.cpp", "src/drivers/input_driver.cpp",
            "src/drivers/sensor_driver.cpp", "src/drivers/vfs_sd.cpp",
            "src/net/wifi_manager.cpp", "src/panels/panel_il3820.cpp", "lib/services/telemetry.cpp",
            "lib/input/key_state_machine.cpp", "lib/input/keymap.cpp", "lib/gfx/canvas.cpp",
            "lib/vfs/mount_table.cpp", "lib/vfs/partition_table.cpp",
        ]
        with tempfile.TemporaryDirectory() as out:
            exe = Path(out) / ("drivers.exe" if os.name == "nt" else "drivers")
            subprocess.run([
                os.environ.get("CXX", "g++"), "-std=c++17", "-DFIRMWARE_TARGET_ESP8266",
                "-DINKSLIP_BOARD_ESP8266_GDEM029A01", "-DUSE_BLOCK_DEVICE_INTERFACE=1",
                f"-I{test}", "-Isrc",
                *[f"-Ilib/{d}" for d in ("core", "input", "services", "gfx", "vfs")],
                *sources, test / "main.cpp", "-o", exe,
            ], cwd=fw, check=True)
            subprocess.run([exe], check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
