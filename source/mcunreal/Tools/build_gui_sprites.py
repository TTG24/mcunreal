#!/usr/bin/env python3
"""C4 — GUI sprite table extractor (Track C, QWEN4 playbook §2.2).

Source data (G:/minecraftunreal/mc264-data/client-26.4.jar):
  assets/minecraft/textures/gui/sprites/hud/**.png   (84 sprites, real dims)
  *.png.mcmeta                                       (locator arrow animation, locator bg nine-slice)
Layout code (G:/minecraftunreal/java-src/):
  c264/net/minecraft/client/gui/Hud.java             (hotbar/hearts/armor/food/air/crosshair/effects/vehicle)
  c264/net/minecraft/client/gui/Gui.java             (HUD entry point; screen/scaled sizes)
  c264/net/minecraft/client/gui/GuiGraphicsExtractor.java (guiWidth/guiHeight = Window scaled dims)
  c264/net/minecraft/client/gui/contextualbar/*.java (xp bar, jump bar, locator bar, level text)
  c264/com/mojang/blaze3d/platform/Window.java       (GUI scale rules: calculateScale/setGuiScale)
  c264/net/minecraft/client/Minecraft.java           (resizeGui -> calculateScale)
  c264/net/minecraft/client/resources/WaypointStyle.java (hud/locator_bar_dot/ prefix)

Emits:
  Source/mcunreal/Public/Generated/MCGuiSprites.generated.h
  Content/MCUnreal/Textures/mcgui.png   (POT atlas, BLEED=1 outward edge-replicated gutter + GAP=2,
                                         same packing scheme as Tools/build_atlas.py)

Re-runnable: PYTHONIOENCODING=utf-8 python Tools/build_gui_sprites.py
Fails loud (sys.exit) if any expected sprite or java layout pattern stops matching.
"""
import hashlib
import io
import json
import math
import os
import random
import re
import sys
import zipfile

from PIL import Image

JAR = r"G:/minecraftunreal/mc264-data/client-26.4.jar"
REPO = r"G:/minecraftunreal/mcunreal"
SRC = r"G:/minecraftunreal/java-src"
OUT_H = os.path.join(REPO, "Source/mcunreal/Public/Generated/MCGuiSprites.generated.h")
OUT_PNG = os.path.join(REPO, "Content/MCUnreal/Textures/mcgui.png")

HUD_PREFIX = "assets/minecraft/textures/gui/sprites/hud/"
BLEED = 1   # outward edge-replicated border pixels (gutter), same as build_atlas.py
GAP = 2     # empty pixels between packed slots so neighbouring bleeds never touch

JAVA = {
    "Hud": (os.path.join(SRC, "c264/net/minecraft/client/gui/Hud.java"),
            "c264/net/minecraft/client/gui/Hud.java"),
    "Gui": (os.path.join(SRC, "c264/net/minecraft/client/gui/Gui.java"),
            "c264/net/minecraft/client/gui/Gui.java"),
    "GuiGraphicsExtractor": (os.path.join(SRC, "c264/net/minecraft/client/gui/GuiGraphicsExtractor.java"),
                             "c264/net/minecraft/client/gui/GuiGraphicsExtractor.java"),
    "ContextualBar": (os.path.join(SRC, "c264/net/minecraft/client/gui/contextualbar/ContextualBar.java"),
                      "c264/net/minecraft/client/gui/contextualbar/ContextualBar.java"),
    "ExperienceBar": (os.path.join(SRC, "c264/net/minecraft/client/gui/contextualbar/ExperienceBar.java"),
                      "c264/net/minecraft/client/gui/contextualbar/ExperienceBar.java"),
    "JumpableVehicleBar": (os.path.join(SRC, "c264/net/minecraft/client/gui/contextualbar/JumpableVehicleBar.java"),
                           "c264/net/minecraft/client/gui/contextualbar/JumpableVehicleBar.java"),
    "LocatorBar": (os.path.join(SRC, "c264/net/minecraft/client/gui/contextualbar/LocatorBar.java"),
                   "c264/net/minecraft/client/gui/contextualbar/LocatorBar.java"),
    "Window": (os.path.join(SRC, "c264/com/mojang/blaze3d/platform/Window.java"),
               "c264/com/mojang/blaze3d/platform/Window.java"),
    "Minecraft": (os.path.join(SRC, "c264/net/minecraft/client/Minecraft.java"),
                  "c264/net/minecraft/client/Minecraft.java"),
    "WaypointStyle": (os.path.join(SRC, "c264/net/minecraft/client/resources/WaypointStyle.java"),
                      "c264/net/minecraft/client/resources/WaypointStyle.java"),
}

_jcache = {}


def jlines(key):
    if key not in _jcache:
        path, _ = JAVA[key]
        with open(path, encoding="utf-8") as f:
            _jcache[key] = f.read().splitlines()
    return _jcache[key]


def grab(key, pattern, group=1, cast=int):
    """First whole-text match (re.S) -> (value, 1-based line of match start, stripped source line). Fails loud."""
    lines = jlines(key)
    text = "\n".join(lines)
    m = re.search(pattern, text, re.S)
    if not m:
        sys.exit(f"FATAL: pattern not found in {JAVA[key][1]}: {pattern}")
    raw = m.group(group)
    if cast is float:
        val = float(raw.rstrip("Ff"))
    else:
        val = int(raw, 0)
    line = text.count("\n", 0, m.start()) + 1
    return val, line, lines[line - 1].strip()


def jtext(key):
    return "\n".join(jlines(key))


def grab_line(key, pattern):
    """Like grab but returns only (line, snippet) — for comment citations without a numeric capture."""
    lines = jlines(key)
    text = "\n".join(lines)
    m = re.search(pattern, text, re.S)
    if not m:
        sys.exit(f"FATAL: pattern not found in {JAVA[key][1]}: {pattern}")
    line = text.count("\n", 0, m.start()) + 1
    return line, lines[line - 1].strip()


# ---------------------------------------------------------------- jar sprites

