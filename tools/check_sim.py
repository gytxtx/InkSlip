"""Validate actual simulator output and page transitions without touching user books."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def check_encoding(program, book):
    text = "Chapter 1\r\n你好，InkSlip!\n" + "Chapter 2\r\n正文\n" * 10

    def run(data, commands):
        book.write_bytes(data)
        result = subprocess.run(
            [program, "--book", book, "--interactive"], cwd=book.parent, check=True,
            input="\n".join(commands + ["QUIT", ""]), timeout=20, text=True, capture_output=True,
        )
        frames = [json.loads(line) for line in result.stdout.splitlines()]
        assert len(frames) == len(commands) + 1
        return frames

    open_book = ["RIGHT_LONG"]
    info = ["RIGHT_LONG", "RIGHT_SHORT", "RIGHT_SHORT", "RIGHT_LONG", "RIGHT_SHORT", "RIGHT_LONG"]
    toc = ["RIGHT_LONG", "RIGHT_LONG"]
    reference = run(text.encode("utf-8"), open_book + toc)
    assert reference[-1]["page"] == 3
    for codec, bom, choice in (("utf-16-le", b"\xff\xfe", 2), ("utf-16-be", b"\xfe\xff", 3)):
        data = text.encode(codec)
        auto = run(bom + data, open_book + toc)
        manual = run(data, open_book + ["MID_SHORT"] + info + ["RIGHT_SHORT"] * choice + ["RIGHT_LONG"] + toc)
        assert manual[1]["fb"] != manual[2]["fb"]  # Dismiss the binary warning.
        assert manual[8]["page"] == 11 and manual[8]["focus"] == 0
        assert manual[-4]["focus"] == choice
        for frames in (auto, manual):
            assert frames[-3]["page"] == 1 and frames[-1]["page"] == 3
            # Compare only the body. Raw byte progress in the status bar can differ.
            assert frames[-3]["fb"][:37*100*2] == reference[1]["fb"][:37*100*2]
            assert frames[-1]["fb"] == reference[-1]["fb"]
    print("Validated UTF-16 LE/BE auto and manual selection, warning dismissal, body and TOC.")


def main():
    program = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        book = root / "example.txt"
        book.write_text("".join(f"Chapter {i}\nLine {i}.\n" for i in range(100)), encoding="utf-8")
        args = [program, "--book", book]
        subprocess.run(args, cwd=root, check=True, timeout=20)
        # Home starts focused on Resume bar (5) when a book is open.
        # (cmd, expectedPage, expectedPortrait)
        commands = [
            ("RIGHT_LONG", 1, False),    # 1: Enter Reader (page 1)
            ("RIGHT_SHORT", 1, False),   # 2: Turn to page 2
            ("RIGHT_LONG", 4, False),    # 3: Open Reader Menu
            ("MID_LONG", 1, False),      # 4: Close Menu -> Reader
            ("MID_LONG", 2, False),      # 5: Enter Library
            ("MID_HOLD2S", 0, False),    # 6: Home (focus 5 = Resume)
            ("RIGHT_SHORT", 0, False),   # 7: Focus 0 = Files
            ("RIGHT_SHORT", 0, False),   # 8: Focus 1 = Clock
            ("RIGHT_LONG", 6, False),    # 9: Enter Clock
            ("RIGHT_SHORT", 7, False),   # 10: Clock <-> Weather short-press toggle
            ("MID_SHORT", 6, False),     # 11: Weather <-> Clock short-press toggle
            ("MID_HOLD2S", 0, False),    # 12: Home (focus 5 = Resume)
            ("RIGHT_LONG", 1, False),    # 13: Enter Reader
            ("RIGHT_LONG", 4, False),    # 14: Open Reader Menu
            ("RIGHT_SHORT", 4, False),   # 15: Focus Jump
            ("RIGHT_LONG", 10, False),   # 16: Enter Jump (item 0 = Progress Slider)
            ("RIGHT_LONG", 10, False),   # 17: Enter interactive progress scrubber
            ("MID_SHORT", 10, False),    # 18: Wrap 0% -> 100%
            ("RIGHT_LONG", 1, False),    # 19: Confirm jump -> Reader
            ("RIGHT_LONG", 4, False),    # 20: Open Reader Menu
            ("RIGHT_SHORT", 4, False),   # 21: Focus Jump
            ("RIGHT_SHORT", 4, False),   # 22: Focus Reader Layout
            ("RIGHT_LONG", 5, False),    # 23: Enter Reader Layout (landscape)
            ("RIGHT_LONG", 5, True),     # 24: Toggle Orientation -> portrait stays inline!
            ("MID_LONG", 1, True),       # 25: Back to Reader (portrait 128x296)
            ("RIGHT_LONG", 4, True),     # 26: Open Reader Menu in portrait (drawer!)
            ("MID_HOLD2S", 0, False),    # 27: Home snaps back to landscape (296x128)
        ]
        result = subprocess.run(
            args + ["--interactive"], cwd=root, check=True, timeout=20,
            input="".join(cmd + "\n" for cmd, _, _ in commands) + "QUIT\n",
            text=True, capture_output=True,
        )
        frames = [json.loads(line) for line in result.stdout.splitlines()]
        assert len(frames) == 1 + len(commands)
        for i, (_, expected, portrait) in enumerate([("boot", 0, False)] + commands):
            frame = frames[i]
            assert frame["page"] == expected, (i, frame["page"], expected)
            w, h = frame["w"], frame["h"]
            assert (w, h) == ((128, 296) if portrait else (296, 128)), (i, w, h, portrait)
            assert len(bytes.fromhex(frame["fb"])) == 4736
            x, y, dw, dh = frame["dirty"]
            assert min(x, y, dw, dh) >= 0 and x + dw <= w and y + dh <= h
        for name, index in (("preview", 0), ("reader", 1), ("reader_p2", 2),
                            ("menu", 3), ("library", 5), ("clock", 9)):
            pbm = (root / f"sim_{name}.pbm").read_bytes()
            assert pbm.startswith(b"P4\n296 128\n") and len(pbm.split(b"\n", 2)[2]) == 4736
            assert pbm.split(b"\n", 2)[2] == bytes(b ^ 255 for b in bytes.fromhex(frames[index]["fb"])), name
        assert frames[1]["fb"] != frames[2]["fb"]
        check_encoding(program, book)
        print("Validated 6 PBM snapshots and 28 frames including portrait inline menu, clock/weather toggle, and scrubber jumps.")


if __name__ == "__main__":
    main()
