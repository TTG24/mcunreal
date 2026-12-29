# Tools/build_sound_map.py — P7S JOB 1: block -> BlockSoundSet -> event-id map generator.
# Run: PYTHONIOENCODING=utf-8 python -I Tools/build_sound_map.py
# Output: Source/mcunreal/Public/Generated/MCSoundMap.generated.h
#
# Semantics traced from Mojang-mapped 26.4 source (G:/minecraftunreal/java-src):
#   m264/.../block/sounds/BlockSoundSets.java
#     :12-149  ResourceKey CONST -> key("name") registry id (event namespace path base).
#     :151-290 bootstrap: context.register(KEY, new BlockSoundSet(SoundEvents.X)) — 1-arg ctor
#              => volume=1.0, pitch=1.0 (BlockSoundSet.java:48-50).
#              METAL :157 new BlockSoundSet(1.0F, 1.5F, ...); ANVIL :165 (0.3F, 1.0F, ...).
#              FIRE :160 WOOL collection .withBreak(FIRE_EXTINGUISH) — break-slot override.
#   m264/.../block/sounds/BlockSoundCollection.java
#     :17-25  createIds(base): slot events = "block." + <set id> + ".{break,step,place,hit,fall}".
#   m264/.../sounds/SoundEvents.java
#     :1365+  WOOD/GRAVEL/GRASS/STONE/... = registerForBlockSoundSet(BlockSoundSets.X) — the
#             collection fed to each BlockSoundSet ctor.
#   m264/.../block/Blocks.java
#     .sound(BlockSoundSets.KEY) inline in register(...) props (e.g. GRASS_BLOCK :104 GRASS,
#     DIRT :107 GRAVEL, OAK_PLANKS :120 WOOD, CHEST :1378 WOOD, SAND :356 SAND, GLASS :725 GLASS).
#     STONE :76 / COBBLESTONE :116 have NO .sound -> Properties default = STONE
#     (BlockBehaviour.java:1014 Optional.of(BlockSoundSets.STONE)).
#     Stair/slab/wall helpers (OAK_STAIRS :1377 registerLegacyStair(id, OAK_PLANKS)) copy the
#     base block's sound set via Properties.ofLegacyCopy (BlockBehaviour.java:1085, Blocks.java:5559+).
#     .noSound() (BlockBehaviour.java:1158-1161) -> EMPTY set, no events.
#   Runtime keying: block base name (namespace-stripped), matching FMCBlockState.Name.
#
# Reuses Tools/build_block_models.py parsers (same 26.4 source tree).
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_block_models as bbm

OUT = r"G:/minecraftunreal/mcunreal/Source/mcunreal/Public/Generated/MCSoundMap.generated.h"
SRC_SOUNDS = bbm.SRC_BLOCK + r"/sounds/BlockSoundSets.java"
SRC_SE = bbm.SRC + r"/sounds/SoundEvents.java"
SRC_BLOCKS = bbm.SRC_BLOCK + r"/Blocks.java"

SLOTS = ("Break", "Step", "Place", "Hit", "Fall")


def parse_sound_sets():
    """BlockSoundSets.java -> ordered [(const, idstr, volume, pitch, baseSEField, overrideSlot, overrideSE)]."""
    txt = bbm.read_java(SRC_SOUNDS)
    key_ids = dict(re.findall(r'(\w+)\s*=\s*key\("([^"]+)"\)', txt))
    out = []
    # bootstrap lines: context.register(CONST, new BlockSoundSet([f, f, ]SoundEvents.X[.withY(...)]));
    pat = re.compile(
        r'context\.register\((\w+),\s*new BlockSoundSet\(\s*'
        r'(?:([\d.]+)F?,\s*([\d.]+)F?,\s*)?'
        r'SoundEvents\.(\w+)'
        r'(?:\.with(\w+)\(Optional\.of\(Holder\.direct\(SoundEvents\.(\w+)\)\)\))?')
    for m in pat.finditer(txt):
        const, vol, pitch, base, wslot, wsev = m.groups()
        out.append({
            "const": const,
            "id": key_ids.get(const, const.lower()),
            "volume": float(vol) if vol else 1.0,
            "pitch": float(pitch) if pitch else 1.0,
            "base": base,
            "override": (wslot.lower() if wslot else None, wsev),
        })
    return out


def parse_sound_events():
    """SoundEvents.java -> {const: ("direct", path) | ("set", SetConst)}."""
    txt = bbm.read_java(SRC_SE)
    ev = {}
    for m in re.finditer(r'SoundEvent\s+(\w+)\s*=\s*register\("([^"]+)"\)', txt):
        ev[m.group(1)] = ("direct", m.group(2))
    for m in re.finditer(r'BlockSoundCollection<.+?>\s+(\w+)\s*=\s*registerForBlockSoundSet\(BlockSoundSets\.(\w+)\)', txt):
        ev[m.group(1)] = ("set", m.group(2))
    return ev


