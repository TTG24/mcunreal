#!/usr/bin/env python3
"""P6M — menu/chat/server-list sprite table extractor.

Source data (G:/minecraftunreal/mc264-data/client-26.4.jar):
  assets/minecraft/textures/gui/title/minecraft.png      (1024x256 RGBA logo)
  assets/minecraft/textures/gui/title/edition.png        (512x64; LogoRenderer blits src 128x14 -> dst 128x16)
  assets/minecraft/textures/gui/sprites/widget/button.png            (200x20 mode L)
  assets/minecraft/textures/gui/sprites/widget/button_highlighted.png
  assets/minecraft/textures/gui/sprites/widget/button_disabled.png
  assets/minecraft/textures/gui/sprites/widget/text_field.png        (200x20)
  assets/minecraft/textures/gui/sprites/server_list/ping_1..5.png    (10x8)
  assets/minecraft/textures/gui/sprites/server_list/pinging_1..5.png (10x8)
  assets/minecraft/textures/gui/sprites/server_list/{join,join_highlighted,move_up,
    move_up_highlighted,move_down,move_down_highlighted,incompatible,unreachable}.png
  assets/minecraft/textures/block/dirt.png                          (16x16 menu bg tile)
Layout code (G:/minecraftunreal/java-src/):
  c264/net/minecraft/client/gui/screens/TitleScreen.java            (buttons, logo row, version text)
  c264/net/minecraft/client/gui/components/LogoRenderer.java        (logo blit coords)
  c264/net/minecraft/client/gui/components/ChatComponent.java       (chat area constants)
  c264/net/minecraft/client/gui/screens/multiplayer/JoinMultiplayerScreen.java (footer buttons)
  c264/net/minecraft/client/gui/screens/multiplayer/ServerSelectionList.java   (entry layout)

Emits:
  Source/mcunreal/Public/Generated/MCMenuSprites.generated.h
  Content/MCUnreal/Textures/mcmenu.png  (POT atlas, BLEED=1 + GAP=2, build_gui_sprites.py scheme)

Re-runnable: PYTHONIOENCODING=utf-8 python -I Tools/build_menu_sprites.py
Fails loud (sys.exit) if any expected sprite or java layout pattern stops matching.
"""
import hashlib
import io
import math
import os
import sys
import zipfile

from PIL import Image

JAR = r"G:/minecraftunreal/mc264-data/client-26.4.jar"
REPO = r"G:/minecraftunreal/mcunreal"
SRC = r"G:/minecraftunreal/java-src"
OUT_H = os.path.join(REPO, "Source/mcunreal/Public/Generated/MCMenuSprites.generated.h")
OUT_PNG = os.path.join(REPO, "Content/MCUnreal/Textures/mcmenu.png")

BLEED = 1
GAP = 2

