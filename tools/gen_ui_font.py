#!/usr/bin/env python3
"""
Backwards-compatible wrapper around tools/gen_builtin_fonts.py.
Regenerates the shared Fusion Pixel 12px font. Use --no-full for UI strings only.
"""

import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from gen_builtin_fonts import main

if __name__ == "__main__":
    sys.exit(main())