def build():
    sets = parse_sound_sets()
    sets_by_const = {s["const"]: s for s in sets}
    se_map = parse_sound_events()
    set_index = {s["const"]: i for i, s in enumerate(sets)}

    # --- event id strings per set slot ---
    for s in sets:
        kind, val = se_map.get(s["base"], (None, None))
        if kind == "set":
            base_id = sets_by_const[val]["id"]
            s["events"] = {"break": "minecraft:block.%s.break" % base_id,
                           "step": "minecraft:block.%s.step" % base_id,
                           "place": "minecraft:block.%s.place" % base_id,
                           "hit": "minecraft:block.%s.hit" % base_id,
                           "fall": "minecraft:block.%s.fall" % base_id}
        elif kind == "direct":
            e = "minecraft:" + val
            s["events"] = {k: e for k in ("break", "step", "place", "hit", "fall")}
        else:
            s["events"] = {k: None for k in ("break", "step", "place", "hit", "fall")}
        if s["override"][0]:
            slot, sev = s["override"]
            k2, v2 = se_map.get(sev, (None, None))
            if k2 == "direct":
                s["events"][slot] = "minecraft:" + v2
            elif k2 == "set":
                s["events"][slot] = "minecraft:block.%s.%s" % (sets_by_const[v2]["id"], slot)

    # --- block field -> sound set ---
    ids, colstate = bbm.parse_block_ids()
    create_names, field_args = bbm.parse_blocks_java()

    def field_set(field, depth=0):
        """Set const for a Blocks.java field: explicit .sound > noSound > inherited base > STONE."""
        if field not in field_args or depth > 3:
            return "STONE"
        callname, args = field_args[field]
        # explicit set: .sound(BlockSoundSets.KEY) inline, or helper-arg form e.g.
        # logProperties(MapColor.WOOD, MapColor.PODZOL, BlockSoundSets.WOOD) (Blocks.java:431).
        m = re.search(r'BlockSoundSets\.(\w+)', args)
        if m and m.group(1) in sets_by_const:
            return m.group(1)
        if re.search(r'\.noSound\(\)', args):
            return "__NONE__"
        # stair/slab/wall + ofFullCopy/ofLegacyCopy(BASE): inherit the base block field's set
        for tok in re.findall(r'\b(\w+)\b', args):
            if tok in field_args and tok != field:
                inherited = field_set(tok, depth + 1)
                if inherited != "STONE" or re.search(r'ofFullCopy|ofLegacyCopy|registerLegacyStair|registerStair|registerSlab|registerWall', callname):
                    return inherited
        return "STONE"  # BlockBehaviour.java:1014 Properties default

    block_set = {}   # block name -> set const (or "__NONE__")
    for field, (callname, args) in field_args.items():
        sconst = field_set(field)
        for name in bbm.resolve_call_names(callname, args, ids, create_names, field_args, colstate=colstate):
            block_set.setdefault(name, sconst)

    return sets, set_index, block_set