EXPECTED_SPRITES = [
    "air", "air_bursting", "air_empty",
    "armor_empty", "armor_full", "armor_half",
    "crosshair", "crosshair_attack_indicator_background", "crosshair_attack_indicator_full",
    "crosshair_attack_indicator_progress",
    "effect_background", "effect_background_ambient",
    "experience_bar_background", "experience_bar_progress",
    "food_empty", "food_empty_hunger", "food_full", "food_full_hunger", "food_half", "food_half_hunger",
    "heart/absorbing_full", "heart/absorbing_full_blinking", "heart/absorbing_half", "heart/absorbing_half_blinking",
    "heart/absorbing_hardcore_full", "heart/absorbing_hardcore_full_blinking",
    "heart/absorbing_hardcore_half", "heart/absorbing_hardcore_half_blinking",
    "heart/container", "heart/container_blinking", "heart/container_hardcore", "heart/container_hardcore_blinking",
    "heart/frozen_full", "heart/frozen_full_blinking", "heart/frozen_half", "heart/frozen_half_blinking",
    "heart/frozen_hardcore_full", "heart/frozen_hardcore_full_blinking",
    "heart/frozen_hardcore_half", "heart/frozen_hardcore_half_blinking",
    "heart/full", "heart/full_blinking", "heart/half", "heart/half_blinking",
    "heart/hardcore_full", "heart/hardcore_full_blinking",
    "heart/hardcore_half", "heart/hardcore_half_blinking",
    "heart/poisoned_full", "heart/poisoned_full_blinking", "heart/poisoned_half", "heart/poisoned_half_blinking",
    "heart/poisoned_hardcore_full", "heart/poisoned_hardcore_full_blinking",
    "heart/poisoned_hardcore_half", "heart/poisoned_hardcore_half_blinking",
    "heart/vehicle_container", "heart/vehicle_full", "heart/vehicle_half",
    "heart/withered_full", "heart/withered_full_blinking", "heart/withered_half", "heart/withered_half_blinking",
    "heart/withered_hardcore_full", "heart/withered_hardcore_full_blinking",
    "heart/withered_hardcore_half", "heart/withered_hardcore_half_blinking",
    "hotbar", "hotbar_attack_indicator_background", "hotbar_attack_indicator_progress",
    "hotbar_offhand_left", "hotbar_offhand_right", "hotbar_selection",
    "jump_bar_background", "jump_bar_cooldown", "jump_bar_progress",
    "locator_bar_arrow_down", "locator_bar_arrow_up", "locator_bar_background",
    "locator_bar_dot/bowtie", "locator_bar_dot/default_0", "locator_bar_dot/default_1",
    "locator_bar_dot/default_2", "locator_bar_dot/default_3",
]


def load_sprites(zf):
    found = sorted(
        n[len(HUD_PREFIX):-4] for n in zf.namelist()
        if n.startswith(HUD_PREFIX) and n.endswith(".png")
    )
    if found != sorted(EXPECTED_SPRITES):
        missing = sorted(set(EXPECTED_SPRITES) - set(found))
        extra = sorted(set(found) - set(EXPECTED_SPRITES))
        sys.exit(f"FATAL: hud sprite set changed. missing={missing} extra={extra} count={len(found)}")
    imgs = {}
    for name in found:
        imgs[name] = Image.open(io.BytesIO(zf.read(HUD_PREFIX + name + ".png"))).convert("RGBA")
    # mcmeta (animation / nine-slice)
    anims, nine = {}, {}
    for name in found:
        key = HUD_PREFIX + name + ".png.mcmeta"
        if key in zf.namelist():
            meta = json.loads(zf.read(key).decode("utf-8"))
            a = meta.get("animation")
            if a is not None:
                frametime = int(a.get("frametime", 1))
                fw, fh = a.get("width"), a.get("height")
                raw = a.get("frames")
                frames = None
                if raw is not None:
                    frames = [(int(fr["index"]), int(fr.get("time", frametime))) if isinstance(fr, dict)
                              else (int(fr), frametime) for fr in raw]
                anims[name] = (frametime, fw, fh, frames)
            sc = meta.get("gui", {}).get("scaling")
            if sc:
                nine[name] = sc
    return imgs, anims, nine


def cross_check_identifiers(imgs):
    """Every "hud/..." Identifier in the layout java must exist in the jar sprite set."""
    refs = {}
    for key in ("Hud", "ExperienceBar", "JumpableVehicleBar", "LocatorBar", "WaypointStyle"):
        for m in re.finditer(r'"(hud/[a-z0-9_/]+)"', jtext(key)):
            ref = m.group(1)[len("hud/"):]
            if ref.endswith("/"):
                continue  # WaypointStyle.ICON_LOCATION_PREFIX, resolved against locator_bar_dot/* at runtime
            refs.setdefault(ref, set()).add(JAVA[key][1])
    # WaypointStyle dot prefix: sprites resolved as <prefix><name>; default set = locator_bar_dot/*.
    missing = [r for r in refs if r not in imgs]
    if missing:
        sys.exit(f"FATAL: java references sprites missing from jar: {missing}")
    unreferenced = sorted(set(imgs) - set(refs))
    # locator_bar_dot/* are resolved via WaypointStyle.ICON_LOCATION_PREFIX + style json, not literals.
    bad = [u for u in unreferenced if not u.startswith("locator_bar_dot/")]
    if bad:
        sys.exit(f"FATAL: jar sprites not referenced by any layout java: {bad}")
    return refs


# ---------------------------------------------------------------- packing (build_atlas.py style)

def bleed_image(im):
    w, h = im.size
    out = Image.new("RGBA", (w + 2 * BLEED, h + 2 * BLEED))
    out.paste(im, (BLEED, BLEED))
    px, op = im.load(), out.load()
    for x in range(w + 2 * BLEED):
        cx = min(max(x - BLEED, 0), w - 1)
        op[x, 0] = px[cx, 0]
        op[x, h + 2 * BLEED - 1] = px[cx, h - 1]
    for y in range(h + 2 * BLEED):
        cy = min(max(y - BLEED, 0), h - 1)
        op[0, y] = px[0, cy]
        op[w + 2 * BLEED - 1, y] = px[w - 1, cy]
    return out


def shelf_pack(items, width):
    place = {}
    x = y = shelf_h = 0
    for key, sw, sh in items:
        if x + sw > width:
            x = 0
            y += shelf_h + GAP
            shelf_h = 0
        if y + sh > 4096:
            return None
        place[key] = (x, y, sw, sh)
        x += sw + GAP
        shelf_h = max(shelf_h, sh)
    return place, y + shelf_h


# ---------------------------------------------------------------- layout constants

