#!/usr/bin/env python3
"""P5F — MC 26.4 default font extractor (bitmap-only; unifont TTF NOT shipped in 26.4).

Source data (G:/minecraftunreal/mc264-data/client-26.4.jar):
  assets/minecraft/font/default.json            providers = [reference space, reference default, reference unifont]
  assets/minecraft/font/include/space.json      {"type":"space","advances":{" ":4,"\u200c":0}}
  assets/minecraft/font/include/default.json    3 bitmap providers, in order:
                                                nonlatin_european.png (ascent 7, 67 rows x 16 cols)
                                                accented.png (height 12, ascent 10, 75 rows x 16 cols)
                                                ascii.png (ascent 7, 16 rows x 16 cols)
  assets/minecraft/font/include/unifont.json    EMPTY providers list -> NOTE: no TTF unifont in 26.4,
                                                every CP outside the 3 bitmap pages renders as the
                                                SpecialGlyphs.MISSING 5x8 box (advance 6).
  assets/minecraft/textures/font/{ascii,accented,nonlatin_european}.png  (P-mode palette PNGs)

Layout code (G:/minecraftunreal/java-src/):
  c264/net/minecraft/client/gui/font/providers/BitmapProvider.java
    :135 glyphWidth = w / grid[0].length        (ascii/nonlatin 8, accented 9)
    :136 glyphHeight = h / grid.length          (ascii/nonlatin 8, accented 12)
    :137 pixelScale = height / glyphHeight      (= 1 for all three pages)
    :153 cell origin = (slotX*glyphWidth, slotY*glyphHeight)
    :157 advance = (int)(0.5 + actualGlyphWidth*pixelScale) + 1
    :172-186 getActualGlyphWidth = rightmost non-zero col (luminance-or-alpha != 0) + 1
  c264/com/mojang/blaze3d/font/GlyphBitmap.java:24-26  getTop = 7 - bearingTop(ascent)
                                                -> ascii/nonlatin top = 0, accented top = -3
  c264/net/minecraft/client/gui/Font.java:33             lineHeight = 9
  c264/net/minecraft/client/gui/Font.java:345-352        shadow = ARGB.scaleRGB(textColor, 0.25F)
  c264/com/mojang/blaze3d/font/GlyphInfo.java:14         getShadowOffset default = 1.0F
  c264/net/minecraft/client/gui/contextualbar/ContextualBar.java:33-41  XP level 4-pass:
                                                (x+1,y),(x-1,y),(x,y+1),(x,y-1) -16777216 then (x,y) -8323296,
                                                x=(guiW-width)/2, y=guiH-24-9-2
  c264/net/minecraft/client/gui/font/glyphs/SpecialGlyphs.java:13-17     MISSING = generate(5,8, edge? -1 : 0)
  c264/net/minecraft/client/gui/font/FontSet.java:87,133 missing-glyph bake; first-provider-wins selection
  c264/net/minecraft/client/gui/font/FontOption.java:11 default.json include/default carries
    "filter":{"uniform":false} -> FontOption.UNIFORM is a *provider-selection* option only, it does
    not alter bitmap glyph geometry (no code path reads it in BitmapProvider/GlyphBitmap).

Coverage: U+0020..U+00FF (224 CPs). Missing CPs in range (0x7F-0x9F, 0xA0, 0xB8 unless a bitmap
page provides them) -> MISSING box glyph, advance 6.

Emits:
  Content/MCUnreal/Textures/mcfont.png                 (POT 512x1024 atlas: 3 font pages + box glyph)
  Source/mcunreal/Public/Generated/MCFont.generated.h

Re-runnable: PYTHONIOENCODING=utf-8 python Tools/build_font.py
Fails loud (sys.exit) on any unexpected jar/layout mismatch.
"""
import json
import os
import sys
import zipfile

from PIL import Image

JAR = r"G:/minecraftunreal/mc264-data/client-26.4.jar"
REPO = r"G:/minecraftunreal/mcunreal"
OUT_H = os.path.join(REPO, "Source/mcunreal/Public/Generated/MCFont.generated.h")
OUT_PNG = os.path.join(REPO, "Content/MCUnreal/Textures/mcfont.png")

