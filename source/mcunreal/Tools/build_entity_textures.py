#!/usr/bin/env python3
"""P4 step 1: extract entity mob textures verbatim from the MC 26.4 client jar.

Output: Content/MCUnreal/Textures/entity/<name>.png  (verbatim bytes, no atlas,
no resize, no color work -- UE imports each PNG directly).
Also writes <name>.raw: int32 W + int32 H little-endian, then W*H RGBA8 rows
top-to-bottom (PIL getdata order). The entity mesher (Private/Entity/
MCEntityActor.cpp) bakes each vertex's texel from this into PMC vertex colors,
because runtime-imported PNGs sample black in -game (P4 E1 bisect #4).

Jar entry paths verified against client-26.4.jar (26.4 renamed several vanilla
textures to variant families):
  pig            <- assets/minecraft/textures/entity/pig/pig_temperate.png
  cow            <- assets/minecraft/textures/entity/cow/cow_temperate.png
  chicken        <- assets/minecraft/textures/entity/chicken/chicken_temperate.png
  sheep          <- assets/minecraft/textures/entity/sheep/sheep.png
  sheep_wool     <- assets/minecraft/textures/entity/sheep/sheep_wool.png   (26.4 name; TASK said "sheep_fur")
  zombie         <- assets/minecraft/textures/entity/zombie/zombie.png
  skeleton       <- assets/minecraft/textures/entity/skeleton/skeleton.png
  creeper        <- assets/minecraft/textures/entity/creeper/creeper.png
  spider         <- assets/minecraft/textures/entity/spider/spider.png
  spider_eyes    <- assets/minecraft/textures/entity/spider/spider_eyes.png
  villager       <- assets/minecraft/textures/entity/villager/villager.png
  wolf           <- assets/minecraft/textures/entity/wolf/wolf.png
  wolf_tame      <- assets/minecraft/textures/entity/wolf/wolf_tame.png
  steve          <- assets/minecraft/textures/entity/player/wide/steve.png

Fails loud (exit 1, names the missing entry) if any jar entry is absent.
"""
import struct
import sys
import zipfile
from pathlib import Path

JAR = Path("G:/minecraftunreal/mc264-data/client-26.4.jar")
OUT = Path("G:/minecraftunreal/mcunreal/Content/MCUnreal/Textures/entity")

ENT = "assets/minecraft/textures/entity"
# out name -> jar entry (relative to entity/)
TEXES = {
    "pig":         f"{ENT}/pig/pig_temperate.png",
    "cow":         f"{ENT}/cow/cow_temperate.png",
    "chicken":     f"{ENT}/chicken/chicken_temperate.png",
    "sheep":       f"{ENT}/sheep/sheep.png",
    "sheep_wool":  f"{ENT}/sheep/sheep_wool.png",
    "zombie":      f"{ENT}/zombie/zombie.png",
    "skeleton":    f"{ENT}/skeleton/skeleton.png",
    "creeper":     f"{ENT}/creeper/creeper.png",
    "spider":      f"{ENT}/spider/spider.png",
    "spider_eyes": f"{ENT}/spider/spider_eyes.png",
    "villager":    f"{ENT}/villager/villager.png",
    "wolf":        f"{ENT}/wolf/wolf.png",
    "wolf_tame":   f"{ENT}/wolf/wolf_tame.png",
    "wolf_collar": f"{ENT}/wolf/wolf_collar.png",
    "steve":       f"{ENT}/player/wide/steve.png",
    # --- P4 MOBS roster expansion (jar entry names verified against client-26.4.jar) ---
    "horse":         f"{ENT}/horse/horse_white.png",        # default white coat; markings swapped via mc.ent.horsemark
    "donkey":        f"{ENT}/horse/donkey.png",
    "mule":          f"{ENT}/horse/mule.png",
    "horse_markings_white":      f"{ENT}/horse/horse_markings_white.png",
    "horse_markings_blackdots":  f"{ENT}/horse/horse_markings_blackdots.png",
    "horse_markings_whitedots":  f"{ENT}/horse/horse_markings_whitedots.png",
    "horse_markings_whitefield": f"{ENT}/horse/horse_markings_whitefield.png",
    "cat":           f"{ENT}/cat/cat_red.png",              # default red tabby; cat_collar overlay baked separately
    "cat_collar":    f"{ENT}/cat/cat_collar.png",
    "fox":           f"{ENT}/fox/fox.png",
    "rabbit":        f"{ENT}/rabbit/rabbit_brown.png",
    "panda":         f"{ENT}/panda/panda.png",
    "polar_bear":    f"{ENT}/bear/polarbear.png",
    "turtle":        f"{ENT}/turtle/turtle.png",
    "bee":           f"{ENT}/bee/bee.png",
    "bee_stinger":   f"{ENT}/bee/bee_stinger.png",
    "dolphin":       f"{ENT}/dolphin/dolphin.png",
    "squid":         f"{ENT}/squid/squid.png",
    "glow_squid":    f"{ENT}/squid/glow_squid.png",
    "slime":         f"{ENT}/slime/slime.png",
    "magma_cube":    f"{ENT}/slime/magmacube.png",          # 26.4 jar name is magmacube.png
    "iron_golem":    f"{ENT}/iron_golem/iron_golem.png",
    "snow_golem":    f"{ENT}/snow_golem/snow_golem.png",
    "husk":          f"{ENT}/zombie/husk.png",
    "drowned":       f"{ENT}/zombie/drowned.png",
    "stray":         f"{ENT}/skeleton/stray.png",
    "zombie_villager": f"{ENT}/zombie_villager/zombie_villager.png",
    "witch":         f"{ENT}/witch/witch.png",
    "enderman":      f"{ENT}/enderman/enderman.png",
    "enderman_eyes": f"{ENT}/enderman/enderman_eyes.png",
    "blaze":         f"{ENT}/blaze/blaze.png",
    "ghast":         f"{ENT}/ghast/ghast.png",
    "warden":        f"{ENT}/warden/warden.png",
}
# villager profession composites: base villager.png + profession/<jar>.png robe layer,
# alpha-over in PIL (matches client VillagerModel layering: robe cubes inflate 0.5 over body).
# jar names: priest->cleric.png, smith->toolsmith.png (26.4 jar has no priest/smith names).
VILLAGER_PROFS = {
    "villager_farmer":    "farmer",
    "villager_librarian": "librarian",
    "villager_priest":    "cleric",
    "villager_smith":     "toolsmith",
    "villager_butcher":   "butcher",
}


