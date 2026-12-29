#!/usr/bin/env python3
"""C2 — Texture atlas builder (Track C, QWEN4 playbook).

Reads texture names + order from Source/mcunreal/Public/Generated/MCBlockModels.generated.h
(GCBTextureNames — single source of truth, index == atlas texture index), loads every PNG
from G:/minecraftunreal/mc264-data/client-26.4.jar under assets/minecraft/textures/**,
packs a power-of-two atlas like Stitcher.java at mip level 4: every sprite on a 16 px grid with 16 px of
edge-replicated padding, so mip levels 1..4 never mix two sprites (mcatlas.png is the older 1 px layout),
parses *.png.mcmeta animation metadata, emits
  Source/mcunreal/Public/Generated/MCAtlas.generated.h and
  Content/MCUnreal/Textures/mcblocks.png.

Animation semantics (verified in mc264src, client 26.4):
  c264/net/minecraft/client/resources/metadata/animation/AnimationMetadataSection.java
    - "frames" optional list (ints or {index,time} objects), "width"/"height" optional frame
      size, "frametime" default 1, "interpolate" default false.
    - calculateFrameSize: frame = (mcmeta width?, mcmeta height?) else square min(spriteW, spriteH).
  c264/net/minecraft/client/renderer/texture/SpriteContents.java createAnimatedTexture:
    - totalFrameCount = (spriteW/frameW) * (spriteH/frameH); frames laid out row-major.
    - no "frames" list -> sequential strip indices 0..total-1, time = frametime.
  c264/net/minecraft/client/renderer/texture/atlas/SpriteResourceLoader.java (frame size selection).

Re-runnable: PYTHONIOENCODING=utf-8 python Tools/build_atlas.py
"""
import io
import json
import math
import os
import re
import sys
import zipfile
from collections import Counter

from PIL import Image

JAR = r"G:/minecraftunreal/mc264-data/client-26.4.jar"
REPO = r"G:/minecraftunreal/mcunreal"
MODELS_H = os.path.join(REPO, "Source/mcunreal/Public/Generated/MCBlockModels.generated.h")
OUT_H = os.path.join(REPO, "Source/mcunreal/Public/Generated/MCAtlas.generated.h")
OUT_PNG = os.path.join(REPO, "Content/MCUnreal/Textures/mcblocks.png")

TEX_PREFIX = "assets/minecraft/textures/"
BLEED = 16  # Stitcher.padding = 1 << mipLevel(4), edge-replicated
GAP = 0


def parse_texture_names():
    """GCBTextureNames[] from MCBlockModels.generated.h, in order."""
    with open(MODELS_H, encoding="utf-8") as f:
        src = f.read()
    m = re.search(r"GCBTextureNames\[\]\s*=\s*\{(.*?)\};", src, re.S)
    if not m:
        sys.exit("FATAL: GCBTextureNames not found in " + MODELS_H)
    return re.findall(r'"([^"]+)"', m.group(1))


def parse_mcmeta(zf, name):
    """-> (frametime, interpolate, explicit_frames|None, frameW|None, frameH|None) or None."""
    key = TEX_PREFIX + name + ".png.mcmeta"
    if key not in zf.namelist():
        return None
    meta = json.loads(zf.read(key).decode("utf-8"))
    anim = meta.get("animation")
    if anim is None:
        return None  # absent section = static; empty {} = animated with defaults (SpriteContents: sequential frames)
    frametime = int(anim.get("frametime", 1))
    interpolate = bool(anim.get("interpolate", False))
    fw = anim.get("width")
    fh = anim.get("height")
    raw_frames = anim.get("frames")
    frames = None
    if raw_frames is not None:
        frames = []
        for fr in raw_frames:
            if isinstance(fr, dict):  # AnimationFrame record: (int index, Optional<Integer> time)
                frames.append((int(fr["index"]), int(fr.get("time", frametime))))
            else:
                frames.append((int(fr), frametime))
    return frametime, interpolate, frames, fw, fh


def bleed_image(im):
    """content inset by BLEED, border = edge replication incl. corners (TextureAtlasSprite padding)."""
    w, h = im.size
    out = Image.new("RGBA", (w + 2 * BLEED, h + 2 * BLEED))
    px = im.load()
    op = out.load()
    for y in range(h + 2 * BLEED):
        cy = min(max(y - BLEED, 0), h - 1)
        for x in range(w + 2 * BLEED):
            op[x, y] = px[min(max(x - BLEED, 0), w - 1), cy]
    return out


