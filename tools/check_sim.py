"""Validate actual simulator output and page transitions without touching user books."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    program = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        book = root / "example.txt"
        book.write_text("".join(f"Chapter {i}\nLine {i}.\n" for i in range(100)), encoding="utf-8")
        args = [program, "--book", book]
        subprocess.run(args, cwd=root, check=True, timeout=20)
        commands = [
            ("MID_SHORT", 0), ("RIGHT_LONG", 1), ("RIGHT_SHORT", 1),
            ("RIGHT_LONG", 4), ("MID_LONG", 1), ("MID_LONG", 2),
            ("MID_HOLD2S", 0), ("RIGHT_SHORT", 0), ("RIGHT_LONG", 6),
            ("MID_HOLD2S", 0), ("MID_SHORT", 0), ("RIGHT_LONG", 1),
            ("RIGHT_LONG", 4), ("RIGHT_SHORT", 4), ("RIGHT_LONG", 10),
            ("MID_SHORT", 10), ("RIGHT_LONG", 1),
            ("RIGHT_LONG", 4), ("RIGHT_SHORT", 4), ("RIGHT_SHORT", 4),
            ("RIGHT_LONG", 5), ("RIGHT_LONG", 5), ("MID_LONG", 1),
            ("MID_HOLD2S", 0),
        ]
        result = subprocess.run(
            args + ["--interactive"], cwd=root, check=True, timeout=20,
            input="".join(cmd + "\n" for cmd, _ in commands) + "QUIT\n",
            text=True, capture_output=True,
        )
        frames = [json.loads(line) for line in result.stdout.splitlines()]
        assert len(frames) == 1 + len(commands)
        for i, (_, expected) in enumerate([("boot", 0)] + commands):
            frame = frames[i]
            assert frame["page"] == expected, (i, frame["page"], expected)
            w, h = frame["w"], frame["h"]
            assert (w, h) == ((128, 296) if i == 23 else (296, 128)), (i, w, h)
            assert len(bytes.fromhex(frame["fb"])) == 4736
            x, y, dw, dh = frame["dirty"]
            assert min(x, y, dw, dh) >= 0 and x + dw <= w and y + dh <= h
        for name, index in (("preview", 0), ("reader", 2), ("reader_p2", 3),
                            ("menu", 4), ("library", 6), ("clock", 9)):
            pbm = (root / f"sim_{name}.pbm").read_bytes()
            assert pbm.startswith(b"P4\n296 128\n") and len(pbm.split(b"\n", 2)[2]) == 4736
            assert pbm.split(b"\n", 2)[2] == bytes(b ^ 255 for b in bytes.fromhex(frames[index]["fb"])), name
        assert frames[2]["fb"] != frames[3]["fb"]
        print("Validated 6 PBM snapshots and 25 frames including portrait and percentage jumps.")


if __name__ == "__main__":
    main()
