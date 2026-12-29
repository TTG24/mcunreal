#!/usr/bin/env python3
"""Makes one of the files of the game."""
import os
import struct
import sys

from PIL import Image

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(REPO, "Content", "MCUnreal", "Textures", "mcitems.png")
OUT_DIR = os.path.join(REPO, "Content", "MCUnreal", "Textures", "entity")
OUT = os.path.join(OUT_DIR, "items.raw")

# GItemAtlasWidth / GItemAtlasHeight — MCItemIcons.generated.h
EXPECT_W, EXPECT_H = 512, 2048


def main():
    if not os.path.isfile(SRC):
        print(f"FAIL: missing {SRC}", file=sys.stderr)
        return 1
    im = Image.open(SRC)
    if im.mode != "RGBA":
        im = im.convert("RGBA")
    w, h = im.size
    if (w, h) != (EXPECT_W, EXPECT_H):
        print(f"FAIL: atlas is {w}x{h}, expected {EXPECT_W}x{EXPECT_H} "
              f"(MCItemIcons.generated.h GItemAtlasWidth/Height)", file=sys.stderr)
        return 1
    os.makedirs(OUT_DIR, exist_ok=True)
    raw = struct.pack("<II", w, h) + im.tobytes()
    with open(OUT, "wb") as f:
        f.write(raw)
    print(f"OK: {OUT} ({w}x{h}, {len(raw)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())