JAR_SPRITES = {
    # atlas name -> jar path
    "title/minecraft": "assets/minecraft/textures/gui/title/minecraft.png",
    "title/edition": "assets/minecraft/textures/gui/title/edition.png",
    "widget/button": "assets/minecraft/textures/gui/sprites/widget/button.png",
    "widget/button_highlighted": "assets/minecraft/textures/gui/sprites/widget/button_highlighted.png",
    "widget/button_disabled": "assets/minecraft/textures/gui/sprites/widget/button_disabled.png",
    "widget/text_field": "assets/minecraft/textures/gui/sprites/widget/text_field.png",
    "server_list/ping_1": "assets/minecraft/textures/gui/sprites/server_list/ping_1.png",
    "server_list/ping_2": "assets/minecraft/textures/gui/sprites/server_list/ping_2.png",
    "server_list/ping_3": "assets/minecraft/textures/gui/sprites/server_list/ping_3.png",
    "server_list/ping_4": "assets/minecraft/textures/gui/sprites/server_list/ping_4.png",
    "server_list/ping_5": "assets/minecraft/textures/gui/sprites/server_list/ping_5.png",
    "server_list/pinging_1": "assets/minecraft/textures/gui/sprites/server_list/pinging_1.png",
    "server_list/pinging_2": "assets/minecraft/textures/gui/sprites/server_list/pinging_2.png",
    "server_list/pinging_3": "assets/minecraft/textures/gui/sprites/server_list/pinging_3.png",
    "server_list/pinging_4": "assets/minecraft/textures/gui/sprites/server_list/pinging_4.png",
    "server_list/pinging_5": "assets/minecraft/textures/gui/sprites/server_list/pinging_5.png",
    "server_list/join": "assets/minecraft/textures/gui/sprites/server_list/join.png",
    "server_list/join_highlighted": "assets/minecraft/textures/gui/sprites/server_list/join_highlighted.png",
    "server_list/move_up": "assets/minecraft/textures/gui/sprites/server_list/move_up.png",
    "server_list/move_up_highlighted": "assets/minecraft/textures/gui/sprites/server_list/move_up_highlighted.png",
    "server_list/move_down": "assets/minecraft/textures/gui/sprites/server_list/move_down.png",
    "server_list/move_down_highlighted": "assets/minecraft/textures/gui/sprites/server_list/move_down_highlighted.png",
    "server_list/incompatible": "assets/minecraft/textures/gui/sprites/server_list/incompatible.png",
    "server_list/unreachable": "assets/minecraft/textures/gui/sprites/server_list/unreachable.png",
    "block/dirt": "assets/minecraft/textures/block/dirt.png",
}

JAVA = {
    "TitleScreen": os.path.join(SRC, "c264/net/minecraft/client/gui/screens/TitleScreen.java"),
    "LogoRenderer": os.path.join(SRC, "c264/net/minecraft/client/gui/components/LogoRenderer.java"),
    "ChatComponent": os.path.join(SRC, "c264/net/minecraft/client/gui/components/ChatComponent.java"),
    "JoinMultiplayerScreen": os.path.join(SRC, "c264/net/minecraft/client/gui/screens/multiplayer/JoinMultiplayerScreen.java"),
    "ServerSelectionList": os.path.join(SRC, "c264/net/minecraft/client/gui/screens/multiplayer/ServerSelectionList.java"),
}

_jcache = {}


def jlines(key):
    if key not in _jcache:
        with open(JAVA[key], encoding="utf-8") as f:
            _jcache[key] = f.read().splitlines()
    return _jcache[key]


def grab(key, pattern, group=1, cast=int):
    """(value, 1-based line of match start, stripped source line). Fails loud."""
    lines = jlines(key)
    text = "\n".join(lines)
    m = re_search(pattern, text)
    if not m:
        sys.exit(f"FATAL: pattern not found in {JAVA[key]}: {pattern}")
    raw = m.group(group)
    val = float(raw.rstrip("Ff")) if cast is float else int(raw, 0)
    line = text.count("\n", 0, m.start()) + 1
    return val, line, lines[line - 1].strip()


import re


def re_search(pattern, text):
    return re.search(pattern, text, re.S)