def build_layout_constants():
    """Each entry: (namespace, name, ctype, java-key, regex, group, cast)."""
    H, C = "Hud", "ContextualBar"
    E = [
        # ---- Hotbar (Hud.extractItemHotbar) ----
        ("Hotbar", "Width", "int", H, r"int hotbarWidth = (\d+);", 1, int),
        ("Hotbar", "HalfWidth", "int", H, r"int halfHotbar = (\d+);", 1, int),
        ("Hotbar", "YFromBottom", "int", H, r"graphics\.guiHeight\(\) - (\d+), 182, 22\);", 1, int),
        ("Hotbar", "Height", "int", H, r"graphics\.guiHeight\(\) - \d+, (\d+), (\d+)\);", 2, int),
        ("Hotbar", "SelectionSlotPitch", "int", H, r"getSelectedSlot\(\) \* (\d+), graphics\.guiHeight\(\) - \d+ - \d+, (\d+), (\d+)", 1, int),
        ("Hotbar", "SelectionXPad", "int", H, r"HOTBAR_SELECTION_SPRITE, screenCenter - 91 - (\d+) \+", 1, int),
        ("Hotbar", "SelectionYPad", "int", H, r"getSelectedSlot\(\) \* \d+, graphics\.guiHeight\(\) - \d+ - (\d+),", 1, int),
        ("Hotbar", "SelectionW", "int", H, r"getSelectedSlot\(\) \* \d+, graphics\.guiHeight\(\) - \d+ - \d+, (\d+), \d+", 1, int),
        ("Hotbar", "SelectionH", "int", H, r"getSelectedSlot\(\) \* \d+, graphics\.guiHeight\(\) - \d+ - \d+, \d+, (\d+)", 1, int),
        ("Hotbar", "SlotPitch", "int", H, r"int x = screenCenter - 90 \+ i \* (\d+) \+ 2;", 1, int),
        ("Hotbar", "SlotXFromCenter", "int", H, r"int x = screenCenter - (\d+) \+ i \*", 1, int),
        ("Hotbar", "SlotXPad", "int", H, r"\+ i \* \d+ \+ (\d+);", 1, int),
        ("Hotbar", "SlotYFromBottom", "int", H, r"int y = graphics\.guiHeight\(\) - (\d+) - (\d+);", 1, int),  # 16; +3 pad below
        ("Hotbar", "SlotYPad", "int", H, r"int y = graphics\.guiHeight\(\) - \d+ - (\d+);", 1, int),
        ("Hotbar", "OffhandW", "int", H, r"HOTBAR_OFFHAND_LEFT_SPRITE, screenCenter - 91 - 29, graphics\.guiHeight\(\) - 23, (\d+), (\d+)\);", 1, int),
        ("Hotbar", "OffhandH", "int", H, r"HOTBAR_OFFHAND_LEFT_SPRITE, screenCenter - 91 - 29, graphics\.guiHeight\(\) - 23, \d+, (\d+)\);", 1, int),
        ("Hotbar", "OffhandLeftXFromCenter", "int", H, r"HOTBAR_OFFHAND_LEFT_SPRITE, screenCenter - 91 - (\d+),", 1, int),
        ("Hotbar", "OffhandRightXFromCenter", "int", H, r"HOTBAR_OFFHAND_RIGHT_SPRITE, screenCenter \+ (\d+), graphics\.guiHeight\(\) - 23", 1, int),
        ("Hotbar", "OffhandSlotLeftXFromCenter", "int", H, r"extractSlot\(graphics, screenCenter - 91 - (\d+), y, player, offhand", 1, int),
        ("Hotbar", "OffhandSlotRightXFromCenter", "int", H, r"extractSlot\(graphics, screenCenter \+ 91 \+ (\d+), y, player, offhand", 1, int),
        ("Hotbar", "AttackIndicatorYFromBottom", "int", H, r"int y = graphics\.guiHeight\(\) - (\d+);\n\s*int x = screenCenter \+ 91 \+ 6;", 1, int),
        ("Hotbar", "AttackIndicatorSize", "int", H, r"HOTBAR_ATTACK_INDICATOR_BACKGROUND_SPRITE, x, y, (\d+), (\d+)\);", 1, int),
        ("Hotbar", "AttackProgressMax", "int", H, r"int progress = \(int\)\(attackStrengthScale \* (\d+)\.0F\);\n\s*graphics\.blitSprite\(GuiPipeline\.TEXTURED, HOTBAR_ATTACK", 1, int),
        ("Hotbar", "AttackIndicatorRightXFromCenter", "int", H, r"int x = screenCenter \+ 91 \+ (\d+);", 1, int),
        ("Hotbar", "AttackIndicatorLeftXFromCenter", "int", H, r"x = screenCenter - 91 - (\d+);", 1, int),
        ("Hotbar", "ItemPopAnchorX", "int", H, r"graphics\.pose\(\)\.translate\(x \+ (\d+), y \+ 12\);", 1, int),
        ("Hotbar", "ItemPopAnchorY", "int", H, r"graphics\.pose\(\)\.translate\(x \+ 8, y \+ (\d+)\);", 1, int),
        # ---- Hearts ----
        ("Hearts", "PerRow", "int", H, r"int NUM_HEARTS_PER_ROW = (\d+);", 1, int),
        ("Hearts", "Size", "int", H, r"int HEART_SIZE = (\d+);", 1, int),
        ("Hearts", "Separation", "int", H, r"int HEART_SEPARATION = (\d+);", 1, int),
        ("Hearts", "LineHeight", "int", H, r"int LINE_HEIGHT = (\d+);", 1, int),
        ("Hearts", "XLeftFromCenter", "int", H, r"int xLeft = graphics\.guiWidth\(\) / 2 - (\d+);", 1, int),
        ("Hearts", "XRightFromCenter", "int", H, r"int xRight = graphics\.guiWidth\(\) / 2 \+ (\d+);", 1, int),
        ("Hearts", "YLineBaseFromBottom", "int", H, r"int yLineBase = graphics\.guiHeight\(\) - (\d+);", 1, int),
        ("Hearts", "AirYLineOffset", "int", H, r"int yLineAir = yLineBase - (\d+);", 1, int),
        ("Hearts", "RowHeightBase", "int", H, r"int healthRowHeight = Math\.max\((\d+) - \(numHealthRows - (\d+)\), (\d+)\);", 1, int),
        ("Hearts", "RowHeightRowsSub", "int", H, r"int healthRowHeight = Math\.max\(\d+ - \(numHealthRows - (\d+)\), \d+\);", 1, int),
        ("Hearts", "RowHeightMin", "int", H, r"int healthRowHeight = Math\.max\(\d+ - \(numHealthRows - \d+\), (\d+)\);", 1, int),
        ("Hearts", "RegenLift", "int", H, r"containerIndex == heartOffsetIndex\) \{\n\s*yo -= (\d+);", 1, int),
        ("Hearts", "LowHealthThreshold", "int", H, r"if \(currentHealth \+ absorption <= (\d+)\) \{", 1, int),
        ("Hearts", "LowHealthJitterMax", "int", H, r"yo \+= this\.healthExtractionRandom\.nextInt\((\d+)\);", 1, int),
        ("Hearts", "HalvesPerHeart", "int", H, r"int halves = containerIndex \* (\d+);", 1, int),
        ("Hearts", "BlinkDamageTicks", "int", H, r"this\.healthBlinkTime = this\.tickCount \+ (\d+);", 1, int),
        ("Hearts", "BlinkPeriod", "int", H, r"\(this\.healthBlinkTime - this\.tickCount\) / (\d+)L % 2L == 1L", 1, int),
        ("Hearts", "BlinkHealTicks", "int", H, r"currentHealth > this\.lastHealth && player\.damageCooldownTime > 0\) \{\n\s*this\.lastHealthTime = timeMillis;\n\s*this\.healthBlinkTime = this\.tickCount \+ (\d+);", 1, int),
        ("Hearts", "DisplayHealthDelayMillis", "int", H, r"timeMillis - this\.lastHealthTime > (\d+)L", 1, int),
        # ---- Armor (Hud.extractArmor) ----
        ("Armor", "Count", "int", H, r"i < (\d+); i\+\+\) \{\n\s*int xo = xLeft \+ i \* 8;", 1, int),
        ("Armor", "Pitch", "int", H, r"int xo = xLeft \+ i \* (\d+);", 1, int),
        ("Armor", "Size", "int", H, r"ARMOR_FULL_SPRITE, xo, yLineArmor, (\d+), (\d+)\);", 1, int),
        ("Armor", "YOffsetFromHealthRow", "int", H, r"int yLineArmor = yLineBase - \(numHealthRows - 1\) \* healthRowHeight - (\d+);", 1, int),
        # ---- Food (Hud.extractFood) ----
        ("Food", "Count", "int", H, r"i < (\d+); i\+\+\) \{\n\s*int yo = yLineBase;", 1, int),
        ("Food", "Pitch", "int", H, r"int xo = xRight - i \* (\d+) - 9;", 1, int),
        ("Food", "XEndPad", "int", H, r"int xo = xRight - i \* \d+ - (\d+);", 1, int),
        ("Food", "Size", "int", H, r"graphics\.blitSprite\(GuiPipeline\.TEXTURED, empty, xo, yo, (\d+), (\d+)\);", 1, int),
        ("Food", "SaturationJitterDivisor", "int", H, r"this\.tickCount % \(food \* (\d+) \+ 1\) == 0", 1, int),
        ("Food", "SaturationJitterMax", "int", H, r"yo \+= this\.healthExtractionRandom\.nextInt\((\d+)\) - 1;", 1, int),
        # ---- Air bubbles (Hud.extractAirBubbles) ----
        ("Air", "Count", "int", H, r"int NUM_AIR_BUBBLES = (\d+);", 1, int),
        ("Air", "Size", "int", H, r"int AIR_BUBBLE_SIZE = (\d+);", 1, int),
        ("Air", "Separation", "int", H, r"int AIR_BUBBLE_SEPARATION = (\d+);", 1, int),
        ("Air", "XEndPad", "int", H, r"int airBubbleXPos = xRight - \(airBubble - 1\) \* (\d+) - (\d+);", 2, int),
        ("Air", "SlotPitch", "int", H, r"int airBubbleXPos = xRight - \(airBubble - 1\) \* (\d+) - \d+;", 1, int),
        ("Air", "FullBubbleTickOffset", "int", H, r"getCurrentAirSupplyBubble\(currentAirSupplyTicks, maxAirSupplyTicks, -(\d+)\);", 1, int),
        ("Air", "BubbleScaleFactor", "int", H, r"return Mth\.ceil\(\(float\)\(\(currentAirSupplyTicks \+ tickOffset\) \* (\d+)\) / maxAirSupplyTicks\);", 1, int),
        ("Air", "EmptyDelayDuration", "int", H, r"int EMPTY_AIR_BUBBLE_DELAY_DURATION = (\d+);", 1, int),
        ("Air", "PoppingDuration", "int", H, r"int AIR_BUBBLE_POPPING_DURATION = (\d+);", 1, int),
        ("Air", "VehicleRowPitch", "int", H, r"return yLineAir - rowOffset \* (\d+);", 1, int),
        ("Air", "EmptyWobbleAllThreshold", "int", H, r"int wobbleYOffset = emptyAirBubbles == (\d+) && this\.tickCount % (\d+) == 0", 1, int),
        ("Air", "SoundVolBase", "float", H, r"float soundVolume = (\d+\.\d+F) \+", 1, float),
        ("Air", "SoundPitchBase", "float", H, r"float soundPitch = (\d+\.\d+F) \+", 1, float),
        ("Air", "SoundVolThreshold", "int", H, r"NUM_AIR_BUBBLE_POPPED_BEFORE_SOUND_VOLUME_INCREASE = (\d+);", 1, int),
        ("Air", "SoundPitchThreshold", "int", H, r"NUM_AIR_BUBBLE_POPPED_BEFORE_SOUND_PITCH_INCREASE = (\d+);", 1, int),
        # ---- Crosshair (Hud.extractCrosshair) ----
        ("Crosshair", "Size", "int", H, r"int size = (\d+);", 1, int),
        ("Crosshair", "XFromCenter", "int", H, r"CROSSHAIR_SPRITE, \(graphics\.guiWidth\(\) - (\d+)\) / 2,", 1, int),
        ("Crosshair", "AttackIndicatorYFromCenter", "int", H, r"int y = graphics\.guiHeight\(\) / 2 - (\d+) \+ 16;", 1, int),
        ("Crosshair", "AttackIndicatorXFromCenter", "int", H, r"int x = graphics\.guiWidth\(\) / 2 - (\d+);", 1, int),
        ("Crosshair", "AttackIndicatorW", "int", H, r"CROSSHAIR_ATTACK_INDICATOR_FULL_SPRITE, x, y, (\d+), (\d+)\);", 1, int),
        ("Crosshair", "AttackIndicatorH", "int", H, r"CROSSHAIR_ATTACK_INDICATOR_FULL_SPRITE, x, y, \d+, (\d+)\);", 1, int),
        ("Crosshair", "AttackProgressMax", "int", H, r"int progress = \(int\)\(attackStrengthScale \* (\d+)\.0F\);", 1, int),
        ("Crosshair", "AttackProgressBarH", "int", H, r"CROSSHAIR_ATTACK_INDICATOR_BACKGROUND_SPRITE, x, y, (\d+), (\d+)\);", 2, int),
        ("Crosshair", "MinAttackCrosshairSpeed", "float", H, r"float MIN_CROSSHAIR_ATTACK_SPEED = (\d+\.\d+F);", 1, float),
        # ---- Experience bar + level text (ContextualBar / ExperienceBar / Hud) ----
        ("ExperienceBar", "Width", "int", C, r"int WIDTH = (\d+);", 1, int),
        ("ExperienceBar", "Height", "int", C, r"int HEIGHT = (\d+);", 1, int),
        ("ExperienceBar", "MarginBottom", "int", C, r"int MARGIN_BOTTOM = (\d+);", 1, int),
        ("ExperienceBar", "TopFromBottom", "int", C, r"return window\.getGuiScaledHeight\(\) - (\d+) - (\d+);", 1, int),
        ("ExperienceBar", "TopHeightSub", "int", C, r"return window\.getGuiScaledHeight\(\) - \d+ - (\d+);", 1, int),
        ("ExperienceBar", "ProgressWidth", "int", "ExperienceBar", r"int progress = \(int\)\(player\.experienceProgress \* (\d+)\.0F\);", 1, int),
        ("ExperienceBar", "LevelTextYFromBottom", "int", C, r"int y = graphics\.guiHeight\(\) - (\d+) - (\d+) - (\d+);", 1, int),  # 24
        ("ExperienceBar", "LevelTextYHeightSub", "int", C, r"int y = graphics\.guiHeight\(\) - \d+ - (\d+) - (\d+);", 1, int),  # 9
        ("ExperienceBar", "LevelTextYTextHeightSub", "int", C, r"int y = graphics\.guiHeight\(\) - \d+ - \d+ - (\d+);", 1, int),  # 2
        ("ExperienceBar", "LevelTextShadowOffset", "int", C, r"graphics\.text\(font, str, x \+ (\d+), y, -16777216, false\);", 1, int),
        ("ExperienceBar", "LevelTextShadowColor", "int", C, r"graphics\.text\(font, str, x \+ \d+, y, (-\d+), false\);", 1, int),
        ("ExperienceBar", "LevelTextColor", "int", C, r"graphics\.text\(font, str, x, y, (-\d+), false\);", 1, int),
        ("ExperienceBar", "DisplayTicks", "int", H, r"int EXPERIENCE_BAR_DISPLAY_TICKS = (\d+);", 1, int),
        ("ExperienceBar", "PriorityWindowTicks", "int", H, r"experienceDisplayStartTick \+ (\d+) > this\.minecraft\.player\.tickCount", 1, int),
        # ---- Jump bar (JumpableVehicleBar) ----
        ("JumpBar", "Width", "int", "JumpableVehicleBar", r"JUMP_BAR_BACKGROUND_SPRITE, left, top, (\d+), (\d+)\);", 1, int),
        ("JumpBar", "Height", "int", "JumpableVehicleBar", r"JUMP_BAR_BACKGROUND_SPRITE, left, top, \d+, (\d+)\);", 1, int),
        ("JumpBar", "ProgressWidth", "int", "JumpableVehicleBar", r"int progress = Mth\.lerpDiscrete\(this\.minecraft\.player\.getJumpRidingScale\(\), (\d+), (\d+)\);", 2, int),
        # ---- Locator bar (LocatorBar) ----
        ("LocatorBar", "DotSize", "int", "LocatorBar", r"int DOT_SIZE = (\d+);", 1, int),
        ("LocatorBar", "VisibleDegreeRange", "int", "LocatorBar", r"int VISIBLE_DEGREE_RANGE = (\d+);", 1, int),
        ("LocatorBar", "ArrowW", "int", "LocatorBar", r"int ARROW_WIDTH = (\d+);", 1, int),
        ("LocatorBar", "ArrowH", "int", "LocatorBar", r"int ARROW_HEIGHT = (\d+);", 1, int),
        ("LocatorBar", "ArrowLeft", "int", "LocatorBar", r"int ARROW_LEFT = (\d+);", 1, int),
        ("LocatorBar", "ArrowPadding", "int", "LocatorBar", r"int ARROW_PADDING = (\d+);", 1, int),
        ("LocatorBar", "AngleScaleNumerator", "int", "LocatorBar", r"int dotPosition = Mth\.floor\(angle \* (\d+)\.0 / 2\.0 / 60\.0\);", 1, int),
        ("LocatorBar", "DotYOffset", "int", "LocatorBar", r"sprite, screenMiddle \+ dotPosition, top - (\d+), (\d+), (\d+), color\);", 2, int),
        ("LocatorBar", "ArrowYDown", "int", "LocatorBar", r"arrowTop = (\d+);", 1, int),
        ("LocatorBar", "ArrowYUp", "int", "LocatorBar", r"arrowTop = -(\d+);", 1, int),
        ("LocatorBar", "CenterDivisor", "int", "LocatorBar", r"int screenMiddle = Mth\.ceil\(\(graphics\.guiWidth\(\) - (\d+)\) / 2\.0F\);", 1, int),
        # ---- Vehicle hearts (Hud.extractVehicleHealth) ----
        ("VehicleHealth", "YLineBaseFromBottom", "int", H, r"int yLine1 = graphics\.guiHeight\(\) - (\d+);", 1, int),
        ("VehicleHealth", "XRightFromCenter", "int", H, r"int xRight = graphics\.guiWidth\(\) / 2 \+ (\d+);\n\s*int yo = yLine1;", 1, int),
        ("VehicleHealth", "SlotPitch", "int", H, r"int xo = xRight - i \* (\d+) - 9;\n\s*graphics\.blitSprite\(GuiPipeline\.TEXTURED, HEART_VEHICLE_CONTAINER", 1, int),
        ("VehicleHealth", "XEndPad", "int", H, r"int xo = xRight - i \* \d+ - (\d+);\n\s*graphics\.blitSprite\(GuiPipeline\.TEXTURED, HEART_VEHICLE_CONTAINER", 1, int),
        ("VehicleHealth", "RowPitch", "int", H, r"hearts -= rowHearts;.*?yo -= (\d+);", 1, int),
        ("VehicleHealth", "RowHeartCount", "int", H, r"int rowHearts = Math\.min\(hearts, (\d+)\);", 1, int),
        ("VehicleHealth", "BaseHealthPerRow", "int", H, r"for \(int baseHealth = 0; hearts > 0; baseHealth \+= (\d+)\)", 1, int),
        ("VehicleHealth", "MaxHearts", "int", H, r"if \(hearts > (\d+)\) \{", 1, int),
        # ---- Mob effect icons (Hud.extractEffects) ----
        ("Effects", "StartY", "int", H, r"int y = (\d+);\n\s*if \(this\.minecraft\.isDemo\(\)\)", 1, int),
        ("Effects", "DemoYOffset", "int", H, r"if \(this\.minecraft\.isDemo\(\)\) \{\n\s*y \+= (\d+);", 1, int),
        ("Effects", "ColumnPitch", "int", H, r"x -= (\d+) \* beneficialCount;", 1, int),
        ("Effects", "HarmfulYOffset", "int", H, r"x -= (\d+) \* harmfulCount;\n?.*y \+= (\d+);", 2, int),
        ("Effects", "BackgroundSize", "int", H, r"EFFECT_BACKGROUND_SPRITE, x, y, (\d+), (\d+)\);", 1, int),
        ("Effects", "IconOffset", "int", H, r"getMobEffectSprite\(effect\), x \+ (\d+), y \+ (\d+), (\d+), (\d+), ARGB\.white\(alpha\)\);", 1, int),
        ("Effects", "IconSize", "int", H, r"getMobEffectSprite\(effect\), x \+ \d+, y \+ \d+, (\d+), (\d+), ARGB\.white\(alpha\)\);", 1, int),
        ("Effects", "ExpiringWindowTicks", "int", H, r"instance\.endsWithin\((\d+)\)", 1, int),
        # ---- GUI scale rules (Window / Minecraft / GuiGraphicsExtractor) ----
        ("GuiScale", "BaseWidth", "int", "Window", r"this\.framebufferWidth / \(scale \+ 1\) >= (\d+)", 1, int),
        ("GuiScale", "BaseHeight", "int", "Window", r"this\.framebufferHeight / \(scale \+ 1\) >= (\d+)", 1, int),
    ]
    out = []
    for ns, name, ctype, jkey, pat, grp, cast in E:
        val, line, snippet = grab(jkey, pat, grp, cast)
        out.append((ns, name, ctype, val, JAVA[jkey][1], line, snippet))
    # GuiScale extras handled separately (formulas, not single literals)
    return out


