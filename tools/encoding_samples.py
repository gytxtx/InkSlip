"""Create a small offline TXT acceptance kit without writing to a reader."""
import argparse
import codecs
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile


def samples() -> dict[str, bytes]:
    book = "".join(
        f"第{chapter}章 山间来信\r\n"
        + "".join(f"{chapter:02}-{line:02} 山路弯弯，松林里传来鸟鸣。\r雨过天晴。\n"
                  for line in range(1, 21))
        for chapter in range(1, 9)
    )
    utf8 = book.encode()
    le = book.encode("utf-16-le")
    be = book.encode("utf-16-be")
    return {
        "reader/utf8.txt": utf8,
        "reader/bom8.txt": codecs.BOM_UTF8 + utf8,
        "reader/bom-le.txt": codecs.BOM_UTF16_LE + le,
        "reader/bom-be.txt": codecs.BOM_UTF16_BE + be,
        "reader/manual-le.txt": le,
        "reader/manual-be.txt": be,
        "reader/split.txt": codecs.BOM_UTF16_LE + ("A" * 126 + "𠀀B\r\nEnd").encode("utf-16-le"),
        "reader/truncated.txt": b"Start\xff\r\nEnd\xf0\x9f",
        "reader/binary.txt": b"\0\x01\x02\x03" * 32,
        "reader/utf32.txt": codecs.BOM_UTF32_LE + "Test".encode("utf-32-le"),
        "web/gbk.txt": book.encode("gbk"),
        "web/gb18030.txt": (book + "𠀀End").encode("gb18030"),
        "web/big5.txt": "第一章 繁體中文\r\n山間來信".encode("big5"),
        "web/split-crlf.txt": (b"0123456789\n" * 5957) + b"abcdefgh\r\nEnd",
        "web/late-error.txt": (b"0123456789\n" * 5958) + b"\xff",
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    output = parser.parse_args().output
    with ZipFile(output, "x", compression=ZIP_DEFLATED) as archive:
        for filename, content in samples().items():
            archive.writestr(filename, content)
    print(output.resolve())
