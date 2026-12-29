#!/usr/bin/env python3
"""P4F — bake the item atlas to the entity .raw vertex-color format.

Input:  Content/MCUnreal/Textures/mcitems.png   (512x2048 RGBA, imported atlas;
        runtime UTexture2D sampling is black in -game per P4 E1 bisect #4, so the
        item-entity billboard bakes CPU pixels exactly like entity mobs do).
Output: Content/MCUnreal/Textures/entity/items.raw
        Format identical to Tools/build_entity_textures.py: struct.pack("<II", w, h)
        little-endian W/H header, then W*H RGBA8 rows top-to-bottom (PIL tobytes).
        Consumed by MCEntityActor GetEntityTexBake("items") — same loader path.

Item rects come from Source/mcunreal/Public/Generated/MCItemIcons.generated.h
(GItemIcons[], atlas 512x2048); the C++ side indexes them directly, this tool
only produces the pixel bake.

Run: python Tools/bake_item_atlas.py   (needs PIL; plain python, NOT -I)
"""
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