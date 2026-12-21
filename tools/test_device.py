"""Host-only checks. No serial access."""
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import device


class DeviceTests(unittest.TestCase):
    def test_ota_boundaries(self):
        self.assertEqual(device.ota_space(428720, device.APP_MAX), 1667072)
        self.assertGreaterEqual(device.ota_space(device.APP_MAX, device.APP_MAX), device.APP_MAX)
        for size in (-1, 0, device.APP_MAX + 1):
            with self.assertRaises(ValueError):
                device.ota_space(428720, size)
        with patch.object(device, "FS_START", 0x100000):
            self.assertEqual(device.ota_space(0x80000, 0x80000), 0x80000)
            with self.assertRaises(ValueError):
                device.ota_space(0x80001, 0x80000)
        self.assertEqual(device.FS_START % device.BLOCK, 0)
        self.assertEqual(device.FS_END % device.BLOCK, 0)
        self.assertEqual(device.FS_END + 6 * device.SECTOR, device.SIZE)

    def test_backup_identity_and_integrity(self):
        with tempfile.TemporaryDirectory() as path:
            p = Path(path)
            image = bytes(device.SIZE)
            meta = dict(mac="test", flash_id=1, size=device.SIZE, sha256=device.digest(image))
            (p / "device.json").write_text(json.dumps(meta))
            (p / "original.bin").write_bytes(image)
            (p / "repeat.bin").write_bytes(image)
            self.assertEqual(device.verified_backup(p, "test", 1), image)
            for mac, fid in (("other", 1), ("test", 2)):
                with self.assertRaises(ValueError):
                    device.verified_backup(p, mac, fid)
            (p / "repeat.bin").write_bytes(image[:-1])
            with self.assertRaises(ValueError):
                device.verified_backup(p, "test", 1)
            for name in ("repeat.bin", "original.bin"):
                (p / name).write_bytes(image[:-1] + b"x")
            with self.assertRaises(ValueError):
                device.verified_backup(p, "test", 1)


if __name__ == "__main__":
    unittest.main()