def parse_heart_types():
    """Hud.HeartType enum -> {TYPE: [8 sprite paths in enum-arg order]}."""
    txt = jtext("Hud")
    m = re.search(r"private enum HeartType \{(.*?)\n\t\}", txt, re.S)
    if not m:
        sys.exit("FATAL: HeartType enum not found in Hud.java")
    body = m.group(1)
    types = {}
    for tm in re.finditer(
            r"(CONTAINER|NORMAL|POISONED|WITHERED|ABSORBING|FROZEN)\(\s*((?:Identifier\.withDefaultNamespace\(\"hud/heart/[a-z_]+\"\),?\s*){8})\)",
            body, re.S):
        types[tm.group(1)] = [s for s in re.findall(r'"(hud/heart/[a-z_]+)"', tm.group(2))]
    if len(types) != 6:
        sys.exit(f"FATAL: expected 6 HeartType entries, got {sorted(types)}")
    return types


def main():
    zf = zipfile.ZipFile(JAR)
    imgs, anims, nine = load_sprites(zf)
    names = sorted(imgs)
    refs = cross_check_identifiers(imgs)
    hearts = parse_heart_types()
    layout = build_layout_constants()
    print(f"hud sprites: {len(names)} (jar set == expected set)")
    print(f"java-referenced hud identifiers: {len(refs)}; HeartType variants parsed: {len(hearts)}")

    # frame geometry (AnimationMetadataSection.calculateFrameSize semantics, see build_atlas.py docstring)
    frame_info = {}
    for name, (frametime, fw, fh, frames) in anims.items():
        w, h = imgs[name].size
        fW = fw if fw else min(w, h)
        fH = fh if fh else min(w, h)
        total = (w // fW) * (h // fH)
        if frames is None:
            frames = [(i, frametime) for i in range(total)]
        frame_info[name] = (fW, fH, frametime, frames)

    # pack (build_atlas.py scheme: tall-first shelf pack, POT, BLEED=1 + GAP=2)
    order = sorted(names, key=lambda k: (-(imgs[k].height + 2 * BLEED), -(imgs[k].width + 2 * BLEED), k))
    items = [(k, imgs[k].width + 2 * BLEED, imgs[k].height + 2 * BLEED) for k in order]
    best = None
    for W in (256, 512, 1024, 2048, 4096):
        res = shelf_pack(items, W)
        if res is None:
            continue
        place, needed_h = res
        H = 1 << max(1, int(math.ceil(math.log2(needed_h))))
        if best is None or W * H < best[2] * best[3]:
            best = (place, needed_h, W, H)
        if H >= needed_h and W * H <= 1.35 * (needed_h * W):
            break
    place, needed_h, AW, AH = best
    print(f"atlas: {AW}x{AH} (needed {needed_h}px, slots {len(place)}, bleed {BLEED}, gap {GAP})")

    atlas = Image.new("RGBA", (AW, AH), (0, 0, 0, 0))
    content = {}
    for name in names:
        px, py, sw, sh = place[name]
        atlas.paste(bleed_image(imgs[name]), (px, py))
        w, h = imgs[name].size
        content[name] = (px + BLEED, py + BLEED, w, h)

    os.makedirs(os.path.dirname(OUT_PNG), exist_ok=True)
    atlas.save(OUT_PNG)
    print(f"wrote {OUT_PNG} ({os.path.getsize(OUT_PNG)/1024:.0f} KiB)")

    # ---------------- emit header ----------------
    def cident(name):
        return "GUIS_" + name.upper().replace("/", "_").replace(".", "_")

    anim_frames = []   # (sprite, stripIndex, time, defaultTime)
    anim_start = {}
    for name in names:
        if name in frame_info:
            fW, fH, frametime, frames = frame_info[name]
            anim_start[name] = len(anim_frames)
            for idx, t in frames:
                anim_frames.append((name, idx, t, frametime))

    L = []
    A = L.append
    A("// MCGuiSprites.generated.h — GENERATED by Tools/build_gui_sprites.py — do not edit by hand.")
    A("// Standalone-compilable (C++17): only CoreMinimal.h dependency; GGuiSpriteByName uses std::strcmp.")
    A("//")
    A("// Origin data (G:/minecraftunreal/mc264-data/client-26.4.jar):")
    A("//   assets/minecraft/textures/gui/sprites/hud/**.png  (84 sprites; sprite Name = path minus 'hud/')")
    A("//   assets/minecraft/textures/gui/sprites/hud/locator_bar_arrow_{up,down}.png.mcmeta (2-frame anim, times 10/4)")
    A("//   assets/minecraft/textures/gui/sprites/hud/locator_bar_background.png.mcmeta (nine-slice 12x5, border l5 r5 t1 b1)")
    A("// Layout code (G:/minecraftunreal/java-src/): every constant below carries a")
    A("//   // <path>.java:<line> citation computed by the extractor from the 26.4 sources.")
    A("//   c264/net/minecraft/client/gui/Hud.java, Gui.java, GuiGraphicsExtractor.java,")
    A("//   c264/net/minecraft/client/gui/contextualbar/{ContextualBar,ExperienceBar,JumpableVehicleBar,LocatorBar}.java,")
    A("//   c264/com/mojang/blaze3d/platform/Window.java, c264/net/minecraft/client/Minecraft.java.")
    A("// Atlas: POT, BLEED=1 outward edge-replicated gutter + GAP=2 between slots (same scheme as GMCAtlas).")
    A("#pragma once")
    A("")
    A("#include \"CoreMinimal.h\"")
    A("#include <cstring>")
    A("")
    A("namespace MCGuiSprites {")
    A("")
    A(f"static const uint32 GGuiAtlasWidth = {AW};")
    A(f"static const uint32 GGuiAtlasHeight = {AH};")
    A(f"static const uint32 GGuiAtlasBleed = {BLEED};  // outward edge-replicated border px")
    A(f"static const uint32 GGuiAtlasGap = {GAP};      // empty px between slots")
    A(f"static const uint32 GGuiSpriteCount = {len(names)};")
    A("")
    A("enum EGuiSpriteId {")
    for i, name in enumerate(names):
        A(f"\t{cident(name)} = {i},")
    A("};")
    A("")
    A("// Content rect in atlas pixels (bleed gutter excluded); W/H == source PNG size.")
    A("// U0..V1 = same rect as 0..1 atlas UV (gutter-corrected).")
    A("// FrameCount>0: animated strip (frameW x frameH px, row-major); see GGuiSpriteAnims/GGuiAnimFrames.")
    A("struct FCGuiSprite")
    A("{")
    A("\tconst char* Name;   // jar sprite path minus 'hud/' (Identifier \"hud/<Name>\")")
    A("\tuint32 AtlasX, AtlasY, W, H;")
    A("\tfloat U0, V0, U1, V1;")
    A("\tuint16 FrameCount;  // 0 = static")
    A("\tuint16 FramesStart; // index into GGuiAnimFrames (valid when FrameCount>0)")
    A("};")
    A(f"static const FCGuiSprite GGuiSprites[GGuiSpriteCount] = {{")
    for i, name in enumerate(names):
        x, y, w, h = content[name]
        fc = frame_info[name][0] and len(frame_info[name][3]) if name in frame_info else 0
        fs = anim_start.get(name, 0)
        A(f"\t{{ \"{name}\", {x}, {y}, {w}, {h}, {x/AW:.9f}f, {y/AH:.9f}f, {(x+w)/AW:.9f}f, {(y+h)/AH:.9f}f, {fc}, {fs} }},")
    A("};")
    A("")
    A("// Animation frames for animated sprites (locator arrows). FrameCount==0 => static.")
    A("struct FCGuiAnimFrame { uint16 SpriteIdx; uint8 StripIndex; uint8 Time; }; // Time = ticks (0 = frametime default)")
    A(f"static const FCGuiAnimFrame GGuiAnimFrames[] = {{")
    for name, idx, t, ft in anim_frames:
        A(f"\t{{ {names.index(name)}, {idx}, {t if t != ft else 0} }}, // {name} frame {idx}")
    A("};")
    A("")
    A("struct FCGuiSpriteAnim { uint16 FrameCount, FrameTime, FrameW, FrameH; };")
    A(f"static const FCGuiSpriteAnim GGuiSpriteAnims[GGuiSpriteCount] = {{")
    for name in names:
        if name in frame_info:
            fW, fH, frametime, frames = frame_info[name]
            A(f"\t{{ {len(frames)}, {frametime}, {fW}, {fH} }}, // {name}")
        else:
            A("\t{ 0, 0, 0, 0 },")
    A("};")
    A("")
    A("inline const FCGuiSprite* GGuiSpriteByName(const char* Name)")
    A("{")
    A("\tfor (uint32 i = 0; i < GGuiSpriteCount; ++i)")
    A("\t\tif (GGuiSprites[i].Name && std::strcmp(GGuiSprites[i].Name, Name) == 0)")
    A("\t\t\treturn &GGuiSprites[i];")
    A("\treturn nullptr;")
    A("}")
    A("")
    A("// ---------------------------------------------------------------------------")
    A("// Layout constants — extracted from 26.4 client source; citation per constant.")
    A("// ---------------------------------------------------------------------------")

    cur_ns = None
    for ns, name, ctype, val, jpath, line, snippet in layout:
        if ns != cur_ns:
            if cur_ns is not None:
                A("}")
            A(f"namespace {ns} {{")
            cur_ns = ns
        vstr = f"{val:.1f}F" if ctype == "float" else str(val)
        A(f"\tstatic const {ctype} {name} = {vstr};\t// {jpath}:{line}  {snippet}")
    if cur_ns is not None:
        A("}")
    A("")

    # extra commented rules (formulas that are not single literals)
    A("// GuiScale rules (formulas):")
    l, s = grab_line("Window", r"public int calculateScale")
    A(f"//   Window.calculateScale(maxScale, enforceUnicode) — Window.java:{l}  {s}")
    l, s = grab_line("Window", r"scale != maxScale")
    A(f"//     scale starts at 1; while (scale != maxScale && scale < fbW && scale < fbH && fbW/(scale+1) >= 320 && fbH/(scale+1) >= 240) scale++  — Window.java:{l}")
    l, s = grab_line("Window", r"if \(enforceUnicode && scale % 2 != 0\)")
    A(f"//     enforceUnicode && scale odd -> scale++  — Window.java:{l}")
    l, s = grab_line("Window", r"this\.guiScaledWidth = ")
    A(f"//   Window.setGuiScale: guiScaledWidth = ceil(framebufferWidth / guiScale), guiScaledHeight = ceil(framebufferHeight / guiScale)  — Window.java:{l}")
    l, s = grab_line("Minecraft", r"int guiScale = this\.window\.calculateScale")
    A(f"//   Minecraft.resizeGui: guiScale = window.calculateScale(options.guiScale(), isEnforceUnicode); window.setGuiScale(guiScale)  — Minecraft.java:{l}")
    l, s = grab_line("GuiGraphicsExtractor", r"public int guiWidth\(\)")
    A(f"//   GuiGraphicsExtractor.guiWidth()/guiHeight() = window.getGuiScaledWidth()/Height()  — GuiGraphicsExtractor.java:{l}")
    A(f"//   Base HUD coordinate space: 320x240 minimum per scale step (see GuiScale::BaseWidth/BaseHeight above).")
    A("")
    A("// HeartType sprite table (Hud.java HeartType enum; getSprite(isHardcore, isHalf, isBlink)):")
    A("//   order: full, fullBlinking, half, halfBlinking, hardcoreFull, hardcoreFullBlinking, hardcoreHalf, hardcoreHalfBlinking")
    A("//   selection: POISON if poison, else WITHER if wither, else FROZEN if fully frozen, else NORMAL (Hud.java:1426-1439);")
    A("//   absorption hearts use ABSORBING (Hud.java:846); CONTAINER always drawn first (Hud.java:839).")
    for tname, sprites in hearts.items():
        A(f"//   {tname}: " + ", ".join(s[len("hud/"):] for s in sprites))
    A("")
    A("// Half-heart rule (Hud.extractHearts, Hud.java:826-859): per containerIndex (right-to-left, row=idx/10, col=idx%10):")
    A("//   container sprite first; halves = containerIndex*2; full if halves < currentHealth, half if halves+1 == currentHealth;")
    A("//   absorption containers (idx >= healthContainerCount) draw ABSORBING full/half by absorptionHalves vs absorption;")
    A("//   blink pass draws oldHealth hearts when blinking; regeneration lifts the offset heart by 2px (Hud.java:835-837);")
    A("//   health<=4 adds nextInt(2) y jitter (Hud.java:831-833).")
    A("// Food (Hud.extractFood, Hud.java:920-953): empty always drawn, full if i*2+1 < food, half if i*2+1 == food;")
    A("//   HUNGER effect swaps to food_*_hunger sprites (Hud.java:929-937).")
    A("// Armor (Hud.extractArmor, Hud.java:783-805): full if i*2+1 < armor, half if ==, empty if >; only when armor > 0.")
    A("// Air (Hud.extractAirBubbles, Hud.java:868-896): full bubbles = ceil((air-2)*10/max); popping bubble at ceil(air*10/max);")
    A("//   empty bubbles = 10 - ceil((air+emptyDelay)*10/max); x = xRight-(b-1)*8-9 (right-to-left).")
    A("// Crosshair attack indicator (Hud.java:440-458): full 16x16 when max-charged; else background 16x4 +")
    A("//   progress strip src 16x4 blitted (16,4,0,0,x,y,progress,4), progress = (int)(strength*17).")
    A("")
    A("} // namespace MCGuiSprites")

    with open(OUT_H, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(L) + "\n")
    print(f"wrote {OUT_H} ({os.path.getsize(OUT_H)/1024:.0f} KiB)")

    # ---------------- gates ----------------
    # G2: count + required subset
    required = ["hotbar", "hotbar_selection", "crosshair",
                "heart/container", "heart/full", "heart/half", "heart/full_blinking", "heart/half_blinking",
                "food_full", "food_half", "food_empty", "food_full_hunger", "food_half_hunger", "food_empty_hunger",
                "armor_full", "armor_half", "armor_empty",
                "experience_bar_background", "experience_bar_progress",
                "air", "air_bursting", "air_empty"]
    miss = [r for r in required if r not in imgs]
    assert not miss, f"G2 FAIL missing required sprites: {miss}"
    print(f"verify G2: {len(names)} sprites == jar hud png count; required subset present — PASS")

    # G3: 5 random rects, crop atlas vs jar source pixel-hash
    rng = random.Random(26404)
    picks = rng.sample(names, 5)
    for name in picks:
        x, y, w, h = content[name]
        crop = atlas.crop((x, y, x + w, y + h))
        ha = hashlib.md5(crop.tobytes()).hexdigest()
        hb = hashlib.md5(imgs[name].tobytes()).hexdigest()
        status = "PASS" if ha == hb else "FAIL"
        print(f"verify G3: {name} rect=({x},{y},{w},{h}) atlas_md5={ha[:12]} src_md5={hb[:12]} {status}")
        assert ha == hb, f"G3 FAIL {name}"

    # layout sanity: no slot overlap (same check as build_atlas)
    slots = [(n, px, py, sw, sh) for n, (px, py, sw, sh) in place.items()]
    for i in range(len(slots)):
        n1, x1, y1, w1, h1 = slots[i]
        assert 0 <= x1 and x1 + w1 <= AW and 0 <= y1 + h1 <= AH, f"{n1} out of bounds"
        for j in range(i + 1, len(slots)):
            n2, x2, y2, w2, h2 = slots[j]
            overlap = not (x1 + w1 + GAP <= x2 or x2 + w2 + GAP <= x1 or y1 + h1 + GAP <= y2 or y2 + h2 + GAP <= y1)
            assert not overlap, f"slot overlap {n1} vs {n2}"
    saved = Image.open(OUT_PNG)
    assert saved.size == (AW, AH)
    print(f"verify packing: {len(slots)} slots non-overlapping, in-bounds, PNG dims {(AW, AH)} — PASS")
    print(f"layout constants emitted: {len(layout)}; animated sprites: {sorted(anims)}; nine-slice: {sorted(nine)}")


if __name__ == "__main__":
    main()