def png_size(b: bytes) -> tuple[int, int]:
    if b[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    w, h = struct.unpack(">II", b[16:24])
    return w, h


def main() -> int:
    if not JAR.is_file():
        print(f"FATAL: jar missing: {JAR}", file=sys.stderr)
        return 1
    OUT.mkdir(parents=True, exist_ok=True)
    z = zipfile.ZipFile(JAR)
    names = set(z.namelist())
    prof_entries = {out: f"{ENT}/villager/profession/{jar}.png" for out, jar in VILLAGER_PROFS.items()}
    missing = [f"{k} -> {v}" for k, v in list(TEXES.items()) + list(prof_entries.items()) if v not in names]
    if missing:
        print("FATAL: missing jar entries:", file=sys.stderr)
        for m in missing:
            print(f"  {m}", file=sys.stderr)
        return 1
    from io import BytesIO
    from PIL import Image
    for name, entry in TEXES.items():
        data = z.read(entry)
        w, h = png_size(data)
        (OUT / f"{name}.png").write_bytes(data)
        # Jar entries are palette+transparent PNGs; UE's runtime PNG decode zeroes the alpha
        # channel on those (P4 E1: BLEND_Masked cutout discarded every pixel, entities invisible
        # in -game). Re-encode to explicit RGBA with identical pixels/alpha (tRNS expanded).
        im = Image.open(BytesIO(data))
        if im.mode != "RGBA":
            im = im.convert("RGBA")
            im.save(OUT / f"{name}.png")
            print(f"  {name}.png re-encoded {im.mode}")
        # MCEntityActor.cpp:604-608 indexes the .raw bake by raw model-space tex coords
        # (tx=(int)U, ty=(int)V), while vanilla samples UV=U/TexW against the full jar image.
        # Those agree iff bake dims == model tex dims. ghast is the one roster mismatch:
        # jar ghast.png is 128x64 but GhastModel.java:43 LayerDefinition is 64x32 (scaling 4.5
        # does not change tex dims). Downscale the bake 2x -> resized pixel U == vanilla pixel 2U.
        if name in ("ghast",):
            im = im.resize((64, 32), Image.LANCZOS)
            im.save(OUT / f"{name}.png")
            w, h = 64, 32
            print(f"  {name}.png resized 128x64 -> 64x32 (model tex dims, GhastModel.java:43)")
        # .raw sidecar for the vertex-color bake (top-down rows, RGBA8).
        raw = struct.pack("<II", w, h) + im.tobytes()
        (OUT / f"{name}.raw").write_bytes(raw)
        print(f"  {name}.png  <- {entry}  ({w}x{h}, {len(data)} bytes, raw {len(raw)} bytes)")
    # villager profession composites (base + robe overlay, alpha-over).
    base_im = Image.open(BytesIO(z.read(TEXES["villager"]))).convert("RGBA")
    for out, entry in prof_entries.items():
        robe = Image.open(BytesIO(z.read(entry))).convert("RGBA")
        if robe.size != base_im.size:
            print(f"FATAL: {out} robe {robe.size} != base {base_im.size}", file=sys.stderr)
            return 1
        comp = Image.alpha_composite(base_im, robe)
        comp.save(OUT / f"{out}.png")
        raw = struct.pack("<II", comp.width, comp.height) + comp.tobytes()
        (OUT / f"{out}.raw").write_bytes(raw)
        print(f"  {out}.png  <- villager.png + {entry} composite ({comp.width}x{comp.height}, raw {len(raw)} bytes)")
    print(f"OK: {len(TEXES) + len(prof_entries)} textures -> {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())