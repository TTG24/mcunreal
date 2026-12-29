#!/usr/bin/env python3
"""P5F — item icon atlas + wire-id tables extractor.

Source data (G:/minecraftunreal/mc264-data/client-26.4.jar):
  assets/minecraft/models/item/*.json      layer0 resolution chain (parent inheritance)
  assets/minecraft/models/block/*.json    block-item fallback (no models/item/<name>.json exists
                                           for block items — stone.json is NOT in the jar)
  assets/minecraft/textures/item/*.png    ~837 flat sprites (task card: ~836)
  assets/minecraft/textures/block/*.png   block texture fallback
  assets/minecraft/blockstates/*.json     26.4 waxed copper: no models/textures of its own,
                                          blockstate points at the base model
                                          (waxed_copper_block.json -> block/copper_block)

Registration order (G:/minecraftunreal/java-src/):
  m264/net/minecraft/world/item/Items.java          1246 `public static final Item X = ...` fields,
                                                    wire id = declaration order, 0-based (air=0).
                                                    Sole registration site: registerItem/registerBlock
                                                    helpers -> Registry.register(BuiltInRegistries.ITEM, id, item).
                                                    + 20 `ColorCollection<Item>` fields x16 (DyeColor
                                                    record order) + 15 `WeatheringCopperCollection<Item>`
                                                    fields x8: registration order = weathering
                                                    (unaffected/exposed/weathered/oxidized) then waxed x4
                                                    (WeatheringCopperCollection.java forEach :66-76,
                                                    ByState.create(v)=v x4 :132-134); names =
                                                    PREFIXES[i] + weathering-side name
                                                    (prefixWithState :25-27, PREFIXES :20-23).
                                                    COPPER_BLOCK special names
                                                    ("copper_block","copper","copper","copper")
                                                    BlockItemIds.java:814-820; other 14 via
                                                    createSimpleCopper(base) BlockItemIds.java:841-843.
  m264/net/minecraft/references/ItemIds.java        FIELD = create("path")  (302 entries)
  m264/net/minecraft/references/BlockItemIds.java   FIELD = BlockItemId.create("block"[, "item"])
                                                    (793 entries; 2-arg overload: item path = 2nd arg,
                                                     BlockItemId.java:12-19)
  m264/net/minecraft/core/component/DataComponents.java  123 fields :117-456, wire id = declaration
                                                    order; kind classified from the
                                                    networkSynchronized(...) codec expression per field.

Wire formats implemented in the generated C++ skipper (MCConnection.cpp container cases):
  ItemStack.OPTIONAL (ItemStack.java:125,:172-197): varint count; <=0 empty; else varint item id
    + DataComponentPatch (DataComponentPatch.java:64-93: varint posCount + varint negCount;
    positive = varint type id + payload; negative = varint id only).
  Component payloads: Tool.java:27-36 + Rule :68-76; Weapon.java:19-20;
    Enchantable.java:14 (varint); Repairable.java:18-19 (holderSet(ITEM));
    ItemAttributeModifiers.java:39-40 + Entry (~:295-312) + Display (:126-160);
    AttributeModifier.java:22-27 (Identifier + DOUBLE + enum varint);
    EquipmentSlotGroup.java:26 (enumCodec varint);
    FoodProperties.java:30-36 (VAR_INT + FLOAT + BOOL);
    Consumable.java:49-61 (FLOAT + enum varint + optional IDENT + BOOL + consume-effect list);
    ConsumeEffect.java:16-40 (registry varint id 0-4 + per-type payload; ByteBufCodecs.registry
    .dispatch); ConsumeEffect types: apply_effects=remove_effects=clear_all_effects=
    teleport_randomly=play_sound (registration order :25-40).
    Equippable.java:63-84 composite; EquipmentSlot enumCodec varint (EquipmentSlot.java:23);
    ResourceKey.streamCodec = Identifier UTF string (ResourceKey.java); optional = BOOL + payload
    (ByteBufCodecs.java:412-425); either = BOOL(true=left) + payload (:580-595);
    holderSet = VarInt(count+1); -1 -> named tag Identifier string; else direct holder varints
    (ByteBufCodecs.java:712-730); list = VarInt count + elements; BlockPos = LONG
    (FriendlyByteBuf.java:296-298).

Emits:
  Content/MCUnreal/Textures/mcitems.png   (POT atlas, BLEED=1 + GAP=2, build_gui_sprites.py scheme)
  Source/mcunreal/Public/Generated/MCItemIcons.generated.h
    GItemIcons[1686]  wire id -> atlas rect + UV
    GItemNames[1686]  wire id -> jar item path (for logs)
    GCompTypes[123]   wire id -> {name, kind} for the container-case component skipper

Re-runnable: PYTHONIOENCODING=utf-8 python Tools/build_item_icons.py
Fails loud (sys.exit) on count/pattern mismatches.
"""
import json
import os
import re
import sys
import zipfile

from PIL import Image

JAR = r"G:/minecraftunreal/mc264-data/client-26.4.jar"
REPO = r"G:/minecraftunreal/mcunreal"
SRC = r"G:/minecraftunreal/java-src"
OUT_H = os.path.join(REPO, "Source/mcunreal/Public/Generated/MCItemIcons.generated.h")
OUT_PNG = os.path.join(REPO, "Content/MCUnreal/Textures/mcitems.png")

BLEED = 1
GAP = 2

ITEMS_JAVA = os.path.join(SRC, "m264/net/minecraft/world/item/Items.java")
ITEMIDS_JAVA = os.path.join(SRC, "m264/net/minecraft/references/ItemIds.java")
BLOCKITEMIDS_JAVA = os.path.join(SRC, "m264/net/minecraft/references/BlockItemIds.java")
DATACOMP_JAVA = os.path.join(SRC, "m264/net/minecraft/core/component/DataComponents.java")

EXPECTED_ITEM_FIELDS = 1246
EXPECTED_COMP_FIELDS = 123