def build_layout_constants():
    """(namespace, name, ctype, java-key, regex, group, cast)."""
    T, L, C, J, S = "TitleScreen", "LogoRenderer", "ChatComponent", "JoinMultiplayerScreen", "ServerSelectionList"
    E = [
        # ---- Title menu (TitleScreen.init / createNormalMenuOptions) ----
        ("Menu", "ButtonSpacing", "int", T, r"int spacing = (\d+);", 1, int),                      # 24
        ("Menu", "TopPosQuarter", "int", T, r"int topPos = this\.height / (\d+) \+ (\d+);", 1, int),  # 4
        ("Menu", "TopPosOffset", "int", T, r"int topPos = this\.height / \d+ \+ (\d+);", 1, int),     # 48
        ("Menu", "BtnWidth", "int", T, r"\.bounds\(this\.width / 2 - 100, topPos, (\d+), (\d+)\)", 1, int),   # 200
        ("Menu", "BtnHeight", "int", T, r"\.bounds\(this\.width / 2 - 100, topPos, \d+, (\d+)\)", 1, int),    # 20
        ("Menu", "BtnXFromCenter", "int", T, r"\.bounds\(this\.width / 2 - (\d+), topPos, \d+, \d+\)", 1, int),  # 100
        ("Menu", "OptQuitWidth", "int", T, r"\.bounds\(var10002, topPos, (\d+), (\d+)\)\.build\(\)", 1, int),   # 98
        ("Menu", "OptQuitHeight", "int", T, r"\.bounds\(var10002, topPos, \d+, (\d+)\)\.build\(\)", 1, int),    # 20
        ("Menu", "QuitXFromCenter", "int", T, r"new DraftIconButton\(\s*this\.width / 2 \+ (\d+),", 1, int),     # 2
        ("Menu", "IconRowGap", "int", T, r"int totalWidth = numberOfButtons \* buttonWidth \+ \(numberOfButtons - 1\) \* (\d+);", 1, int),  # 4
        ("Menu", "VersionTextX", "int", T, r"graphics\.text\(this\.font, versionString, (\d+), this\.height - \d+, ARGB\.white", 1, int),   # 2
        ("Menu", "VersionTextYFromBottom", "int", T, r"graphics\.text\(this\.font, versionString, \d+, this\.height - (\d+), ARGB\.white", 1, int),  # 10
        # ---- Logo (LogoRenderer.extractRenderState) ----
        ("Logo", "XFromCenter", "int", L, r"int logoX = width / 2 - (\d+);", 1, int),               # 128
        ("Logo", "DefaultY", "int", L, r"this\.extractRenderState\(graphics, width, alpha, (\d+)\);", 1, int),  # 30
        ("Logo", "SrcW", "int", L, r"MINECRAFT_LOGO, logoX, heightOffset, 0\.0F, 0\.0F, (\d+), \d+, \d+, \d+, color", 1, int),   # 256
        ("Logo", "SrcH", "int", L, r"MINECRAFT_LOGO, logoX, heightOffset, 0\.0F, 0\.0F, \d+, (\d+), \d+, \d+, color", 1, int),    # 44
        ("Logo", "DstW", "int", L, r"MINECRAFT_LOGO, logoX, heightOffset, 0\.0F, 0\.0F, \d+, \d+, (\d+), \d+, color", 1, int),    # 256
        ("Logo", "DstH", "int", L, r"MINECRAFT_LOGO, logoX, heightOffset, 0\.0F, 0\.0F, \d+, \d+, \d+, (\d+), color", 1, int),    # 64
        ("Logo", "EditionXFromCenter", "int", L, r"int editionX = width / 2 - (\d+);", 1, int),      # 64
        ("Logo", "EditionYPad", "int", L, r"int y = heightOffset \+ (\d+) - (\d+);", 1, int),        # 44
        ("Logo", "EditionSub", "int", L, r"int y = heightOffset \+ \d+ - (\d+);", 1, int),           # 7
        ("Logo", "EditionDstW", "int", L, r"MINECRAFT_EDITION, editionX, y, 0\.0F, 0\.0F, (\d+), \d+, \d+, \d+, color", 1, int),  # 128
        ("Logo", "EditionDstH", "int", L, r"MINECRAFT_EDITION, editionX, y, 0\.0F, 0\.0F, \d+, \d+, \d+, (\d+), color", 1, int),  # 16
        # ---- Chat area (ChatComponent) ----
        ("Chat", "MaxChatHistory", "int", C, r"private static final int MAX_CHAT_HISTORY = (\d+);", 1, int),       # 100
        ("Chat", "MessageIndent", "int", C, r"private static final int MESSAGE_INDENT = (\d+);", 1, int),           # 4
        ("Chat", "BottomMargin", "int", C, r"private static final int BOTTOM_MARGIN = (\d+);", 1, int),             # 40
        ("Chat", "MsgBottomToTop", "int", C, r"public static final int MESSAGE_BOTTOM_TO_MESSAGE_TOP = (\d+);", 1, int),  # 8
        ("Chat", "MessageHeight", "int", C, r"final int messageHeight = (\d+);", 1, int),                            # 9
        ("Chat", "ChatBottomMarginFormula", "int", C, r"final int chatBottom = Mth\.floor\(\(screenHeight - (\d+)\) / scale\);", 1, int),  # 40
        # ---- Multiplayer screen (JoinMultiplayerScreen) ----
        ("SrvList", "EntryHeight", "int", J, r"this\.layout\.getHeaderHeight\(\), (\d+)\)\);", 1, int),               # 36
        ("SrvList", "FooterSpacing", "int", J, r"LinearLayout\.vertical\(\)\.spacing\((\d+)\)", 1, int),              # 4
        ("SrvList", "TopFooterBtnW", "int", J, r"selectServer\.select.*?\.width\((\d+)\)\.build\(\)", 1, int),         # 100
        ("SrvList", "BottomFooterBtnW", "int", J, r"selectServer\.edit.*?\.width\((\d+)\)\.build\(\)", 1, int),        # 74
        # ---- Server entry render (ServerSelectionList.OnlineServerEntry.extractContent) ----
        ("SrvList", "NameXPad", "int", S, r"this\.serverData\.name, this\.getContentX\(\) \+ (\d+) \+ (\d+), this\.getContentY\(\) \+ (\d+), -1\);", 1, int),   # 32
        ("SrvList", "NameXPad2", "int", S, r"this\.serverData\.name, this\.getContentX\(\) \+ 32 \+ (\d+), this\.getContentY\(\) \+ \d+, -1\);", 1, int),     # 3
        ("SrvList", "NameYPad", "int", S, r"this\.serverData\.name, this\.getContentX\(\) \+ 32 \+ \d+, this\.getContentY\(\) \+ (\d+), -1\);", 1, int),     # 1
        ("SrvList", "MotdYPad", "int", S, r"lines\.get\(i\), this\.getContentX\(\) \+ 32 \+ \d+, this\.getContentY\(\) \+ (\d+) \+ 9 \* i, -8355712\);", 1, int),  # 12
        ("SrvList", "MotdLinePitch", "int", S, r"lines\.get\(i\), this\.getContentX\(\) \+ 32 \+ \d+, this\.getContentY\(\) \+ \d+ \+ (\d+) \* i, -8355712\);", 1, int),  # 9
        ("SrvList", "MotdMaxLines", "int", S, r"i < Math\.min\(lines\.size\(\), (\d+)\)", 1, int),                    # 2
        ("SrvList", "MotdColor", "int", S, r"lines\.get\(i\), this\.getContentX\(\) \+ 32 \+ \d+, this\.getContentY\(\) \+ \d+ \+ \d+ \* i, (-\d+)\);", 1, int),  # -8355712
        ("SrvList", "StatusIconW", "int", S, r"this\.statusIcon, statusIconX, this\.getContentY\(\), (\d+), (\d+)\);", 1, int),  # 10
        ("SrvList", "StatusIconH", "int", S, r"private static final int STATUS_ICON_HEIGHT = (\d+);", 1, int),        # 8
        ("SrvList", "StatusIconRightPad", "int", S, r"int statusIconX = this\.getContentRight\(\) - (\d+) - (\d+);", 1, int),  # 10 (+5)
        ("SrvList", "StatusYPad", "int", S, r"graphics\.text\(this\.minecraft\.font, status, statusX, this\.getContentY\(\) \+ (\d+), -8355712\);", 1, int),  # 1
        ("SrvList", "StatusGapToIcon", "int", S, r"int statusX = statusIconX - statusWidth - (\d+);", 1, int),        # 5
        ("SrvList", "ErrColor", "int", S, r'CANT_CONNECT_TEXT = Component\.translatable\("multiplayer\.status\.cannot_connect"\)\.withColor\((-?\d+)\);', 1, int),  # -65536
        ("SrvList", "PingAnimDivisor", "int", S, r"int iconIndex = \(int\)\(Util\.getMillis\(\) / (\d+)L \+ index \* 2 & 7L\);", 1, int),  # 100
    ]
    out = []
    for ns, name, ctype, jkey, pat, grp, cast in E:
        try:
            val, line, snippet = grab(jkey, pat, grp if grp else 1, cast)
        except (IndexError, ValueError, TypeError) as e:
            sys.exit(f"FATAL: {name} ({jkey}) pattern={pat} grp={grp}: {e}")
        out.append((ns, name, ctype, val, JAVA[jkey], line, snippet))
    return out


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
        if sw > width:
            return None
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


