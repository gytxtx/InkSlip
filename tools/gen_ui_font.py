#!/usr/bin/env python3
"""
Backwards-compatible wrapper around tools/gen_builtin_fonts.py.
Regenerates both the 12px UI CJK font and (unless --no-full is set) the 16px full CJK font.
"""

import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from gen_builtin_fonts import main

if __name__ == "__main__":
    sys.exit(main())
