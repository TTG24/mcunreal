#!/usr/bin/env python3
"""P5INV — container screen sprite atlas extractor.

Source textures (G:/minecraftunreal/mc264-data/client-26.4.jar, all measured 256x256
unless noted):
  assets/minecraft/textures/gui/container/inventory.png   survival inventory background
  assets/minecraft/textures/gui/container/generic_54.png  chest (generic_9xN) background
  assets/minecraft/textures/gui/sprites/container/slot/{helmet,chestplate,leggings,boots,shield}.png  16x16
  assets/minecraft/textures/gui/sprites/container/slot_highlight_back.png   24x24
  assets/minecraft/textures/gui/sprites/container/slot_highlight_front.png  24x24
  assets/minecraft/textures/gui/sprites/container/slot.png                  18x18

Crop cites (G:/minecraftunreal/java-src/):
  inv_bg = inventory.png(0,0) 176x166 —
    c264/net/minecraft/client/gui/screens/inventory/InventoryScreen.java extractBackground
    :73-79: graphics.blit(TEXTURED, INVENTORY_LOCATION, xo, yo, 0, 0, imageWidth=176,
    imageHeight=166, 256, 256). Slot frames are BAKED into this texture (pixel-probed:
    (8,84)=(139,139,139) gray frame at main-inventory slot 0 corner, (154,28) result,
    (98,18) craft grid, (8,142) hotbar).
  chest_top_N = generic_54.png(0,0) 176 x (N*18+17) —
    c264/net/minecraft/client/gui/screens/inventory/ContainerScreen.java extractBackground:
    two blits (xo, yo, src 0,0, 176, rows*18+17) and (xo, yo+rows*18+17, src 0,126, 176, 96),
    tex 256x256. rows=3 (generic_9x3, chest single) -> top 176x71; rows=6 (generic_9x6,
    double chest) -> top 176x125. Bottom is always generic_54.png(0,126) 176x96 (the
    player-inventory half). Frame baked: (8,18) gray probe on generic_54.png.
  Armor empty icons 16x16 —
    m264/net/minecraft/world/inventory/InventoryMenu.java :30-34
    EMPTY_ARMOR_SLOT_{HELMET,CHESTPLATE,LEGGINGS,BOOTS,SHIELD} = "container/slot/<name>";
    drawn at (slotX, slotY) 16x16 by c264 SlotWidget.java :70-77 (itemX=getX()+1 =
    slot.x+leftPos, blitSprite(icon, itemX, itemY, 16, 16)).
  slot_highlight_back/front 24x24 —
    c264 SlotWidget.java :31-32 ids "container/slot_highlight_{back,front}";
    blitted at (getX()-3, getY()-3) 24x24 = (slotX-4, slotY-4) — SlotWidget.java :100-106.
  slot.png 18x18 — sprites/container/slot.png; the 18x18 slot cell (SlotWidget widget
    rect = slot.x+leftPos-1, slot.y+topPos-1, 18, 18 — SlotWidget.java :47). Not blitted
    by the survival screens (frames baked in bg) but packed for completeness.

Inventory slot geometry (m264 InventoryMenu.java, container id 0 = CONTAINER_ID :16):
  slot 0    result        (154, 28)   :54  addResultSlot(owner, 154, 28)
  slots 1-4 craft grid    (98,18)+(col*18,row*18)  :55 addCraftingGridSlots(98,18);
           placement AbstractCraftingMenu.java addCraftingGridSlots :29-35
           (left + x*18, top + y*18), slot = x + y*width -> 1:(98,18) 2:(116,18)
           3:(98,36) 4:(116,36)
  slots 5-8 armor         x=8, y=8+i*18  :57-61
           `new ArmorSlot(inventory, owner, slot, 39 - i, 8, 8 + i * 18, emptyIcon)`;
           ArmorSlot.java:18-31 ctor (inventory, owner, slot, slotIndex, x, y, emptyIcon)
           -> slotIndex = 39-i (PlayerInventory armor indices: HEAD=39 CHEST=38 LEGS=37
           FEET=36, SLOT_IDS :47), x = 8, y = 8+i*18 ->
           HEAD(8,8) CHEST(8,26) LEGS(8,44) FEET(8,62): left column stacked beside the
           player preview region (xo+26,yo+8)-(xo+75,yo+78) — InventoryScreen.java :76-78.
           Frames baked in inventory.png left column (pixel-probed: gray-139 column
           gx 8..23, segments y 8..23/26..41/44..59/62..77, white separators y=24,42,60;
           preview region gx 26..74 gy 8..77 is OPAQUE BLACK (0,0,0,255) in 26.4 —
           EntityPortraitWidget draws the player model over it, InventoryScreen.java :77).
  slots 9-35 main inv     (8+x*18, 84+y*18)  :63 addStandardInventorySlots(inventory, 8, 84)
           rows=3; cell placement AbstractContainerMenu.java addInventoryExtendedSlots
           :80-86 (left + x*18, top + y*18).
  slots 36-44 hotbar      (8+x*18, 142) — topToHotbar=58 (AbstractContainerMenu.java
           addStandardInventorySlots :88-93: hotbar row at top+58 = 84+58).
  slot 45   offhand       (77, 62)  :64-66 addSlot(new Slot(inventory, 40, 77, 62, ...))

Chest geometry (m264/net/minecraft/world/inventory/ChestMenu.java):
  chest slots (8 + x*18, 18 + y*18), y < rows — :56,:61-67;
  inventory half top = 18 + rows*18 + 13 — :57; addStandardInventorySlots(inv, 8, top) :58.

Atlas: POT 512xN, BLEED=1 outward edge-replicated gutter + GAP=2, shelf pack
(build_item_icons.py scheme :526-565).

Emits:
  Content/MCUnreal/Textures/mccontainers.png
  Source/mcunreal/Public/Generated/MCContainerSprites.generated.h

Re-runnable: PYTHONIOENCODING=utf-8 python Tools/build_container_sprites.py
"""
import os
import sys
import zipfile