def die(msg):
    print("FATAL:", msg)
    sys.exit(1)


def read_java(path):
    with open(path, encoding="utf-8") as f:
        return f.read().splitlines()


def parse_fields(lines, decl_pat, expect):
    """Join multi-line `public static final X NAME = ...;` fields; return [(NAME, init)]."""
    fields = []
    cur = None
    startpat = re.compile(decl_pat)
    for ln in lines:
        if cur is not None:
            cur[1].append(ln)
            if ln.rstrip().endswith(");"):
                fields.append((cur[0], " ".join(x.strip() for x in cur[1])))
                cur = None
            continue
        m = startpat.search(ln)
        if m:
            if ln.rstrip().endswith(");"):
                fields.append((m.group(1), m.group(2)))
            else:
                cur = [m.group(1), [m.group(2)]]
    if cur is not None:
        die("dangling field at EOF")
    if len(fields) != expect:
        die(f"field count {len(fields)} != expected {expect}")
    return fields


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    zf = zipfile.ZipFile(JAR)
    jar_names = set(zf.namelist())

    # ---- item wire ids ----------------------------------------------------------
    # Items.java: 1246 `public static final Item X` fields + 20 `ColorCollection<Item>`
    # fields (each registering 16 items in DyeColor record order, ColorCollection.java:14-36
    # VALUES/NAMES) + 15 `WeatheringCopperCollection<Item>` fields (each registering 8 items:
    # weathering unaffected/exposed/weathered/oxidized then waxed x4,
    # WeatheringCopperCollection.java:66-76) -> 1246 + 320 + 120 = 1686 wire ids, air=0,
    # declaration order.
    decl_re = re.compile(r'public static final (Item|ColorCollection<Item>|WeatheringCopperCollection<Item>) (\w+) = (.*)$')
    typed = []
    lines = read_java(ITEMS_JAVA)
    cur = None
    for ln in lines:
        if cur is not None:
            cur[2].append(ln)
            if ln.rstrip().endswith(");"):
                typed.append(cur)
                cur = None
            continue
        m = decl_re.search(ln)
        if m:
            if ln.rstrip().endswith(");"):
                typed.append([m.group(1), m.group(2), [m.group(3)]])
            else:
                cur = [m.group(1), m.group(2), [m.group(3)]]
    if cur is not None:
        die("Items.java dangling field at EOF")
    EXPECTED_TOTAL = EXPECTED_ITEM_FIELDS + 20 * 16 + 15 * 8  # 1246 + 320 + 120 = 1686
    if len(typed) != EXPECTED_ITEM_FIELDS + 20 + 15:
        die(f"Items.java fields {len(typed)} != {EXPECTED_ITEM_FIELDS + 20 + 15}")

    def simple_map(path, pat):
        return dict((m.group(1), m.group(2)) for m in re.finditer(pat, "\n".join(read_java(path))))

    # ItemIds.java factories (ItemIds.java:479-503):
    #   create("p") | createSpawnEgg(EntityTypeIds.X) -> p+"_spawn_egg" (:495-497)
    #   createMusicDisc(JukeboxSongs.X) -> "music_disc_"+p (:491-493)
    #   createPotterySherd(DecoratedPotPatterns.X) -> p+"_pottery_sherd" (:483-485)
    #   createArmorTrimSmithingTemplate(TrimPatterns.X) -> p+"_armor_trim_smithing_template" (:487-489)
    #   createSimpleColored(base) -> ColorCollection "<color>_<base>" (:499-502, prefixWithColor ColorCollection.java:61-63)
    itemid_src = "\n".join(read_java(ITEMIDS_JAVA))
    etype = simple_map(os.path.join(SRC, "m264/net/minecraft/world/entity/EntityTypeIds.java"),
                       r'(\w+) = create\("([^"]+)"\)')
    songs = simple_map(os.path.join(SRC, "m264/net/minecraft/world/item/JukeboxSongs.java"),
                       r'(\w+) = create\("([^"]+)"\)')
    pots = simple_map(os.path.join(SRC, "m264/net/minecraft/world/level/block/entity/DecoratedPotPatterns.java"),
                      r'(\w+) = create\("([^"]+)"\)')
    trims = simple_map(os.path.join(SRC, "m264/net/minecraft/world/item/equipment/trim/TrimPatterns.java"),
                       r'(\w+) = registryKey\("([^"]+)"\)')
    itemids = {}
    itemids_colored = {}
    for m in re.finditer(r'(\w+) = create\("([^"]+)"\)', itemid_src):
        itemids[m.group(1)] = m.group(2)
    for m in re.finditer(r'(\w+) = createSpawnEgg\(EntityTypeIds\.(\w+)\)', itemid_src):
        if m.group(2) not in etype:
            die(f"ItemIds {m.group(1)}: EntityTypeIds.{m.group(2)} unknown")
        itemids[m.group(1)] = etype[m.group(2)] + "_spawn_egg"
    for m in re.finditer(r'(\w+) = createMusicDisc\(JukeboxSongs\.(\w+)\)', itemid_src):
        if m.group(2) not in songs:
            die(f"ItemIds {m.group(1)}: JukeboxSongs.{m.group(2)} unknown")
        itemids[m.group(1)] = "music_disc_" + songs[m.group(2)]
    for m in re.finditer(r'(\w+) = createPotterySherd\(DecoratedPotPatterns\.(\w+)\)', itemid_src):
        if m.group(2) not in pots:
            die(f"ItemIds {m.group(1)}: DecoratedPotPatterns.{m.group(2)} unknown")
        itemids[m.group(1)] = pots[m.group(2)] + "_pottery_sherd"
    for m in re.finditer(r'(\w+) = createArmorTrimSmithingTemplate\(TrimPatterns\.(\w+)\)', itemid_src):
        if m.group(2) not in trims:
            die(f"ItemIds {m.group(1)}: TrimPatterns.{m.group(2)} unknown")
        itemids[m.group(1)] = trims[m.group(2)] + "_armor_trim_smithing_template"
    for m in re.finditer(r'(\w+) = createSimpleColored\("([^"]+)"\)', itemid_src):
        itemids_colored[m.group(1)] = m.group(2)
    # BlockItemIds.java: BlockItemId.create("p"[, "item"]) + createSimpleColored(:836-838)
    blockid_src = "\n".join(read_java(BLOCKITEMIDS_JAVA))
    blockids = {}
    blockids_colored = {}
    for m in re.finditer(r'(\w+) = BlockItemId\.create\("([^"]+)"\)', blockid_src):
        blockids[m.group(1)] = m.group(2)
    for m in re.finditer(r'(\w+) = BlockItemId\.create\("([^"]+)",\s*"([^"]+)"\)', blockid_src):
        blockids[m.group(1)] = m.group(3)  # item path = 2nd arg (BlockItemId.java:12-15)
    for m in re.finditer(r'(\w+) = createSimpleColored\("([^"]+)"\)', blockid_src):
        blockids_colored[m.group(1)] = m.group(2)
    # WeatheringCopper: createSimpleCopper(base) -> weathering-side names (base x4)
    # (BlockItemIds.java:841-843 + WeatheringCopperCollection.create/same :29-34,
    #  ByState.create(v)=v x4 :132-134); COPPER_BLOCK uses COPPER_BLOCK_SPECIAL_NAMES
    # ("copper_block","copper","copper","copper") via prefixWithState(same(...)) (:814-820).
    blockids_copper = {}
    for m in re.finditer(r'(\w+) = createSimpleCopper\("([^"]+)"\)', blockid_src):
        blockids_copper[m.group(1)] = (m.group(2), m.group(2), m.group(2), m.group(2))
    m = re.search(r'COPPER_BLOCK_SPECIAL_NAMES = new WeatheringCopperCollection\.ByState<>\(\s*'
                  r'"([^"]+)",\s*"([^"]+)",\s*"([^"]+)",\s*"([^"]+)"\s*\)', blockid_src)
    if not m:
        die("COPPER_BLOCK_SPECIAL_NAMES not found in BlockItemIds.java")
    blockids_copper["COPPER_BLOCK"] = m.groups()
    print(f"ItemIds: {len(itemids)} plain/factory + {len(itemids_colored)} colored; "
          f"BlockItemIds: {len(blockids)} + {len(blockids_colored)} colored + {len(blockids_copper)} copper")

    # DyeColor NAMES order = ColorCollection record field order (ColorCollection.java:14-16)
    COLORS = ["white", "orange", "magenta", "light_blue", "yellow", "lime", "pink", "gray",
              "light_gray", "cyan", "purple", "blue", "brown", "green", "red", "black"]

    def expand_colored(colmap, field, name):
        base = colmap.get(field)
        if base is None:
            die(f"colored item {name}: {field} is not a createSimpleColored entry")
        return [(name, c + "_" + base) for c in COLORS]

    # WeatheringCopperCollection registration order: weathering (unaffected, exposed,
    # weathered, oxidized) then waxed x4 (forEach :66-76); name = PREFIXES[i] +
    # weathering-side name (prefixWithState :25-27, PREFIXES :20-23).
    WCC_PRE = (("", "exposed_", "weathered_", "oxidized_"),
               ("waxed_", "waxed_exposed_", "waxed_weathered_", "waxed_oxidized_"))

    def expand_wcc(field, name):
        wnames = blockids_copper.get(field)
        if wnames is None:
            die(f"wcc item {name}: BlockItemIds.{field} has no createSimpleCopper/COPPER_BLOCK definition")
        return ([(name, WCC_PRE[0][i] + wnames[i]) for i in range(4)] +
                [(name, WCC_PRE[1][i] + wnames[i]) for i in range(4)])

    wire = []  # (wireId, fieldName, itemPath)
    ncol = 0
    nwcc = 0
    for kind, name, initlines in typed:
        init = " ".join(x.strip() for x in initlines)
        if kind.startswith("WeatheringCopper"):
            nwcc += 1
            refs_b = re.findall(r'BlockItemIds\.(\w+)', init)
            if not refs_b:
                die(f"wcc item {name}: no BlockItemIds reference: {init[:120]}")
            wire.extend(expand_wcc(refs_b[0], name))
        elif kind.startswith("ColorCollection"):
            ncol += 1
            refs_b = re.findall(r'BlockItemIds\.(\w+)', init)
            refs_i = re.findall(r'(?<!Block)ItemIds\.(\w+)', init)
            if refs_b:
                wire.extend(expand_colored(blockids_colored, refs_b[0], name))
            elif refs_i:
                wire.extend(expand_colored(itemids_colored, refs_i[0], name))
            else:
                die(f"colored item {name}: no ItemIds/BlockItemIds collection reference: {init[:120]}")
        else:
            refs_b = re.findall(r'BlockItemIds\.(\w+)', init)
            refs_i = re.findall(r'(?<!Block)ItemIds\.(\w+)', init)
            if refs_b:
                if refs_b[0] not in blockids:
                    die(f"item {name}: BlockItemIds.{refs_b[0]} not in BlockItemIds.java")
                wire.append((name, blockids[refs_b[0]]))
            elif refs_i:
                if refs_i[0] not in itemids:
                    die(f"item {name}: ItemIds.{refs_i[0]} not in ItemIds.java")
                wire.append((name, itemids[refs_i[0]]))
            else:
                die(f"item {name}: no ItemIds/BlockItemIds reference in: {init[:120]}")
    if ncol != 20 or nwcc != 15:
        die(f"collection fields: colored {ncol} != 20, wcc {nwcc} != 15")
    if len(wire) != EXPECTED_TOTAL:
        die(f"wire table {len(wire)} != {EXPECTED_TOTAL}")
    wire = [(i, n, p) for i, (n, p) in enumerate(wire)]
    paths = [p for _, _, p in wire]
    dup = len(paths) - len(set(paths))
    if dup:
        die(f"{dup} duplicate item paths in wire table")
    print(f"wire ids: {len(wire)} ({EXPECTED_ITEM_FIELDS} plain + 20 colored x16 + 15 wcc x8)")

    # ---- default max_damage per item ------------------------------------------------
    # The server only syncs the max_damage component when it was explicitly set on the
    # stack; the item-TYPE default lives in Item.Properties (Item.java:429-431
    # durability(N) -> component(MAX_DAMAGE, N)):
    #   explicit .durability(N)                    e.g. ELYTRA 432 (Items.java:1498),
    #                                              FLINT_AND_STEEL/BRUSH 64 (:1551,:2764)
    #   sword/pickaxe/axe/shovel/hoe(ToolMaterial) -> ToolMaterial.durability
    #                                              (ToolMaterial.java:24-30: WOOD 59,
    #                                               STONE 131, COPPER 190, IRON 250,
    #                                               DIAMOND 1561, GOLD 32, NETHERITE 2031)
    #   humanoidArmor(ArmorMaterials.M, ArmorType.T) -> ArmorType.unitDurability x
    #                                              ArmorMaterial multiplier
    #                                              (ArmorType.java:6-10,26-28;
    #                                               ArmorMaterials.java:8-38)
    TOOLMAT_DUR = {"WOOD": 59, "STONE": 131, "COPPER": 190, "IRON": 250,
                   "DIAMOND": 1561, "GOLD": 32, "NETHERITE": 2031}
    ARMOR_MULT = {"LEATHER": 5, "COPPER": 11, "CHAINMAIL": 15, "IRON": 15, "GOLD": 7,
                  "DIAMOND": 33, "TURTLE_SCUTE": 25, "NETHERITE": 37, "ARMADILLO_SCUTE": 4}
    ARMOR_UNIT = {"HELMET": 11, "CHESTPLATE": 16, "LEGGINGS": 15, "BOOTS": 13, "BODY": 16}

    def default_max_damage(init):
        m = re.search(r'\bdurability\((\d+)\)', init)
        if m:
            return int(m.group(1))
        m = re.search(r'ToolMaterial\.(\w+)', init)
        if m and m.group(1) in TOOLMAT_DUR:
            return TOOLMAT_DUR[m.group(1)]
        m = re.search(r'humanoidArmor\(ArmorMaterials\.(\w+),\s*ArmorType\.(\w+)\)', init)
        if m and m.group(1) in ARMOR_MULT and m.group(2) in ARMOR_UNIT:
            return ARMOR_UNIT[m.group(2)] * ARMOR_MULT[m.group(1)]
        return 0

    maxdmg_of = {}
    for kind, name, initlines in typed:
        maxdmg_of[name] = default_max_damage(" ".join(x.strip() for x in initlines))
    maxdmg = [maxdmg_of[n] for _, n, _ in wire]
    print(f"default max_damage: {sum(1 for v in maxdmg if v)} items; "
          f"diamond_sword={maxdmg[1073] if len(maxdmg) > 1073 else '?'} "
          f"diamond_pickaxe={maxdmg_of.get('DIAMOND_PICKAXE')} "
          f"diamond_chestplate={maxdmg_of.get('DIAMOND_CHESTPLATE')}")

    # ---- texture resolution -------------------------------------------------------
    model_cache = {}

    def model_merged(kind, path, depth=0):
        """assets/minecraft/models/<kind>/<path>.json -> merged textures dict over the
        parent chain (child overrides parent), or None if the model is absent."""
        if depth > 8:
            return None
        key = (kind, path)
        if key in model_cache:
            return model_cache[key]
        model_cache[key] = None  # cycle guard
        mpath = f"assets/minecraft/models/{kind}/{path}.json"
        if mpath not in jar_names:
            return None
        try:
            j = json.loads(zf.read(mpath))
        except Exception:
            return None
        textures = {}
        parent = j.get("parent")
        if isinstance(parent, str):
            # parent forms: "path" | "namespace:path" | "namespace:block/path" (ResourceLocation)
            p = parent.split(":", 1)
            loc = p[1] if len(p) == 2 else parent
            if "/" in loc:
                pk, pp = loc.split("/", 1)
                ptxt = model_merged(pk, pp, depth + 1)
            else:
                ptxt = model_merged(kind, loc, depth + 1)
            if ptxt:
                textures.update(ptxt)
        textures.update(j.get("textures", {}) or {})
        model_cache[key] = textures
        return textures

    def model_layer0(kind, path):
        """Effective layer0-equivalent texture ref for a model, or None.
        item models use layer0; block models use all/side (cube templates) or wall
        (26.4 walls: <block>_wall_side.json, e.g. tuff_wall_side -> block/tuff).
        "#" values are texture references resolved elsewhere — skipped."""
        textures = model_merged(kind, path)
        if not textures:
            return None
        for k in ("layer0", "all", "side", "wall", "particle", "texture", "wool", "bottom", "top"):
            v = textures.get(k)
            if isinstance(v, str) and not v.startswith("#"):
                return v
        return None

    def layer0_to_png(l0):
        if not isinstance(l0, str):
            return None
        p = l0.split(":", 1)
        rel = p[1] if len(p) == 2 else l0
        cand = f"assets/minecraft/textures/{rel}.png"
        return cand if cand in jar_names else None

    def model_layers_item(item_path):
        """Ordered layer0..layerN texture refs of an item model (merged over the
        parent chain), or None if the model has no layer keys. Layered item models
        (leather armour = base + overlay, potion = overlay + bottle, ...): vanilla
        renders layer0 at the bottom and higher layers on top, undyed."""
        textures = model_merged("item", item_path)
        if not textures:
            return None
        refs = []
        i = 0
        while True:
            v = textures.get(f"layer{i}")
            if not (isinstance(v, str) and not v.startswith("#")):
                break
            refs.append(v)
            i += 1
        return refs or None

    def resolve(item_path):
        chain = []
        l0 = model_layer0("item", item_path)
        if l0:
            png = layer0_to_png(l0)
            if png:
                return png, "item-model"
            chain.append(f"item-model layer0 '{l0}' -> png missing")
        cand = f"assets/minecraft/textures/item/{item_path}.png"
        if cand in jar_names:
            return cand, "textures/item"
        # 26.4 numbered item-texture variants (compass_00..31 etc.): no <name>.json/<name>.png,
        # use frame _00.
        cand = f"assets/minecraft/textures/item/{item_path}_00.png"
        if cand in jar_names:
            return cand, "textures/item_00"
        chain.append("textures/item png missing")
        l0 = model_layer0("block", item_path)
        if l0:
            png = layer0_to_png(l0)
            if png:
                return png, "block-model"
            chain.append(f"block-model layer0 '{l0}' -> png missing")
        # 26.4 multi-part blocks have no models/block/<p>.json; the sub-models are
        # <base>_wall_side (walls), <p>_side (fences), <p>_0 (suspicious_sand),
        # <p>_stage0 (shelf_mushroom). Try each, first hit wins.
        for suf in ("_wall_side", "_side", "_0", "_stage0"):
            base = item_path[:-5] if (suf == "_wall_side" and item_path.endswith("_wall")) else item_path
            l0 = model_layer0("block", base + suf)
            if l0:
                png = layer0_to_png(l0)
                if png:
                    return png, f"block-model{suf}"
                chain.append(f"{suf} layer0 '{l0}' -> png missing")
        cand = f"assets/minecraft/textures/block/{item_path}.png"
        if cand in jar_names:
            return cand, "textures/block"
        chain.append("textures/block png missing")
        # 26.4 waxed copper (60 items) has NO models/item, models/block or textures png of
        # its own; its blockstate points at the base model (e.g.
        # blockstates/waxed_copper_block.json -> model minecraft:block/copper_block).
        # Block items resolve their icon through the blockstate, so take the "" variant
        # if present, else the first sorted variant's model.
        bst = f"assets/minecraft/blockstates/{item_path}.json"
        if bst in jar_names:
            try:
                j = json.loads(zf.read(bst))
                variants = j.get("variants", {}) or {}
                keys = ([""] if "" in variants else []) + sorted(k for k in variants if k != "")
                mdl = None
                for key in keys:
                    ent = variants[key]
                    if isinstance(ent, dict):
                        mdl = ent.get("model")
                    elif isinstance(ent, list) and ent and isinstance(ent[0], dict):
                        mdl = ent[0].get("model")  # infested_*: list of stacked models
                    if isinstance(mdl, str):
                        break
                    mdl = None
                if not isinstance(mdl, str):
                    for part in (j.get("multipart") or []):
                        ap = part.get("apply") if isinstance(part, dict) else None
                        if isinstance(ap, dict) and isinstance(ap.get("model"), str):
                            mdl = ap["model"]  # waxed_copper_bars: multipart -> first part
                            break
                if isinstance(mdl, str):
                    p2 = mdl.split(":", 1)
                    mloc = p2[1] if len(p2) == 2 else mdl
                    if "/" in mloc:
                        mk, mp = mloc.split("/", 1)
                    else:
                        mk, mp = "block", mloc
                    l0 = model_layer0(mk, mp)
                    if l0:
                        png = layer0_to_png(l0)
                        if png:
                            return png, "blockstate-model"
                chain.append("blockstate model unresolved")
            except Exception as e:
                chain.append(f"blockstate parse error {e}")
        # waxed_* items with no assets of their own (waxed_copper_bars: multipart
        # blockstate -> block/copper_bars, and models/block/copper_bars.json does not
        # exist): render as the unwaxed base — identical texture in-game.
        for pre in ("waxed_exposed_", "waxed_weathered_", "waxed_oxidized_", "waxed_"):
            if item_path.startswith(pre):
                base = item_path[len(pre):]
                png, how = resolve(base)
                if png:
                    return png, f"{how} (waxed->{base})"
                break
        return None, "; ".join(chain)

    tex_of = {}
    src_of = {}
    missing = []
    animated = []
    comp = {}  # synthetic atlas key -> composited RGBA image (layered item models)

    def composite_layers(pngs):
        ims = [Image.open(__import__("io").BytesIO(zf.read(p))).convert("RGBA") for p in pngs]
        w = max(im.width for im in ims)
        h = max(im.height for im in ims)
        out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        for im in ims:  # layer0 bottom .. layerN top, alpha-over
            out = Image.alpha_composite(out, im)
        return out

    for wid, name, path in wire:
        png, how = resolve(path)
        if png is None:
            missing.append((wid, name, path, how))
            continue
        refs = model_layers_item(path)
        if refs and len(refs) > 1:
            pngs = [layer0_to_png(r) for r in refs]
            if all(pngs):
                key = f"comp|{name}"
                comp[key] = composite_layers(pngs)
                how = f"item-model {len(refs)} layers ({'+'.join(refs)})"
                png = key
        tex_of[wid] = png
        src_of[wid] = how
        if f"{png}.mcmeta" in jar_names and png not in animated:
            animated.append(png)

    print(f"resolved textures: {len(tex_of)}/{len(wire)} items; missing: {len(missing)}")
    for wid, name, path, how in missing[:25]:
        print(f"  MISSING id {wid} {name} ({path}): {how}")
    if len(missing) > 25:
        print(f"  ... {len(missing)-25} more")
    print(f"animated textures (frame 0 used): {len(animated)}")
    for a in animated[:8]:
        print(f"  anim: {a}")

    # ---- pack unique textures ------------------------------------------------------
    uniq = sorted(set(tex_of.values()))
    imgs = {}
    for t in uniq:
        if t in comp:
            imgs[t] = comp[t]
        else:
            im = Image.open(__import__("io").BytesIO(zf.read(t))).convert("RGBA")
            imgs[t] = im
    sizes = {}
    for im in imgs.values():
        sizes[(im.width, im.height)] = sizes.get((im.width, im.height), 0) + 1
    print(f"unique textures: {len(uniq)}; sizes: {sorted((k, v) for k, v in sizes.items())}")

    # shelf pack, variable sizes (banners 16x64/16x80, paintings 64x64, shields 32x32);
    # tallest-first sort keeps rows tight (build_gui_sprites.py scheme).
    order = sorted(uniq, key=lambda t: (-(imgs[t].height + 2 * BLEED), -(imgs[t].width + 2 * BLEED), t))
    AW = 512
    need_h = 0
    y = 0
    shelf_h = 0
    x = 0
    for t in order:
        im = imgs[t]
        w, h = im.width + 2 * BLEED, im.height + 2 * BLEED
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
    for t in order:
        im = imgs[t]
        w, h = im.width + 2 * BLEED, im.height + 2 * BLEED
        if x + w > AW:
            x = 0
            y += shelf_h + GAP
            shelf_h = 0
        # bleed: outward edge-replicated border (build_gui_sprites.py scheme)
        px = im.load()
        op = Image.new("RGBA", (w, h))
        opx = op.load()
        for yy in range(h):
            cy = min(max(yy - BLEED, 0), im.height - 1)
            for xx in range(w):
                cx = min(max(xx - BLEED, 0), im.width - 1)
                opx[xx, yy] = px[cx, cy]
        atlas.paste(op, (x, y))
        place[t] = (x + BLEED, y + BLEED, im.width, im.height)
        x += w + GAP
        shelf_h = max(shelf_h, h)
    atlas.save(OUT_PNG)
    print(f"wrote {OUT_PNG}")

    # ---- data component types (DataComponents.java field order) ---------------------
    comp_fields = parse_fields(read_java(DATACOMP_JAVA),
                               r'public static final DataComponentType<[^>]*>*\s*(\w+) = register\((.*)$',
                               EXPECTED_COMP_FIELDS)
    # curated name -> kind (see docstring cites); heuristic fallback below
    KINDS = {
        # unit (Unit.STREAM_CODEC — empty)
        "unbreakable": "UNIT", "creative_slot_lock": "UNIT", "glider": "UNIT", "waxed": "UNIT",
        # persistent-only (never on the wire; kind vestigial)
        "custom_data": "NBT_TAGGED", "intangible_projectile": "UNIT", "map_decorations": "NBT_TAGGED",
        "recipes": "NBT_TAGGED", "lock": "NBT_TAGGED", "container_loot": "NBT_TAGGED",
        "debug_stick_state": "NBT_TAGGED", "dispense_behavior": "HOLDER_SET",
        # varint
        "max_stack_size": "VARINT", "max_damage": "VARINT", "damage": "VARINT",
        "repair_cost": "VARINT", "additional_trade_cost": "VARINT", "map_id": "VARINT",
        "villager_food": "VARINT", "ominous_bottle_amplifier": "VARINT", "enchantable": "VARINT",
        # bool
        "enchantment_glint_override": "BOOL",
        # float
        "minimum_attack_charge": "FLOAT", "potion_duration_scale": "FLOAT",
        # identifier (Identifier.STREAM_CODEC = UTF string)
        "item_model": "IDENT", "tooltip_style": "IDENT", "note_block_sound": "IDENT",
        # registry holder / enum varint
        "damage_type": "REG_VARINT", "rarity": "REG_VARINT", "dye": "REG_VARINT",
        "base_color": "REG_VARINT", "wolf_collar": "REG_VARINT", "cat_collar": "REG_VARINT",
        "sheep_color": "REG_VARINT", "shulker_color": "REG_VARINT", "cushion_color": "REG_VARINT",
        "tropical_fish_pattern": "REG_VARINT", "tropical_fish_base_color": "REG_VARINT",
        "tropical_fish_pattern_color": "REG_VARINT", "instrument": "REG_VARINT",
        "jukebox_playable": "REG_VARINT", "provides_trim_material": "REG_VARINT",
        "provides_pottery_pattern": "REG_VARINT", "block_transformer": "REG_VARINT",
        "wolf_variant": "REG_VARINT", "wolf_sound_variant": "REG_VARINT",
        "fox_variant": "REG_VARINT", "salmon_size": "REG_VARINT", "parrot_variant": "REG_VARINT",
        "mooshroom_variant": "REG_VARINT", "rabbit_variant": "REG_VARINT",
        "pig_variant": "REG_VARINT", "pig_sound_variant": "REG_VARINT",
        "cow_variant": "REG_VARINT", "cow_sound_variant": "REG_VARINT",
        "chicken_variant": "REG_VARINT", "chicken_sound_variant": "REG_VARINT",
        "zombie_nautilus_variant": "REG_VARINT", "frog_variant": "REG_VARINT",
        "horse_variant": "REG_VARINT", "painting_variant": "REG_VARINT",
        "llama_variant": "REG_VARINT", "axolotl_variant": "REG_VARINT",
        "cat_variant": "REG_VARINT", "cat_sound_variant": "REG_VARINT",
        "villager_variant": "REG_VARINT", "break_sound": "REG_VARINT",
        "compostable": "RESOLVABLE_INT", "cooking_fuel": "RESOLVABLE_INT",
        "brewing_fuel": "RESOLVABLE_INT",
        "mob_visibility": "REG_VARINT", "map_post_processing": "REG_VARINT",
        "dyed_color": "INT32",  # DyedItemColor = ByteBufCodecs.INT (DyedItemColor.java)
        # holder sets
        "provides_banner_patterns": "HOLDER_SET", "dispense_behavior": "HOLDER_SET",
        "damage_resistant": "HOLDER_SET", "repairable": "HOLDER_SET",
        # tagged NBT
        "custom_data": "NBT_TAGGED", "custom_name": "NBT_TAGGED", "item_name": "NBT_TAGGED",
        "bucket_entity_data": "NBT_TAGGED", "lock": "NBT_TAGGED", "debug_stick_state": "NBT_TAGGED",
        "writable_book_content": "NBT_TAGGED", "written_book_content": "NBT_TAGGED",
        "container_loot": "NBT_TAGGED", "recipes": "NBT_TAGGED",
        "can_place_on": "NBT_TAGGED", "can_break": "NBT_TAGGED",
        # structured
        "enchantments": "ENCH_MAP", "stored_enchantments": "ENCH_MAP",
        "lore": "NBT_LIST",
        "food": "FOOD", "consumable": "CONSUMABLE",
        "tool": "TOOL", "weapon": "WEAPON", "attribute_modifiers": "ATTRMOD",
        "equippable": "EQUIPPABLE",
        "attack_animation": "SWING", "interact_animation": "SWING",
        "trim": "TRIM",
        "block_state": "BLOCK_STATE",
        "lodestone_tracker": "LODESTONE",
        "entity_data": "TYPED_ENTITY", "block_entity_data": "TYPED_ENTITY",
        "sign_text_front": "SIGN_TEXT", "sign_text_back": "SIGN_TEXT",
        "fireworks": "FIREWORKS", "firework_explosion": "FIREWORK_EXP",
        "banner_patterns": "BANNER_PATTERNS",
        "potion_contents": "POTION", "suspicious_stew_effects": "STEW",
        "bees": "BEE_LIST",
        "charged_projectiles": "ITEM_TEMPLATE_LIST", "bundle_contents": "ITEM_TEMPLATE_LIST",
        "container": "ITEM_TEMPLATE_OPT_LIST", "sulfur_cube_content": "ITEM_TEMPLATE",
        "use_remainder": "ITEM_TEMPLATE",
        "use_cooldown": "USE_COOLDOWN", "use_effects": "USE_EFFECTS",
        "death_protection": "DEATH_PROT", "attack_range": "ATTACK_RANGE",
        "piercing_weapon": "PIERCING", "kinetic_weapon": "KINETIC", "blocks_attacks": "BLOCKS_ATKS",
        "tooltip_display": "TOOLTIP_DISPLAY", "custom_model_data": "CMD",
        "profile": "PROFILE", "map_decorations": "NBT_TAGGED",
        "pot_decorations": "POT_DECORATIONS",
    }
    KORD = ["UNIT", "VARINT", "BOOL", "FLOAT", "INT32", "IDENT", "REG_VARINT", "HOLDER_SET",
            "NBT_TAGGED", "NBT_LIST", "ENCH_MAP", "FOOD", "CONSUMABLE", "TOOL", "WEAPON",
            "ATTRMOD", "EQUIPPABLE", "SWING", "TRIM", "BLOCK_STATE", "LODESTONE", "TYPED_ENTITY",
            "SIGN_TEXT", "FIREWORKS", "FIREWORK_EXP", "BANNER_PATTERNS", "POTION", "STEW",
            "BEE_LIST", "ITEM_TEMPLATE", "ITEM_TEMPLATE_LIST", "ITEM_TEMPLATE_OPT_LIST",
            "USE_COOLDOWN", "USE_EFFECTS", "DEATH_PROT", "ATTACK_RANGE", "PIERCING", "KINETIC",
            "BLOCKS_ATKS", "TOOLTIP_DISPLAY", "CMD", "PROFILE", "POT_DECORATIONS",
            "RESOLVABLE_INT"]
    kind_idx = {k: i for i, k in enumerate(KORD)}
    comps = []
    heuristic = []
    for idx, (name, init) in enumerate(comp_fields):
        # register("net_name", ...) — first string literal is the registry path
        m = re.match(r'"([^"]+)"', init.strip())
        netname = m.group(1) if m else name.lower()
        if name.lower() in KINDS:
            kind = KINDS[name.lower()]
        else:
            # heuristic from the networkSynchronized codec expression
            syn = re.search(r'networkSynchronized\(([^)]*(?:\([^)]*\)[^)]*)*)\)', init)
            expr = syn.group(1) if syn else init
            if "Unit.STREAM_CODEC" in expr:
                kind = "UNIT"
            elif "VAR_INT" in expr:
                kind = "VARINT"
            elif "BOOL" in expr:
                kind = "BOOL"
            elif "FLOAT" in expr:
                kind = "FLOAT"
            elif re.search(r'\bINT\b', expr):
                kind = "INT32"
            elif "Identifier.STREAM_CODEC" in expr:
                kind = "IDENT"
            elif "holderSet" in expr:
                kind = "HOLDER_SET"
            else:
                kind = "NBT_TAGGED"
            heuristic.append((name, kind, " ".join(expr.split())[:80]))
        comps.append((idx, netname, kind))
    print(f"data components: {len(comps)}; heuristic-classified: {len(heuristic)}")
    for n, k, e in heuristic:
        print(f"  heuristic {n} -> {k}  [{e}]")

    # ---- header ---------------------------------------------------------------------
    L = []
    a = L.append
    a("// MCItemIcons.generated.h — GENERATED by Tools/build_item_icons.py — do not edit by hand.")
    a("//")
    a("// Item wire ids: m264/net/minecraft/world/item/Items.java field declaration order, air=0;")
    a("//   1246 plain `public static final Item` fields + 20 `ColorCollection<Item>` fields x16")
    a("//   (DyeColor record order, ColorCollection.java:14-16,61-63) + 15")
    a("//   `WeatheringCopperCollection<Item>` fields x8 (weathering unaffected/exposed/weathered/")
    a("//   oxidized then waxed x4; WeatheringCopperCollection.java:20-27,66-76,132-134;")
    a("//   COPPER_BLOCK special names BlockItemIds.java:814-820) = 1686 ids.")
    a("//   Names via ItemIds.java (create + createSpawnEgg/MusicDisc/PotterySherd/ArmorTrimSmithingTemplate")
    a("//   factories, ItemIds.java:479-503) / BlockItemIds.java BlockItemId.create(...) (item path = 2nd")
    a("//   arg for the 2-arg overload, BlockItemId.java:12-19) + createSimpleColored (BlockItemIds.java:836).")
    a("// Textures: assets/minecraft/models/item/<name>.json layer0..layerN (parent chain,")
    a("//   alpha-over composited bottom->top, undyed: leather armour base+overlay, potion")
    a("//   overlay+bottle) ->")
    a("//   textures/item/<name>.png -> models/block/<name>.json layer0 -> textures/block/<name>.png")
    a("//   (block items have NO models/item/<name>.json in the jar — e.g. stone) ->")
    a("//   blockstates/<name>.json first-variant model (26.4 waxed copper has no")
    a("//   models/textures of its own; waxed_copper_block -> block/copper_block).")
    a("// Atlas: POT, BLEED=1 outward edge-replicated gutter + GAP=2 (build_gui_sprites.py scheme).")
    a("// Data component types: DataComponents.java field order (123 fields, :117-456); kinds from the")
    a("//   networkSynchronized codec expressions. Skipper payloads (mc264src cites):")
    a("//   ItemStack.OPTIONAL ItemStack.java:125,:172-197; DataComponentPatch.java:64-93;")
    a("//   Tool.java:27-36,68-76; Weapon.java:19-20; Enchantable.java:14; Repairable.java:18-19;")
    a("//   ItemAttributeModifiers.java:39-40,126-160,~295-312; AttributeModifier.java:22-27;")
    a("//   EquipmentSlotGroup.java:26; FoodProperties.java:30-36; Consumable.java:49-61;")
    a("//   ConsumeEffect.java:16-40 (registry varint dispatch, types apply/remove/clear_all/teleport/sound);")
    a("//   Equippable.java:63-84; ByteBufCodecs.java:412-425 optional(BOOL+payload), :580-595 either,")
    a("//   :712-730 holderSet(VarInt n+1; -1 -> Identifier tag string); FriendlyByteBuf.java:296-298")
    a("//   BlockPos = LONG; ResourceKey.streamCodec = Identifier string;")
    a("//   ResolvableInt (compostable/cooking_fuel/brewing_fuel) = either(BOOL + VAR_INT).")
    a("#pragma once")
    a("")
    a("#include \"CoreMinimal.h\"")
    a("")
    a("namespace MCItemIcons {")
    a("")
    a(f"static const uint32 GItemAtlasWidth = {AW};")
    a(f"static const uint32 GItemAtlasHeight = {AH};")
    a(f"static const uint32 GItemAtlasBleed = {BLEED};")
    a(f"static const uint32 GItemAtlasGap = {GAP};")
    a(f"static const uint32 GItemCount = {len(wire)};")
    a(f"static const uint32 GCompTypeCount = {len(comps)};")
    a("")
    a("struct FCItemIcon")
    a("{")
    a("\tuint32 AtlasX, AtlasY, W, H; // content rect in mcitems.png (bleed excluded)")
    a("\tfloat U0, V0, U1, V1;        // UV over the full atlas")
    a("\tuint8 HasTexture;            // 0 = no jar texture found (draw nothing)")
    a("};")
    a("")
    a("// Indexed by item wire id (Items.java declaration order).")
    a("static const FCItemIcon GItemIcons[GItemCount] = {")
    for wid, name, path in wire:
        if wid in tex_of:
            px, py, w, h = place[tex_of[wid]]
            u0, v0 = px / AW, py / AH
            u1, v1 = (px + w) / AW, (py + h) / AH
            a(f"\t{{ {px}, {py}, {w}, {h}, {u0:.9f}f, {v0:.9f}f, {u1:.9f}f, {v1:.9f}f, 1 }},")
        else:
            a(f"\t{{ 0, 0, 0, 0, 0.f, 0.f, 0.f, 0.f, 0 }},")
    a("};")
    a("")
    a("// Jar item path per wire id (logs only).")
    a("static const char* GItemNames[GItemCount] = {")
    for wid, name, path in wire:
        a(f"\t\"{path}\",")
    a("};")
    a("")
    a("// Default MAX_DAMAGE per item type (Item.Properties durability / ToolMaterial /")
    a("// humanoidArmor; 0 = no durability). Server syncs the max_damage component only")
    a("// when explicitly set on the stack, so the HUD falls back to this table.")
    a("static const uint16 GItemMaxDamage[GItemCount] = {")
    for v in maxdmg:
        a(f"\t{v},")
    a("};")
    a("")
    a("inline const FCItemIcon* GItemIconFor(uint32 WireId)")
    a("{")
    a("\treturn (WireId < GItemCount) ? &GItemIcons[WireId] : nullptr;")
    a("}")
    a("")
    a("// ---- data component types (DataComponentPatch payload skipper) ----")
    a("enum EMCCompKind")
    a("{")
    for i, k in enumerate(KORD):
        a(f"\tMC_COMP_{k} = {i},")
    a("};")
    a("")
    a("struct FCCompType { const char* Name; uint8 Kind; };")
    a("// Indexed by data_component_type wire id (DataComponents.java field order).")
    a("static const FCCompType GCompTypes[GCompTypeCount] = {")
    for idx, netname, kind in comps:
        a(f"\t{{ \"{netname}\", MC_COMP_{kind} }},")
    a("};")
    a("")
    a("} // namespace MCItemIcons")
    a("")

    with open(OUT_H, "w", encoding="utf-8") as f:
        f.write("\n".join(L))
    print(f"wrote {OUT_H}")


if __name__ == "__main__":
    main()