def main():
    sets, set_index, block_set = build()
    none_idx = -1

    lines = []
    a = lines.append
    a("// Generated by Tools/build_sound_map.py — do not edit. MC 26.4 block sound map.")
    a("// Block base name (namespace-stripped, = FMCBlockState.Name) -> BlockSoundSet -> event ids.")
    a("// Sources: m264 BlockSoundSets.java:12-290 (sets/volume/pitch), BlockSoundCollection.java:17-25")
    a("// (event id = block.<set>.<slot>), Blocks.java (.sound chains), BlockBehaviour.java:1014 (STONE default).")
    a("#pragma once")
    a("#include <cstring>")
    a("")
    a("struct FMCSoundSetDef {")
    a("    const char* Name;   // registry id (BlockSoundSets.java key(\"...\"))")
    a("    float Volume;       // BlockSoundSet record volume (default 1.0, BlockSoundSet.java:48-50)")
    a("    float Pitch;        // BlockSoundSet record pitch")
    a("    const char* Break;  // event ids, e.g. \"minecraft:block.stone.break\"; nullptr = not in set")
    a("    const char* Step;")
    a("    const char* Place;")
    a("    const char* Hit;")
    a("    const char* Fall;")
    a("};")
    a("")
    a("static const FMCSoundSetDef GMCSoundSets[] = {")
    for s in sets:
        e = s["events"]
        q = lambda x: ('"%s"' % x) if x else "nullptr"
        a('    { "%s", %sf, %sf, %s, %s, %s, %s, %s },  // %s' %
          (s["id"], "%.4f" % s["volume"], "%.4f" % s["pitch"], q(e["break"]), q(e["step"]), q(e["place"]),
           q(e["hit"]), q(e["fall"]), s["const"]))
    a("};")
    a("static const int GMCSoundSetCount = %d;" % len(sets))
    a("")
    a("// Block base name -> set index into GMCSoundSets. Sorted for binary search.")
    a("// Absent block => index 0 (STONE), matching BlockBehaviour.java:1014 Properties default.")
    a("struct FMCSoundMapEntry { const char* Block; int SetIndex; };")
    a("")
    entries = sorted(block_set.items(), key=lambda kv: kv[0])
    a("static const FMCSoundMapEntry GMCBlockSoundMap[] = {")
    for name, sconst in entries:
        idx = none_idx if sconst == "__NONE__" else set_index[sconst]
        a('    { "%s", %d },' % (name, idx))
    a("};")
    a("static const int GMCBlockSoundMapCount = %d;" % len(entries))
    a("")
    a("// Binary search; returns set index or -1 (no sound / unmapped -> caller uses 0 = STONE).")
    a("inline int MCSoundMap_FindBlock(const char* Name) {")
    a("    int lo = 0, hi = GMCBlockSoundMapCount - 1;")
    a("    while (lo <= hi) {")
    a("        int mid = (lo + hi) / 2;")
    a("        int c = strcmp(GMCBlockSoundMap[mid].Block, Name);")
    a("        if (c == 0) return GMCBlockSoundMap[mid].SetIndex;")
    a("        if (c < 0) lo = mid + 1; else hi = mid - 1;")
    a("    }")
    a("    return -1;")
    a("}")
    a("")

    # Runtime state-id tables for LEVEL_EVENT 2001 (Block.stateById(data), LevelEventHandler.java:266-277)
    # and BLOCK_UPDATE network state varints. Source: G:/minecraftunreal/mc264-data/blockstatedump.tsv
    # columns: stateId \t networkId \t minecraft:name \t Block{...} (live Paper 26.4 registry dump).
    states = []
    with open(bbm.DUMP, encoding="utf-8") as f:
        for line in f:
            parts = line.rstrip("\n").split("\t")
            if len(parts) < 3:
                continue
            sid, nid, full = int(parts[0]), int(parts[1]), parts[2]
            name = full.split(":", 1)[1] if ":" in full else full
            states.append((sid, nid, name))
    max_sid = max(s[0] for s in states)
    max_nid = max(s[1] for s in states)
    by_sid = {s[0]: s[2] for s in states}
    by_nid = {s[1]: s[0] for s in states}
    a("// Runtime state tables from G:/minecraftunreal/mc264-data/blockstatedump.tsv (live Paper 26.4 dump, 37840 states).")
    a("// GMCBlockStateNames[stateId] = block base name, namespace-stripped (matches GMCBlockSoundMap keys).")
    a("// GMCBlockStateByNetworkId[networkId] = stateId. NOTE: BLOCK_UPDATE 0x09 varints and chunk-section")
    a("// states are runtime STATE ids (verified run-6: grass_block state=9, dirt state=10 = stateId column),")
    a("// so callers decode wire values via GMCBlockStateNames[stateId] directly, not through this table.")
    a("static const char* GMCBlockStateNames[] = {")
    for sid in range(max_sid + 1):
        a('    "%s",' % by_sid.get(sid, "air"))
    a("};")
    a("static const int GMCBlockStateNameCount = %d;" % (max_sid + 1))
    a("static const uint16_t GMCBlockStateByNetworkId[] = {")
    for nid in range(max_nid + 1):
        a("    %d," % by_nid.get(nid, 0))
    a("};")
    a("static const int GMCBlockStateNetworkIdCount = %d;" % (max_nid + 1))
    a("")
    a("inline const char* MCSoundMap_StateName(uint32_t StateId) {")
    a("    return StateId < (uint32_t)GMCBlockStateNameCount ? GMCBlockStateNames[StateId] : \"air\";")
    a("}")
    a("inline uint32_t MCSoundMap_NetworkToState(uint32_t NetworkId) {")
    a("    return NetworkId < (uint32_t)GMCBlockStateNetworkIdCount ? (uint32_t)GMCBlockStateByNetworkId[NetworkId] : 0u;")
    a("}")
    a("")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    # coverage report
    from collections import Counter
    cnt = Counter(block_set.values())
    print("sets: %d; block map entries: %d" % (len(sets), len(entries)))
    print("set usage:", dict(cnt.most_common(12)))
    for probe in ("stone", "cobblestone", "dirt", "grass_block", "oak_planks", "oak_stairs",
                  "sand", "glass", "chest", "oak_log", "bedrock", "water"):
        s = block_set.get(probe, "(absent->STONE default)")
        print("  %-14s -> %s (idx %d)" % (probe, s, none_idx if s == "__NONE__" else set_index.get(s, 0)))
    print("header: %s (%.1f KiB)" % (OUT, os.path.getsize(OUT) / 1024.0))


if __name__ == "__main__":
    main()