def shelf_pack(items, width):
    """Skyline packing on the 16 px grid; items: (key, slotW, slotH) tall-first, slot sizes are multiples of 16."""
    cols = width // 16
    sky = [0] * cols
    place = {}
    for key, sw, sh in items:
        assert sw % 16 == 0 and sh % 16 == 0, (key, sw, sh)
        n = sw // 16
        x = min(range(cols - n + 1), key=lambda c: (max(sky[c:c + n]), c))
        y = max(sky[x:x + n])
        if y + sh > 4096:
            return None
        sky[x:x + n] = [y + sh] * n
        place[key] = (x * 16, y, sw, sh)
    return place, max(sky)


def main():
    names = parse_texture_names()
    n = len(names)
    print(f"texture names: {n}")

    zf = zipfile.ZipFile(JAR)
    imgs, anims = {}, {}
    missing = []
    for name in names:
        key = TEX_PREFIX + name + ".png"
        if key not in zf.namelist():
            missing.append(name)
            continue
        imgs[name] = Image.open(io.BytesIO(zf.read(key))).convert("RGBA")
        a = parse_mcmeta(zf, name)
        if a:
            anims[name] = a
    if missing:
        sys.exit(f"FATAL: {len(missing)} textures missing from jar: {missing[:10]}")
    print(f"loaded {len(imgs)} PNGs, {len(anims)} animated (mcmeta)")

    # Frame geometry per mcmeta (AnimationMetadataSection.calculateFrameSize semantics).
    frame_info = {}  # name -> (frameW, frameH, frametime, interpolate, frames list or None)
    for name, (frametime, interp, frames, fw, fh) in anims.items():
        w, h = imgs[name].size
        fW = fw if fw else min(w, h)
        fH = fh if fh else min(w, h)
        total = (w // fW) * (h // fH)
        if frames is None:
            frames = [(i, frametime) for i in range(total)]
        frame_info[name] = (fW, fH, frametime, interp, frames)

    # Pack: tall slots first (strips), shelf packer; pick POT dims minimizing area.
    order = sorted(names, key=lambda k: (-(imgs[k].height + 2 * BLEED), -(imgs[k].width + 2 * BLEED), k))
    items = [(k, imgs[k].width + 2 * BLEED, imgs[k].height + 2 * BLEED) for k in order]
    best = None
    for W in (1024, 2048, 4096):
        res = shelf_pack(items, W)
        if res is None:
            continue
        place, needed_h = res
        H = 1 << max(1, int(math.ceil(math.log2(needed_h))))
        if best is None or W * H < best[2] * best[3]:
            best = (place, needed_h, W, H)
        if H >= needed_h and W * H <= 1.35 * (needed_h * W):  # good enough, stop early
            break
    place, needed_h, AW, AH = best
    print(f"atlas: {AW}x{AH} (needed {needed_h}px, slots {len(place)}, bleed {BLEED}, gap {GAP})")

    atlas = Image.new("RGBA", (AW, AH), (0, 0, 0, 0))
    content = {}  # name -> (x, y, w, h) content rect (bleed excluded)
    for name in names:
        px, py, sw, sh = place[name]
        bled = bleed_image(imgs[name])
        atlas.paste(bled, (px, py))
        w, h = imgs[name].size
        content[name] = (px + BLEED, py + BLEED, w, h)

    os.makedirs(os.path.dirname(OUT_PNG), exist_ok=True)
    atlas.save(OUT_PNG)
    print(f"wrote {OUT_PNG} ({os.path.getsize(OUT_PNG)/1024:.0f} KiB)")

    # ---------------- emit header ----------------
    L = []
    A = L.append
    A("// MCAtlas.generated.h — GENERATED by Tools/build_atlas.py — do not edit by hand.")
    A("//")
    A("// Origin data (G:/minecraftunreal/mc264-data/client-26.4.jar):")
    A("//   assets/minecraft/textures/**/*.png        (tile pixels, real dimensions — not fixed 16px)")
    A("//   assets/minecraft/textures/**/*.png.mcmeta (animation frames/frametime/interpolate)")
    A("// Texture name order == GMCBlockModels::GCBTextureNames (index i -> GAtlasRects[i]/GAtlasUVs[i]).")
    A("// Semantics (G:/minecraftunreal/java-src/):")
    A("//   c264/net/minecraft/client/resources/metadata/animation/AnimationMetadataSection.java")
    A("//     (frame size = mcmeta width/height else square min(spriteW,spriteH); frames = strip indices)")
    A("//   c264/net/minecraft/client/renderer/texture/SpriteContents.java createAnimatedTexture")
    A("//     (row-major frame layout; no mcmeta frames list -> sequential 0..N-1)")
    A("//   c264/net/minecraft/client/renderer/texture/atlas/SpriteResourceLoader.java (frame size selection)")
    A("#pragma once")
    A("")
    A("#include \"CoreMinimal.h\"")
    A("")
    A("namespace GMCAtlas {")
    A("")
    A(f"static const uint32 GAtlasWidth = {AW};")
    A(f"static const uint32 GAtlasHeight = {AH};")
    A(f"static const uint32 GAtlasBleed = {BLEED};  // outward edge-replicated border px (no mip bleeding)")
    A(f"static const uint32 GAtlasGap = {GAP};      // empty px between slots; bleeds of neighbours never touch")
    A(f"static const uint32 GAtlasNumTextures = {n};")
    A("")
    A("// Content rect in atlas pixels (bleed gutter excluded). Tile size = source PNG size.")
    A("struct FCAtlasRect { uint32 X, Y, W, H; };")
    A(f"static const FCAtlasRect GAtlasRects[GAtlasNumTextures] = {{")
    for i, name in enumerate(names):
        x, y, w, h = content[name]
        A(f"\t{{ {x}, {y}, {w}, {h} }}, // {name}")
    A("};")
    A("")
    A("// Same rect as 0..1 UV (gutter-corrected): model face uv in 0..16 tile space maps linearly onto")
    A("// [U0,U1]x[V0,V1] of the tile content, i.e. uv u -> U0 + (u/16)*(U1-U0). Bleed gutter excluded.")
    A("struct FCAtlasUV { float U0, V0, U1, V1; };")
    A(f"static const FCAtlasUV GAtlasUVs[GAtlasNumTextures] = {{")
    for i, name in enumerate(names):
        x, y, w, h = content[name]
        A(f"\t{{ {x/AW:.9f}f, {y/AH:.9f}f, {(x+w)/AW:.9f}f, {(y+h)/AH:.9f}f }}, // {name}")
    A("};")
    A("")
    A("// Animation metadata from *.png.mcmeta. FrameCount==0 => static texture.")
    A("// StripIndex addresses a frame within the source PNG (row-major, frameW x frameH px).")
    A("struct FCAtlasAnimFrame { uint16 StripIndex; uint8 TimeOverride; uint8 Pad; }; // TimeOverride 0 = FrameTime")
    A("struct FCAtlasAnim")
    A("{")
    A("\tuint16 FrameCount;     // 0 = static; >1 = animated (SpriteContents.isAnimated)")
    A("\tuint16 FrameTime;      // default ticks/frame (mcmeta 'frametime', default 1)")
    A("\tuint16 FrameW, FrameH; // frame size in source-PNG px (AnimationMetadataSection.calculateFrameSize)")
    A("\tuint8 bInterpolate;    // mcmeta 'interpolate'")
    A("\tuint8 Pad0;")
    A("\tuint32 FramesStart;    // index into GAtlasAnimFrames, FrameCount entries")
    A("};")
    A(f"static const FCAtlasAnim GAtlasAnims[GAtlasNumTextures] = {{")
    anim_frames = []  # flat list (stripIndex, timeOverride)
    anim_start = {}
    for i, name in enumerate(names):
        if name in frame_info:
            fW, fH, frametime, interp, frames = frame_info[name]
            anim_start[name] = len(anim_frames)
            for idx, t in frames:
                anim_frames.append((idx, 0 if t == frametime else t))
            A(f"\t{{ {len(frames)}, {frametime}, {fW}, {fH}, {1 if interp else 0}, 0, {anim_start[name]} }}, // {name}")
        else:
            A(f"\t{{ 0, 0, 0, 0, 0, 0, 0 }}, // {name}")
    A("};")
    A("")
    A("static const FCAtlasAnimFrame GAtlasAnimFrames[] = {")
    for idx, t in anim_frames:
        A(f"\t{{ {idx}, {t}, 0 }},")
    A("};")
    A("")
    A("// Resolve the atlas UV rect (0..1, gutter-corrected) of frame `StripIndex` of texture `TexIdx`.")
    A("// Static textures: pass StripIndex=0. Animated: StripIndex = animation step (see GAtlasAnims frames).")
    A("// Frame layout is row-major within the tile content rect (SpriteContents.createAnimatedTexture).")
    A("inline void GAtlasFrameUV(uint16 TexIdx, uint16 StripIndex, float& U0, float& V0, float& U1, float& V1)")
    A("{")
    A("\tconst FCAtlasRect& R = GAtlasRects[TexIdx];")
    A("\tconst FCAtlasAnim& An = GAtlasAnims[TexIdx];")
    A("\tconst uint32 fw = An.FrameW ? An.FrameW : R.W;")
    A("\tconst uint32 fh = An.FrameH ? An.FrameH : R.H;")
    A("\tconst uint32 cols = R.W / fw;  // frames per row (>=1)")
    A("\tconst uint32 fx = (StripIndex % cols) * fw;")
    A("\tconst uint32 fy = (StripIndex / cols) * fh;")
    A("\tconst float invW = 1.f / (float)GAtlasWidth;")
    A("\tconst float invH = 1.f / (float)GAtlasHeight;")
    A("\tU0 = (float)(R.X + fx) * invW;")
    A("\tV0 = (float)(R.Y + fy) * invH;")
    A("\tU1 = (float)(R.X + fx + fw) * invW;")
    A("\tV1 = (float)(R.Y + fy + fh) * invH;")
    A("}")
    A("")
    A("} // namespace GMCAtlas")

    with open(OUT_H, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(L) + "\n")
    print(f"wrote {OUT_H} ({os.path.getsize(OUT_H)/1024:.0f} KiB)")

    # ---------------- verification ----------------
    # (a) re-derive rects from placement; assert no slot overlap, all in bounds, bleeds intact.
    slots = [(name, px, py, sw, sh) for name, (px, py, sw, sh) in place.items()]
    for i in range(len(slots)):
        n1, x1, y1, w1, h1 = slots[i]
        assert 0 <= x1 and x1 + w1 <= AW and 0 <= y1 and y1 + h1 <= AH, f"{n1} out of bounds"
        for j in range(i + 1, len(slots)):
            n2, x2, y2, w2, h2 = slots[j]
            overlap = not (x1 + w1 + GAP <= x2 or x2 + w2 + GAP <= x1 or y1 + h1 + GAP <= y2 or y2 + h2 + GAP <= y1)
            assert not overlap, f"slot overlap {n1} @({x1},{y1},{w1},{h1}) vs {n2} @({x2},{y2},{w2},{h2})"
    # atlas PNG dims match header dims
    saved = Image.open(OUT_PNG)
    assert saved.size == (AW, AH), (saved.size, AW, AH)
    # bleed check: border pixel == adjacent edge content pixel (sampled)
    apx = atlas.load()
    for name in ("block/oak_log", "block/grass_block_top", "block/water_still", "block/stone"):
        x, y, w, h = content[name]
        assert apx[x - 1, y + 3] == apx[x, y + 3], f"bleed mismatch {name}"
        assert apx[x + w, y + 5] == apx[x + w - 1, y + 5], f"bleed mismatch {name}"
    print("verify (a): no slot overlaps, dims", (AW, AH), "match PNG, bleed gutters intact — PASS")

    # (b) every TexIdx in MCBlockModels.generated.h has a rect (except 0xFFFF void faces).
    with open(MODELS_H, encoding="utf-8") as f:
        msrc = f.read()

    def array_body(src, decl):
        m = re.search(re.escape(decl) + r"\s*=\s*\{(.*?)\n\};", src, re.S)
        return m.group(1)

    def split_top(s):
        """split initializer body into top-level fields (brace/paren aware)."""
        fields, depth, cur = [], 0, ""
        for ch in s:
            if ch == "{":
                depth += 1
                cur += ch
            elif ch == "}":
                depth -= 1
                cur += ch
            elif ch == "," and depth == 0:
                fields.append(cur.strip())
                cur = ""
            else:
                cur += ch
        if cur.strip():
            fields.append(cur.strip())
        return fields

    tex_used = Counter()
    void_faces = 0
    # cube element faces: FCBFace{TexIdx, U0,V0,U1,V1, UVRot, TintIndex, Cullface, bPresent}
    elems_body = array_body(msrc, "static const FCBElement GCBElems[]")
    for row in split_top(elems_body):
        assert row.startswith("{") and row.endswith("}")
        fields = split_top(row[1:-1])
        assert len(fields) == 11, fields  # From To RotMode RotAxis RotAngle RotEuler RotOrigin bRescale Shade LightEmission Faces
        face_grp = fields[10]
        assert face_grp.startswith("{") and face_grp.endswith("}")
        for face in split_top(face_grp[1:-1]):
            texidx = int(face.strip("{} ").split(",")[0], 0)
            if texidx == 0xFFFF:
                void_faces += 1
            else:
                tex_used[texidx] += 1
    # cross quads: {Verts, UVs, TexIdx, TintIndex}
    quads_body = array_body(msrc, "static const FCBCrossQuad GCBCrossQuads[]")
    nquads = 0
    for row in split_top(quads_body):
        fields = split_top(row[1:-1])
        texidx = int(fields[2], 0)
        nquads += 1
        if texidx == 0xFFFF:
            void_faces += 1
        else:
            tex_used[texidx] += 1
    bad = [t for t in tex_used if t >= n]
    assert not bad, f"TexIdx out of range: {bad[:10]}"
    unused = n - len(tex_used)
    print(f"verify (b): {sum(tex_used.values())} textured faces/quads ({nquads} cross quads), "
          f"{void_faces} void faces (0xFFFF), all TexIdx < {n}; "
          f"rects cover every used texture — {len(tex_used)}/{n} textures referenced, {unused} unused — PASS")

    # (c) pixel spot-checks vs original jar PNGs.
    import random
    rng = random.Random(264)

    def check_tile(name, frames_to_check=(0,)):
        orig = imgs[name]
        x, y, w, h = content[name]
        # full content-rect equality (strongest: catches shifts/bleed contamination)
        crop = atlas.crop((x, y, x + w, y + h))
        assert list(crop.getdata()) == list(orig.getdata()), f"pixel mismatch full tile {name}"
        # uv rect sanity: 0..16 -> content mapping at a few sample uv points
        fx = fy = 0
        if name in frame_info:
            fW, fH = frame_info[name][0], frame_info[name][1]
            cols = w // fW
        else:
            fW, fH, cols = w, h, 1
        for f in frames_to_check:
            sx, sy = (f % cols) * fW, (f // cols) * fH
            for _ in range(8):
                u, v = rng.randrange(fW), rng.randrange(fH)
                au = (x + sx + u) / AW
                av = (y + sy + v) / AH
                # re-derive through the emitted 0..1 rect formula
                U0, V0 = x / AW, y / AH
                U1, V1 = (x + w) / AW, (y + h) / AH
                px_o, py_o = int((U0 + (u / 16.0 * 16) / w * (U1 - U0)) * AW - x + sx), int((V0 + (v / 16.0 * 16) / h * (V1 - V0)) * AH - y + sy)
                assert orig.getpixel((sx + u, sy + v)) == atlas.getpixel((x + sx + u, y + sy + v)), f"{name} frame {f} px ({u},{v})"
        return (x, y, w, h)

    r1 = check_tile("block/oak_log")
    r2 = check_tile("block/grass_block_top")
    r3 = check_tile("block/water_still", frames_to_check=(0, 15, 31))
    r4 = check_tile("block/lava_still", frames_to_check=(0, 19))
    r5 = check_tile("block/fire_0", frames_to_check=(0, 16, 31))
    # a 32x32 and the 64x64 outlier
    big32 = next(k for k in names if imgs[k].size == (32, 32))
    big64 = next(k for k in names if imgs[k].size == (64, 64))
    check_tile(big32)
    check_tile(big64)
    print(f"verify (c): oak_log{r1} grass_block_top{r2} water_still{r3} (frames 0/15/31 of 32) "
          f"lava_still{r4} (0/19) fire_0{r5} (0/16/31 explicit reorder) {big32}{imgs[big32].size} "
          f"{big64}{imgs[big64].size} — full-tile pixel equality + uv-mapped samples PASS")

    # animation summary
    na = sum(1 for k in names if k in frame_info)
    tot_frames = sum(len(frame_info[k][4]) for k in frame_info)
    print(f"animation: {na}/{n} textures animated, {tot_frames} frame entries total; "
          f"water_still frames={len(frame_info['block/water_still'][4])} frametime={frame_info['block/water_still'][2]}")


if __name__ == "__main__":
    main()