from PIL import Image

JAR = r"G:/minecraftunreal/mc264-data/client-26.4.jar"
REPO = r"G:/minecraftunreal/mcunreal"
OUT_H = os.path.join(REPO, "Source/mcunreal/Public/Generated/MCContainerSprites.generated.h")
OUT_PNG = os.path.join(REPO, "Content/MCUnreal/Textures/mccontainers.png")

BLEED = 1
GAP = 2
AW = 512

INV_BG_JAR = "assets/minecraft/textures/gui/container/inventory.png"
GEN54_JAR = "assets/minecraft/textures/gui/container/generic_54.png"
SPR = "assets/minecraft/textures/gui/sprites/container/"

# (name, jar path, crop x, crop y, w, h, cite)
SPRITES = [
    ("inv_bg",      INV_BG_JAR, 0, 0, 176, 166,
     "inventory.png(0,0) 176x166; InventoryScreen.java extractBackground :73-79"),
    ("chest_top_3", GEN54_JAR,  0, 0, 176, 71,
     "generic_54.png(0,0) 176x(3*18+17)=176x71; ContainerScreen.java extractBackground rows=3"),
    ("chest_top_6", GEN54_JAR,  0, 0, 176, 125,
     "generic_54.png(0,0) 176x(6*18+17)=176x125; ContainerScreen.java extractBackground rows=6"),
    ("chest_bottom", GEN54_JAR, 0, 126, 176, 96,
     "generic_54.png(0,126) 176x96; ContainerScreen.java extractBackground second blit src y=126"),
    ("armor_helmet",   SPR + "slot/helmet.png",   0, 0, 16, 16,
     "container/slot/helmet.png 16x16; InventoryMenu.java :30 EMPTY_ARMOR_SLOT_HELMET; SlotWidget.java :77"),
    ("armor_chestplate", SPR + "slot/chestplate.png", 0, 0, 16, 16,
     "container/slot/chestplate.png 16x16; InventoryMenu.java :31; SlotWidget.java :77"),
    ("armor_leggings",  SPR + "slot/leggings.png", 0, 0, 16, 16,
     "container/slot/leggings.png 16x16; InventoryMenu.java :32; SlotWidget.java :77"),
    ("armor_boots",     SPR + "slot/boots.png",   0, 0, 16, 16,
     "container/slot/boots.png 16x16; InventoryMenu.java :33; SlotWidget.java :77"),
    ("armor_shield",    SPR + "slot/shield.png",  0, 0, 16, 16,
     "container/slot/shield.png 16x16; InventoryMenu.java :34 (offhand empty icon :74); SlotWidget.java :77"),
    ("slot_hl_back",  SPR + "slot_highlight_back.png",  0, 0, 24, 24,
     "container/slot_highlight_back.png 24x24; SlotWidget.java :31,:105 (slotX-4,slotY-4)"),
    ("slot_hl_front", SPR + "slot_highlight_front.png", 0, 0, 24, 24,
     "container/slot_highlight_front.png 24x24; SlotWidget.java :32,:105"),
    ("slot_cell",    SPR + "slot.png",  0, 0, 18, 18,
     "sprites/container/slot.png 18x18; SlotWidget.java :47 widget rect 18x18"),
]