def main():
    zf = zipfile.ZipFile(JAR)
    imgs = {}
    modes = {}
    for name, path in JAR_SPRITES.items():
        if path not in zf.namelist():
            sys.exit(f"FATAL: jar missing {path}")
        im = Image.open(io.BytesIO(zf.read(path)))
        modes[name] = im.mode
        # mode L (grayscale) buttons -> RGBA=(L,L,L,255); P/RGBA -> RGBA
        if im.mode == "L":
            g = im.convert("L")
            rgba = Image.new("RGBA", g.size)
            px = g.load()
            op = rgba.load()
            for yy in range(g.height):
                for xx in range(g.width):
                    v = px[xx, yy]
                    op[xx, yy] = (v, v, v, 255)
            imgs[name] = rgba
        else:
            imgs[name] = im.convert("RGBA")
    print(f"jar sprites: {len(imgs)}; modes: {modes}")

    layout = build_layout_constants()

    order = sorted(imgs, key=lambda k: (-(imgs[k].height + 2 * BLEED), -(imgs[k].width + 2 * BLEED), k))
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
        if H >= needed_h and W * H <= 1.35 * (needed_h * W):
            break
    place, needed_h, AW, AH = best
    print(f"atlas: {AW}x{AH} (needed {needed_h}px, slots {len(place)}, bleed {BLEED}, gap {GAP})")

    atlas = Image.new("RGBA", (AW, AH), (0, 0, 0, 0))
    content = {}
    for name in imgs:
        px, py, sw, sh = place[name]
        atlas.paste(bleed_image(imgs[name]), (px, py))
        w, h = imgs[name].size
        content[name] = (px + BLEED, py + BLEED, w, h)

    os.makedirs(os.path.dirname(OUT_PNG), exist_ok=True)
    atlas.save(OUT_PNG)
    print(f"wrote {OUT_PNG} ({os.path.getsize(OUT_PNG)/1024:.0f} KiB)")

    def cident(name):
        return "MCMENU_" + name.upper().replace("/", "_").replace(".", "_")

    names = list(imgs)
    L = []
    A = L.append
    A("// MCMenuSprites.generated.h — GENERATED by Tools/build_menu_sprites.py — do not edit by hand.")
    A("// Standalone-compilable (C++17): only CoreMinimal.h dependency; GMenuSpriteByName uses std::strcmp.")
    A("//")
    A("// Origin data (G:/minecraftunreal/mc264-data/client-26.4.jar): title logo, widget buttons/text_field,")
    A("//   server_list ping/pinging/join/move/incompatible/unreachable sprites, block/dirt menu background tile.")
    A("// Layout code (G:/minecraftunreal/java-src/): every constant below carries a")
    A("//   // <path>.java:<line> citation computed by the extractor from the 26.4 sources.")
    A("// Atlas: POT, BLEED=1 outward edge-replicated gutter + GAP=2 between slots (build_gui_sprites.py scheme).")
    A("// Mode-L grayscale widget buttons (button*.png) converted RGBA=(L,L,L,255) — vanilla renders them via")
    A("//   GuiPipeline.BLENDED_GRAY-style tint; our MakeBox with white tint reproduces that.")
    A("#pragma once")
    A("")
    A("#include \"CoreMinimal.h\"")
    A("#include <cstring>")
    A("")
    A("namespace MCMenuSprites {")
    A("")
    A(f"static const uint32 GMenuAtlasWidth = {AW};")
    A(f"static const uint32 GMenuAtlasHeight = {AH};")
    A(f"static const uint32 GMenuAtlasBleed = {BLEED};")
    A(f"static const uint32 GMenuAtlasGap = {GAP};")
    A(f"static const uint32 GMenuSpriteCount = {len(names)};")
    A("")
    A("enum EMenuSpriteId {")
    for i, name in enumerate(names):
        A(f"\t{cident(name)} = {i},")
    A("};")
    A("")
    A("// Content rect in atlas pixels (bleed gutter excluded); W/H == source PNG size.")
    A("struct FCMenuSprite")
    A("{")
    A("\tconst char* Name;   // atlas name (jar path minus textures/)")
    A("\tuint32 AtlasX, AtlasY, W, H;")
    A("\tfloat U0, V0, U1, V1;")
    A("};")
    A(f"static const FCMenuSprite GMenuSprites[GMenuSpriteCount] = {{")
    for i, name in enumerate(names):
        x, y, w, h = content[name]
        A(f"\t{{ \"{name}\", {x}, {y}, {w}, {h}, {x/AW:.9f}f, {y/AH:.9f}f, {(x+w)/AW:.9f}f, {(y+h)/AH:.9f}f }},")
    A("};")
    A("")
    A("inline const FCMenuSprite* GMenuSpriteByName(const char* Name)")
    A("{")
    A("\tfor (uint32 i = 0; i < GMenuSpriteCount; ++i)")
    A("\t\tif (GMenuSprites[i].Name && std::strcmp(GMenuSprites[i].Name, Name) == 0)")
    A("\t\t\treturn &GMenuSprites[i];")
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
        A(f"\tstatic const {ctype} {name} = {vstr};\t// {jpath.split('mc264src')[-1].lstrip('/') if 'mc264src' in jpath else jpath}:{line}  {snippet}")
    if cur_ns is not None:
        A("}")
    A("")
    A("// Menu background: panorama sprites (textures/gui/title/background/panorama_*.png) are 1x1")
    A("//   placeholders in the 26.4 jar (69 bytes each) -> dirt tile 4x4 repeat tinted, per TASK-P6M allowance.")
    A("// Chat fade (ChatComponent.AlphaCalculator.timeBased): tickDelta = now - addedTime (ticks);")
    A("//   t = 1 - tickDelta/200; t *= 10; clamp 0..1; t *= t  -> full opacity 180 ticks, 20-tick fade = 10s total.")
    A("// Legacy section-sign color codes in MOTD/chat map via ChatFormatting (m264 .../chat/ChatFormatting.java).")
    A("")
    A("} // namespace MCMenuSprites")

    with open(OUT_H, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(L) + "\n")
    print(f"wrote {OUT_H} ({os.path.getsize(OUT_H)/1024:.0f} KiB)")

    # gates
    required = ["title/minecraft", "widget/button", "widget/button_highlighted", "widget/button_disabled",
                "widget/text_field", "server_list/ping_1", "server_list/pinging_1", "block/dirt"]
    miss = [r for r in required if r not in imgs]
    assert not miss, f"missing required sprites: {miss}"
    print(f"verify: {len(names)} sprites, required subset present — PASS")

    # 5 random rect pixel-hash check
    import random
    rng = random.Random(26406)
    for name in rng.sample(names, 5):
        x, y, w, h = content[name]
        crop = atlas.crop((x, y, x + w, y + h))
        ha = hashlib.md5(crop.tobytes()).hexdigest()
        hb = hashlib.md5(imgs[name].tobytes()).hexdigest()
        print(f"verify rect {name} ({x},{y},{w},{h}) md5 {ha[:12]} vs {hb[:12]} {'PASS' if ha==hb else 'FAIL'}")
        assert ha == hb, f"rect mismatch {name}"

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
    print(f"layout constants emitted: {len(layout)}")


if __name__ == "__main__":
    main()