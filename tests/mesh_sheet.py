#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The Mesh UI test's contact sheet: DIR/mesh-*.ppm (tests/mesh_ui_test.c) -> DIR/mesh-sheet-N.png, 6 x 4 screens a
sheet at 1:1, each with its name.  python3 tests/mesh_sheet.py DIR"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw

d = Path(sys.argv[1])
shots = sorted(d.glob("mesh-[0-9]*.ppm"))
COLS, ROWS, W, H = 6, 4, 240, 240 + 16
for s in range(0, len(shots), COLS * ROWS):
    sheet = Image.new("RGB", (COLS * (W + 8) + 8, ROWS * (H + 8) + 8), (40, 40, 44))
    g = ImageDraw.Draw(sheet)
    for i, f in enumerate(shots[s:s + COLS * ROWS]):
        x, y = 8 + (i % COLS) * (W + 8), 8 + (i // COLS) * (H + 8)
        sheet.paste(Image.open(f), (x, y))
        g.text((x + 2, y + 242), f.stem[5:], fill=(220, 220, 220))
    sheet.save(d / f"mesh-sheet-{s // (COLS * ROWS) + 1}.png")
print(len(shots), "screens")