def die(msg):
    print("FATAL:", msg)
    sys.exit(1)


def main():
    zf = zipfile.ZipFile(JAR)
    cache = {}
    for name, path, cx, cy, w, h, cite in SPRITES:
        if path not in cache:
            im = Image.open(__import__("io").BytesIO(zf.read(path))).convert("RGBA")
            cache[path] = im
            print(f"loaded {path} {im.width}x{im.height}")
        im = cache[path]
        if im.width != 256 or im.height != 256:
            # slot.png / icons are small; only the two backgrounds must be 256x256
            if path in (INV_BG_JAR, GEN54_JAR):
                die(f"{path} expected 256x256, got {im.width}x{im.height}")
        if cx + w > im.width or cy + h > im.height:
            die(f"{name}: crop ({cx},{cy},{w},{h}) out of bounds for {path} {im.width}x{im.height}")

    # sanity probes: slot frames are baked into the two backgrounds (gray 139,139,139).
    inv = cache[INV_BG_JAR].load()
    for (px, py), what in [((8, 84), "main inv slot0 frame"), ((8, 142), "hotbar slot0 frame"),
                           ((154, 28), "result slot frame"), ((98, 18), "craft grid slot1 frame"),
                           ((16, 16), "armor helmet frame (left column x=8)")]:
        r, g, b, a = inv[px, py]
        if not (a > 0 and abs(r - 139) < 24 and abs(g - 139) < 24 and abs(b - 139) < 24):
            die(f"inventory.png ({px},{py}) expected gray frame ~139, got ({r},{g},{b},{a}) — {what}")
        print(f"probe inventory.png ({px},{py}) = ({r},{g},{b},{a}) OK {what}")
    g54 = cache[GEN54_JAR].load()
    r, g, b, a = g54[8, 18]
    if not (a > 0 and abs(r - 139) < 24):
        die(f"generic_54.png (8,18) expected gray frame ~139, got ({r},{g},{b},{a})")
    print(f"probe generic_54.png (8,18) = ({r},{g},{b},{a}) OK chest slot0 frame")

    # ---- shelf pack (build_item_icons.py scheme :526-565) ----
    crops = {}
    for name, path, cx, cy, w, h, cite in SPRITES:
        im = cache[path].crop((cx, cy, cx + w, cy + h))
        crops[name] = im
    order = sorted(SPRITES, key=lambda s: (-(s[5] + 2 * BLEED), -(s[4] + 2 * BLEED), s[0]))
    need_h = 0
    y = 0
    shelf_h = 0
    x = 0
    for s in order:
        w, h = s[4] + 2 * BLEED, s[5] + 2 * BLEED
        if x + w > AW:
            x = 0
            y += shelf_h + GAP
            shelf_h = 0
        x += w + GAP
        shelf_h = max(shelf_h, h)
    need_h = y + shelf_h
    AH = 512
    while AH < need_h:
        AH *= 2
    print(f"atlas {AW}x{AH}: content rows need {need_h}px")

    atlas = Image.new("RGBA", (AW, AH), (0, 0, 0, 0))
    place = {}
    x = y = shelf_h = 0
    for s in order:
        name, path, cx, cy, w0, h0, cite = s
        im = crops[name]
        w, h = w0 + 2 * BLEED, h0 + 2 * BLEED
        if x + w > AW:
            x = 0
            y += shelf_h + GAP
            shelf_h = 0
        # bleed: outward edge-replicated border (build_item_icons.py scheme)
        px = im.load()
        op = Image.new("RGBA", (w, h))
        opx = op.load()
        for yy in range(h):
            cyy = min(max(yy - BLEED, 0), h0 - 1)
            for xx in range(w):
                cxx = min(max(xx - BLEED, 0), w0 - 1)
                opx[xx, yy] = px[cxx, cyy]
        atlas.paste(op, (x, y))
        place[name] = (x + BLEED, y + BLEED, w0, h0)
        x += w + GAP
        shelf_h = max(shelf_h, h)
    atlas.save(OUT_PNG)
    print(f"wrote {OUT_PNG}")

    # ---- header ----
    L = []
    a = L.append
    a("// GENERATED by Tools/build_container_sprites.py — do not edit by hand.")
    a("// P5INV container screen sprites (survival inventory + generic_9x3/9x6 chest).")
    a("//")
    a("// Source: client-26.4.jar assets/minecraft/textures/gui/container/{inventory,generic_54}.png")
    a("//   (both 256x256 measured) + gui/sprites/container/slot/{helmet,chestplate,leggings,boots,shield}.png")
    a("//   (16x16) + slot_highlight_{back,front}.png (24x24) + slot.png (18x18).")
    a("// Crops + geometry cites: see Tools/build_container_sprites.py docstring")
    a("//   (InventoryScreen.java:73-79, ContainerScreen.java extractBackground, InventoryMenu.java:16-80,")
    a("//   AbstractCraftingMenu.java:29-35, AbstractContainerMenu.java:80-93, ChestMenu.java:56-67,")
    a("//   SlotWidget.java:31-32,47,70-77,100-106).")
    a("// Atlas: POT 512xN, BLEED=1 outward edge-replicated gutter + GAP=2 (build_gui_sprites.py scheme).")
    a("#pragma once")
    a("")
    a('#include "CoreMinimal.h"')
    a("")
    a("namespace MCContainerSprites {")
    a("")
    a(f"static const uint32 GContainerAtlasWidth = {AW};")
    a(f"static const uint32 GContainerAtlasHeight = {AH};")
    a("")
    a("enum EMCContainerSprite")
    a("{")
    for i, (name, path, cx, cy, w, h, cite) in enumerate(SPRITES):
        a(f"\tMC_CSPR_{name.upper()} = {i},")
    a("\tMC_CSPR_COUNT")
    a("};")
    a("")
    a("struct FCContainerSprite")
    a("{")
    a("\tuint32 AtlasX, AtlasY, W, H; // content rect in mccontainers.png (bleed excluded)")
    a("\tfloat U0, V0, U1, V1;        // UV over the full atlas")
    a("};")
    a("")
    a("static const FCContainerSprite GContainerSprites[MC_CSPR_COUNT] = {")
    for name, path, cx, cy, w, h, cite in SPRITES:
        px, py, w0, h0 = place[name]
        u0, v0 = px / AW, py / AH
        u1, v1 = (px + w0) / AW, (py + h0) / AH
        a(f"\t// {cite}")
        a(f"\t{{ {px}, {py}, {w0}, {h0}, {u0:.9f}f, {v0:.9f}f, {u1:.9f}f, {v1:.9f}f }},")
    a("};")
    a("")
    a("inline const FCContainerSprite* GContainerSpriteFor(EMCContainerSprite Id)")
    a("{")
    a("\treturn (uint32(Id) < MC_CSPR_COUNT) ? &GContainerSprites[Id] : nullptr;")
    a("}")
    a("")
    a("// ---- slot geometry (gui px, relative to the 176-wide background origin) ----")
    a("// Survival inventory (container id 0, InventoryMenu.java CONTAINER_ID :16):")
    a("//   result slot 0 (154,28) :54; craft grid 1-4 (98,18)+((c)*18,(r)*18) :55 +")
    a("//   AbstractCraftingMenu.java:29-35; armor 5-8 (8, 8+i*18) left column :57-61 +")
    a("//   ArmorSlot.java:18-31 (slotIndex=39-i, x=8, y=8+i*18);")
    a("//   main 9-35 (8+x*18, 84+y*18) :63 (AbstractContainerMenu.java:80-86);")
    a("//   hotbar 36-44 (8+x*18, 142) top+58 (:88-93); offhand 45 (77,62) :64.")
    a("// Chest (ChestMenu.java): chest slots (8+x*18, 18+y*18) :56,:61-67; inventory half")
    a("//   top = 18 + rows*18 + 13 :57, main slots (8+x*18, top+y*18) :58.")
    a("// Item icon at (slotX, slotY) 16x16; hover highlight at (slotX-4, slotY-4) 24x24")
    a("//   (SlotWidget.java :47,:70-77,:105). Carried item at (mouseX-8, mouseY-8)")
    a("//   (AbstractContainerScreen.java :233-234).")
    a("struct FCInvSlotGeom { uint8 Slot; uint8 X, Y; };")
    a("")
    a("static const FCInvSlotGeom GInvSlotGeom[46] = {")
    a("\t{ 0, 154, 28 },   // result — InventoryMenu.java:54")
    for i, (x, y) in enumerate([(98, 18), (116, 18), (98, 36), (116, 36)]):
        a(f"\t{{ {i + 1}, {x}, {y} }},   // craft grid — InventoryMenu.java:55 + AbstractCraftingMenu.java:29-35")
    for i, (slot, x, y) in enumerate([(5, 8, 8), (6, 8, 26), (7, 8, 44), (8, 8, 62)]):
        a(f"\t{{ {slot}, {x}, {y} }},   // armor {'HELMET CHESTPLATE LEGGINGS BOOTS'.split()[i]} — InventoryMenu.java:57-61 + ArmorSlot.java:18-31 (slotIndex {39-i}, x=8, y=8+i*18)")
    for idx in range(27):
        x, y = idx % 9, idx // 9
        a(f"\t{{ {9 + idx}, {8 + x * 18}, {84 + y * 18} }},   // main inv — InventoryMenu.java:63 (8+x*18, 84+y*18)")
    for idx in range(9):
        a(f"\t{{ {36 + idx}, {8 + idx * 18}, 142 }},   // hotbar — InventoryMenu.java:63 + AbstractContainerMenu.java:88-93 (top+58)")
    a("\t{ 45, 77, 62 },   // offhand — InventoryMenu.java:64-66")
    a("};")
    a("")
    a("} // namespace MCContainerSprites")
    a("")

    with open(OUT_H, "w", encoding="utf-8") as f:
        f.write("\n".join(L))
    print(f"wrote {OUT_H}")


if __name__ == "__main__":
    main()