GAP = 2          # empty px between packed pages/box (nearest sampling; cells are exact rects)
CP_MIN, CP_MAX = 0x20, 0xFF

# Missing-glyph box: SpecialGlyphs.MISSING = generate(5,8, edge ? -1 : 0) (SpecialGlyphs.java:14-17)
BOX_W, BOX_H = 5, 8
BOX_ADVANCE = BOX_W + 1  # SpecialGlyphs.getAdvance() = image.getWidth()+1 (:43)

KIND_BITMAP = 0
KIND_SPACE = 1   # blank glyph, advance from include/space.json (no pixels)
KIND_MISSING = 2 # SpecialGlyphs.MISSING 5x8 white box outline, advance 6


def die(msg):
    print("FATAL:", msg)
    sys.exit(1)


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    zf = zipfile.ZipFile(JAR)

    # ---- font/default.json: reference chain ------------------------------------
    default = json.loads(zf.read("assets/minecraft/font/default.json"))
    refs = [p["id"] for p in default["providers"] if p["type"] == "reference"]
    if refs != ["minecraft:include/space", "minecraft:include/default", "minecraft:include/unifont"]:
        die(f"default.json references unexpected: {refs}")

    # ---- include/space.json ----------------------------------------------------
    space = json.loads(zf.read("assets/minecraft/font/include/space.json"))
    sp = [p for p in space["providers"] if p["type"] == "space"]
    if len(sp) != 1:
        die("include/space.json: expected exactly one space provider")
    advances = {cp: adv for cp, adv in sp[0]["advances"].items()}
    # JSON keys are single chars; map to codepoints
    space_adv = {ord(k): v for k, v in advances.items()}
    if space_adv.get(0x20) != 4:
        die(f"space advance for U+0020 != 4 (got {space_adv.get(0x20)})")

    # ---- include/unifont.json: empty (NOTE) -------------------------------------
    uni = json.loads(zf.read("assets/minecraft/font/include/unifont.json"))
    if uni["providers"]:
        die("include/unifont.json is no longer empty — 26.4 shipped a TTF? Re-derive.")

    # ---- include/default.json: bitmap providers ----------------------------------
    dflt = json.loads(zf.read("assets/minecraft/font/include/default.json"))
    bmps = [p for p in dflt["providers"] if p["type"] == "bitmap"]
    if len(bmps) != 3:
        die(f"include/default.json: expected 3 bitmap providers, got {len(bmps)}")

    pages = []  # (name, image, glyphW, glyphH, ascent, grid[[cp,...]], )
    for pr in bmps:
        fname = pr["file"]  # minecraft:font/<name>.png
        if not fname.startswith("minecraft:font/"):
            die(f"bitmap provider file unexpected: {fname}")
        if not fname.startswith("minecraft:"):
            die(f"bitmap provider file not namespaced: {fname}")
        # BitmapProvider.java:128 `Identifier texture = this.file.withPrefix("textures/")`
        raw = zf.read("assets/minecraft/textures/" + fname.split(":", 1)[1])
        img = Image.open(__import__("io").BytesIO(raw)).convert("RGBA")
        grid = [[ord(c) for c in row] for row in pr["chars"]]
        rows = len(grid)
        cols = len(grid[0])
        glyph_w = img.width // cols   # BitmapProvider.java:135
        glyph_h = img.height // rows  # BitmapProvider.java:136
        height = pr.get("height", 8)  # BitmapProvider.java Definition CODEC optionalFieldOf("height", 8)
        ascent = pr["ascent"]
        pixel_scale = height / glyph_h  # BitmapProvider.java:137 (== 1 for all 3 pages in 26.4)
        name = fname.split("/", 1)[1]
        pages.append({"name": name, "img": img, "gw": glyph_w, "gh": glyph_h,
                      "ascent": ascent, "grid": grid, "scale": pixel_scale})
        print(f"page {name}: {img.width}x{img.height} cell {glyph_w}x{glyph_h} rows {rows} "
              f"ascent {ascent} pixelScale {pixel_scale}")

    expected = [("nonlatin_european.png", 128, 536, 8, 8, 7),
                ("accented.png", 144, 900, 9, 12, 10),
                ("ascii.png", 128, 128, 8, 8, 7)]
    for p, (nm, w, h, gw, gh, asc) in zip(pages, expected):
        if (p["name"], p["img"].width, p["img"].height, p["gw"], p["gh"], p["ascent"]) != (nm, w, h, gw, gh, asc):
            die(f"page {p['name']} dims/cells/ascent changed: {p['img'].size} {p['gw']}x{p['gh']} asc {p['ascent']}")

    # ---- CP -> glyph resolution (first provider wins, FontSet.java:133-155) -------
    def luminance_or_alpha(px):
        # NativeImage.getLuminanceOrAlpha: alpha if translucent, else luminance (BitmapProvider.java:172-186)
        r, g, b, a = px
        if a == 0:
            return 0
        if a < 255:
            return a
        return int(0.299 * r + 0.587 * g + 0.114 * b)

    def actual_glyph_width(page, sx, sy):
        img, gw, gh = page["img"], page["gw"], page["gh"]
        px = img.load()
        for width in range(gw - 1, -1, -1):
            x = sx * gw + width
            for y in range(gh):
                if luminance_or_alpha(px[x, sy * gh + y]) != 0:
                    return width + 1  # BitmapProvider.java:180
        return 0 + 1  # BitmapProvider.java:185 (all-empty cell -> width 0 -> +1)

    glyphs = []  # ordered by cp-CP_MIN
    cp_to_cell = {}  # cp -> (page_idx, sx, sy)
    for pidx, page in enumerate(pages):
        for sy, row in enumerate(page["grid"]):
            for sx, cp in enumerate(row):
                if cp != 0 and cp not in cp_to_cell:
                    cp_to_cell[cp] = (pidx, sx, sy)

    n_missing = 0
    for cp in range(CP_MIN, CP_MAX + 1):
        if cp in space_adv:
            glyphs.append({"cp": cp, "kind": KIND_SPACE, "x": 0, "y": 0, "w": 0, "h": 0,
                           "adv": space_adv[cp], "top": 7 - pages[2]["ascent"]})
            continue
        if cp in cp_to_cell:
            pidx, sx, sy = cp_to_cell[cp]
            page = pages[pidx]
            aw = actual_glyph_width(page, sx, sy)
            adv = int(0.5 + aw * page["scale"]) + 1  # BitmapProvider.java:157
            glyphs.append({"cp": cp, "kind": KIND_BITMAP, "page": pidx, "sx": sx, "sy": sy,
                           "w": page["gw"], "h": page["gh"], "adv": adv,
                           "top": 7 - page["ascent"]})  # GlyphBitmap.java:24-26
        else:
            glyphs.append({"cp": cp, "kind": KIND_MISSING, "page": -1, "sx": 0, "sy": 0,
                           "w": BOX_W, "h": BOX_H, "adv": BOX_ADVANCE, "top": 0})
            n_missing += 1

    missing_cps = [hex(g["cp"]) for g in glyphs if g["kind"] == KIND_MISSING]
    print(f"coverage: {CP_MAX-CP_MIN+1} CPs, {sum(1 for g in glyphs if g['kind']==KIND_BITMAP)} bitmap, "
          f"{sum(1 for g in glyphs if g['kind']==KIND_SPACE)} space, {n_missing} missing "
          f"({', '.join(missing_cps[:6])}{'...' if len(missing_cps)>6 else ''})")
    # sanity: vanilla-known metrics
    byc = {g["cp"]: g for g in glyphs}
    if byc[0x30]["adv"] != 6:
        die(f"digit '0' advance {byc[0x30]['adv']} != 6 (expected 5px glyph + 1)")
    if byc[0x20]["adv"] != 4 or byc[0x20]["kind"] != KIND_SPACE:
        die("space glyph metrics wrong")

    # ---- atlas: pages side by side + box glyph, POT ------------------------------
    # layout: accented(144x900) | nonlatin(128x536) | ascii(128x128) stacked right column, box below ascii
    order = [1, 2, 0]  # pages list order is nonlatin, accented, ascii -> place accented first (tallest)
    page_pos = {}
    x = 0
    for oi in order:
        page_pos[oi] = (x, 0)
        x += pages[oi]["img"].width + GAP
    ascii_idx = 2
    box_pos = (page_pos[ascii_idx][0], pages[ascii_idx]["img"].height + GAP)
    used_w = max(page_pos[0][0] + pages[0]["img"].width, box_pos[0] + BOX_W)
    used_h = max(pages[i]["img"].height for i in range(3))
    box_pos = (box_pos[0], box_pos[1])
    used_h = max(used_h, box_pos[1] + BOX_H)
    AW = 512
    AH = 1024
    if used_w > AW or used_h > AH:
        die(f"atlas overflow {used_w}x{used_h} > {AW}x{AH}")
    print(f"atlas {AW}x{AH} (used {used_w}x{used_h}, gap {GAP})")

    atlas = Image.new("RGBA", (AW, AH), (0, 0, 0, 0))
    # page absolute offsets
    for pidx, page in enumerate(pages):
        px, py = page_pos[pidx]
        atlas.paste(page["img"], (px, py))
        page["ox"], page["oy"] = px, py
    # missing-glyph box: white outline, transparent interior (SpecialGlyphs.java:14-17 edge ? -1 : 0)
    bx, by = box_pos
    boxpx = atlas.load()
    for yy in range(BOX_H):
        for xx in range(BOX_W):
            edge = (xx == 0 or xx == BOX_W - 1 or yy == 0 or yy == BOX_H - 1)
            boxpx[bx + xx, by + yy] = (255, 255, 255, 255) if edge else (0, 0, 0, 0)

    atlas.save(OUT_PNG)
    print(f"wrote {OUT_PNG}")

    # ---- header -------------------------------------------------------------------
    lines = []
    a = lines.append
    a("// MCFont.generated.h — GENERATED by Tools/build_font.py — do not edit by hand.")
    a("// MC 26.4 default font (bitmap-only; include/unifont.json ships NO providers in 26.4,")
    a("// so every CP outside the 3 bitmap pages is the SpecialGlyphs.MISSING 5x8 box, advance 6.")
    a("//")
    a("// Jar: assets/minecraft/font/default.json -> include/{space,default,unifont}.json;")
    a("//      assets/minecraft/textures/font/{ascii,accented,nonlatin_european}.png.")
    a("// Cites (G:/minecraftunreal/java-src/):")
    a("//   BitmapProvider.java:135-137 cell size + pixelScale; :153 cell origin; :157 advance;")
    a("//     :172-186 trimmed glyph width (luminance-or-alpha != 0).")
    a("//   GlyphBitmap.java:24-26 top = 7 - ascent (ascii/nonlatin 0, accented -3).")
    a("//   Font.java:33 lineHeight = 9; Font.java:345-352 shadow = scaleRGB(color, 0.25F);")
    a("//     GlyphInfo.java:14 shadowOffset = 1.0F -> shadow pass draws same glyph at (+1,+1).")
    a("//   ContextualBar.java:33-41 XP level: x=(guiW-w)/2, y=guiH-24-9-2; passes (x+1,y),(x-1,y),")
    a("//     (x,y+1),(x,y-1) color -16777216 (0xFF000000), then (x,y) -8323296 (0xFF80FF20).")
    a("//   SpecialGlyphs.java:14-17,43 MISSING = 5x8 white box outline, advance = width+1 = 6.")
    a("//   FontSet.java:133-155 first-provider-wins glyph selection (space > nonlatin > accented > ascii).")
    a("// Atlas: POT 512x1024, pages packed at GAP=2, no bleed (cells are exact rects, nearest filter).")
    a("#pragma once")
    a("")
    a("#include \"CoreMinimal.h\"")
    a("")
    a("namespace MCGFont {")
    a("")
    a(f"static const uint32 GFontAtlasWidth = {AW};")
    a(f"static const uint32 GFontAtlasHeight = {AH};")
    a(f"static const uint32 GFontGlyphCount = {len(glyphs)};   // U+0020..U+00FF inclusive")
    a("static const uint32 GFontLineHeight = 9;   // c264/net/minecraft/client/gui/Font.java:33")
    a("static const float GFontShadowScale = 0.25F; // Font.java:352 ARGB.scaleRGB(textColor, 0.25F)")
    a("static const float GFontShadowOffset = 1.0F; // com/mojang/blaze3d/font/GlyphInfo.java:14")
    a("")
    a("enum EFontGlyphKind { FONT_GLYPH_BITMAP = 0, FONT_GLYPH_SPACE = 1, FONT_GLYPH_MISSING = 2 };")
    a("")
    a("struct FCGFontGlyph")
    a("{")
    a("\tuint16 Cp;          // unicode codepoint")
    a("\tuint8 Kind;         // EFontGlyphKind")
    a("\tuint16 Advance;     // px at scale 1 (BitmapProvider.java:157)")
    a("\tint16 Top;          // y offset vs line origin: 7 - ascent (GlyphBitmap.java:24-26)")
    a("\tuint32 AtlasX, AtlasY; // cell origin in mcfont.png px")
    a("\tuint32 W, H;        // cell size px (space glyph: 0x0)")
    a("\tfloat U0, V0, U1, V1; // gutter-corrected UV (V top-down)")
    a("};")
    a("")
    a("// Indexed by (Cp - 0x20), Cp in [0x20, 0xFF].")
    a("static const FCGFontGlyph GFontGlyphs[GFontGlyphCount] = {")
    for g in glyphs:
        if g["kind"] == KIND_BITMAP:
            page = pages[g["page"]]
            cx = page["ox"] + g["sx"] * page["gw"]
            cy = page["oy"] + g["sy"] * page["gh"]
        elif g["kind"] == KIND_MISSING:
            cx, cy = box_pos
        else:
            cx = cy = 0
        w, h = g["w"], g["h"]
        u0 = cx / AW
        v0 = cy / AH
        u1 = (cx + w) / AW if w else u0
        v1 = (cy + h) / AH if h else v0
        kindname = {KIND_BITMAP: "BITMAP", KIND_SPACE: "SPACE", KIND_MISSING: "MISSING"}[g["kind"]]
        a(f"\t{{ 0x{g['cp']:04X}, FONT_GLYPH_{kindname}, {g['adv']}, {g['top']}, {cx}, {cy}, {w}, {h}, "
          f"{u0:.9f}f, {v0:.9f}f, {u1:.9f}f, {v1:.9f}f }},")
    a("};")
    a("")
    a("// Page provenance (atlas offsets), for logging only.")
    a("struct FCGFontPage { const char* Name; uint32 AtlasX, AtlasY, W, H, CellW, CellH, Ascent; };")
    a("static const FCGFontPage GFontPages[3] = {")
    for pidx, page in enumerate(pages):
        a(f"\t{{ \"{page['name']}\", {page['ox']}, {page['oy']}, {page['img'].width}, {page['img'].height}, "
          f"{page['gw']}, {page['gh']}, {page['ascent']} }},")
    a("};")
    a("")
    a("inline const FCGFontGlyph* GFontFindGlyph(uint16 Cp)")
    a("{")
    a("\tif (Cp < 0x20 || Cp > 0xFF) return nullptr;")
    a("\treturn &GFontGlyphs[Cp - 0x20];")
    a("}")
    a("")
    a("// Text width = sum of advances (Font.width semantics, PreparedTextBuilder).")
    a("inline uint32 GFontWidth(const TCHAR* Str)")
    a("{")
    a("\tuint32 W = 0;")
    a("\tfor (const TCHAR* P = Str; *P; ++P)")
    a("\t{")
    a("\t\tconst FCGFontGlyph* G = GFontFindGlyph((uint16)*P);")
    a("\t\tW += G ? G->Advance : 6;")
    a("\t}")
    a("\treturn W;")
    a("}")
    a("")
    a("} // namespace MCGFont")
    a("")

    with open(OUT_H, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    print(f"wrote {OUT_H}")


if __name__ == "__main__":
    main()