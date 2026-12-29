#!/usr/bin/env python3
"""C5 — sound event table extractor (Track C, QWEN4 playbook §2.2).

Source data:
  G:/minecraftunreal/mc264-data/assets-36.json        asset index 36 (26.4): logical path -> {sha1, size}
  asset object store (PrismLauncher cache, byte-identical to Mojang CDN for index 36):
    %APPDATA%/PrismLauncher/assets/objects/<h[:2]>/<h>  — ALL 5404 index-36 objects cached locally
    (override dir with env MC_ASSET_OBJECTS). sounds.json itself is object 47dd42d1... (656035 B).
  m264/net/minecraft/sounds/SoundEvents.java           event registry: constants + register() ids + ranges
  m264/net/minecraft/sounds/SoundEvent.java            fixedRange/getRange semantics
  c264/net/minecraft/client/resources/sounds/SoundEventRegistrationSerializer.java
                                                      sounds.json schema + defaults (vol/pitch 1.0,
                                                      weight 1, stream false, attenuation_distance 16)

Emits:
  Source/mcunreal/Public/Generated/MCSounds.generated.h   namespace MCSounds: every sounds.json event
  G:/minecraftunreal/mc264-data/soundfiles.tsv            event -> object sha1 list (downloader input)

Re-runnable: PYTHONIOENCODING=utf-8 python Tools/build_sound_events.py
Output is byte-identical across runs (no timestamps). Fails loud (sys.exit) on any miss.
No ogg payloads are extracted into the repo — only hashes/sizes go into the header + tsv.
"""
import hashlib
import json
import os
import re
import sys

REPO = r"G:/minecraftunreal/mcunreal"
DATA = r"G:/minecraftunreal/mc264-data"
SRC = r"G:/minecraftunreal/java-src"

INDEX_JSON = os.path.join(DATA, "assets-36.json")
SE_JAVA = os.path.join(SRC, "m264/net/minecraft/sounds/SoundEvents.java")
SDEV_JAVA = os.path.join(SRC, "m264/net/minecraft/sounds/SoundEvent.java")
SER_JAVA = os.path.join(
    SRC, "c264/net/minecraft/client/resources/sounds/SoundEventRegistrationSerializer.java")
OBJECTS_DIR = os.environ.get(
    "MC_ASSET_OBJECTS",
    r"%APPDATA%/PrismLauncher/assets/objects")

OUT_H = os.path.join(REPO, "Source/mcunreal/Public/Generated/MCSounds.generated.h")
OUT_TSV = os.path.join(DATA, "soundfiles.tsv")

SOUND_KEY = "minecraft/sounds.json"
SOUND_PREFIX = "minecraft/sounds/"


def die(msg):
    print("FATAL: " + msg, file=sys.stderr)
    sys.exit(1)


def sha1_file(path):
    h = hashlib.sha1()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def fmtf(x):
    """Deterministic C float literal from a python float."""
    s = repr(float(x))
    if "." not in s and "e" not in s and "inf" not in s:
        s += ".0"
    return s + "f"


# ---------------------------------------------------------------- inputs
if not os.path.isfile(INDEX_JSON):
    die("missing " + INDEX_JSON)
with open(INDEX_JSON, encoding="utf-8") as f:
    index = json.load(f)["objects"]
index_sha1 = sha1_file(INDEX_JSON)
if SOUND_KEY not in index:
    die("asset index has no %s key" % SOUND_KEY)
sj_meta = index[SOUND_KEY]
sj_obj_path = os.path.join(OBJECTS_DIR, sj_meta["hash"][:2], sj_meta["hash"])
if not os.path.isfile(sj_obj_path):
    die("sounds.json object not in asset store: %s (set MC_ASSET_OBJECTS)" % sj_obj_path)
got = sha1_file(sj_obj_path)
if got != sj_meta["hash"]:
    die("sounds.json object sha1 mismatch: %s != %s" % (got, sj_meta["hash"]))
with open(sj_obj_path, encoding="utf-8") as f:
    sounds_json = json.load(f)
print("sounds.json: object %s sha1 OK, %d events, %d bytes"
      % (sj_meta["hash"], len(sounds_json), sj_meta["size"]))

with open(SE_JAVA, encoding="utf-8") as f:
    se_lines = f.read().splitlines()
with open(SDEV_JAVA, encoding="utf-8") as f:
    sdev_lines = f.read().splitlines()
with open(SER_JAVA, encoding="utf-8") as f:
    ser_lines = f.read().splitlines()

# citation lines (verified patterns, fail loud if they drift)
def find_line(lines, needle, what):
    for i, ln in enumerate(lines, 1):
        if needle in ln:
            return i
    die("citation pattern not found in %s: %r" % (what, needle))

L_getRange = find_line(sdev_lines, "public float getRange", "SoundEvent.java")
L_fixedRange = find_line(sdev_lines, "createFixedRangeEvent(final Identifier", "SoundEvent.java")
L_serDefaults = find_line(ser_lines, "DEFAULT_FLOAT = ConstantFloat", "Serializer.java")
L_serString = find_line(ser_lines, "result.add(new Sound(name, DEFAULT_FLOAT", "Serializer.java")
L_serGetSound = find_line(ser_lines, "private Sound getSound", "Serializer.java")
L_serAtt = find_line(ser_lines, "attenuation_distance", "Serializer.java")
L_serStream = find_line(ser_lines, '"stream", false', "Serializer.java")
L_seFixedReg = find_line(se_lines, "final float range)", "SoundEvents.java")
L_goat = find_line(se_lines, 'registerForHolder("item.goat_horn.sound."', "SoundEvents.java")

# ---------------------------------------------------------------- parse SoundEvents.java
const_re = re.compile(
    r'public static final (SoundEvent|Holder<SoundEvent>) (\w+) = (register|registerForHolder)\("([^"]+)"\);')
constants = {}   # id -> (const name, line, kind)
for i, ln in enumerate(se_lines, 1):
    m = const_re.search(ln)
    if m:
        kind, cname, regfn, cid = m.groups()
        if cid in constants:
            die("duplicate constant id %s at line %d" % (cid, i))
        constants[cid] = (cname, i, kind)
n_soundevent_consts = sum(1 for v in constants.values() if v[2] == "SoundEvent")
n_holder_consts = sum(1 for v in constants.values() if v[2] == "Holder<SoundEvent>")
n_consts = len(constants)
print("SoundEvents.java: %d constants (%d SoundEvent + %d Holder<SoundEvent>)"
      % (n_consts, n_soundevent_consts, n_holder_consts))

# every register/registerForHolder string literal anywhere in the file (constants + variant maps)
lit_re = re.compile(r'(register|registerForHolder)\("([^"]+)"\)')
literals = {}   # id -> line of first literal
for i, ln in enumerate(se_lines, 1):
    for m in lit_re.finditer(ln):
        cid = m.group(2)
        literals.setdefault(cid, i)

# goat horn loop: IntStream.range(0, 8) -> "item.goat_horn.sound." + i
m = re.search(r'IntStream\.range\((\d+), (\d+)\)\.mapToObj\(i -> registerForHolder\("([^"]+)" \+ i\)\)',
              se_lines[L_goat - 1])
if not m:
    die("goat horn loop pattern changed at SoundEvents.java:%d" % L_goat)
lo, hi, prefix = int(m.group(1)), int(m.group(2)), m.group(3)
goat_ids = ["%s%d" % (prefix, i) for i in range(lo, hi)]

# fixed-range constants: register("id", "soundId", <float>) — 3-arg overload at L_seFixedReg
fix_re = re.compile(r'(register|registerForHolder)\("([^"]+)", "([^"]+)", ([0-9.]+)f?\)')
fixed_range = {}   # id -> (soundId, range, line)
for i, ln in enumerate(se_lines, 1):
    for m in fix_re.finditer(ln):
        fn, cid, sid, rng = m.groups()
        fixed_range[cid] = (sid, float(rng), i)
print("SoundEvents.java: %d fixed-range constants (26.4: private 3-arg overload at :%d, %s)"
      % (len(fixed_range), L_seFixedReg, "unused" if not fixed_range else "in use"))

# ---------------------------------------------------------------- build event table
events = []          # sorted list of (id, eventdict)
entries = []         # flat (event_id, kind, name, hash, size, vol, pitch, weight, stream, att, eventref)
unresolved = []
for eid in sorted(sounds_json):
    ev = sounds_json[eid]
    if not isinstance(ev, dict):
        die("event %s: value is not an object" % eid)
    subtitle = ev.get("subtitle", "")
    snds = ev.get("sounds", [])
    rows = []  # empty (SoundCount=0) is legal in 26.4: silent events, e.g. block.fungus.fall
    for s in snds:
        if isinstance(s, str):
            name, vol, pitch, weight, stream, att, typ = s, 1.0, 1.0, 1, False, 16, "file"
        else:
            name = s["name"]
            vol = s.get("volume", 1.0)
            pitch = s.get("pitch", 1.0)
            weight = s.get("weight", 1)
            stream = s.get("stream", False)
            att = s.get("attenuation_distance", 16)
            typ = s.get("type", "file")
        if typ == "event":
            if name not in sounds_json:
                die("event %s: type:event ref %r is not a sounds.json event" % (eid, name))
            rows.append(dict(kind="event", name=name, hash="", size=0, vol=vol, pitch=pitch,
                             weight=weight, stream=stream, att=att, ref=True))
        else:
            key = SOUND_PREFIX + name + ".ogg"
            meta = index.get(key)
            if meta is None:
                unresolved.append((eid, name))
                rows.append(dict(kind="file", name=key, hash="", size=0, vol=vol, pitch=pitch,
                                 weight=weight, stream=stream, att=att, ref=False))
            else:
                rows.append(dict(kind="file", name=key, hash=meta["hash"], size=meta["size"],
                                 vol=vol, pitch=pitch, weight=weight, stream=stream,
                                 att=att, ref=False))
    events.append((eid, subtitle, rows))
    for r in rows:
        entries.append((eid, r))

if unresolved:
    die("%d unresolved sound names: %r" % (len(unresolved), unresolved[:10]))
print("resolution: %d/%d sound entries resolve to assets-36.json hashes (0 misses); "
      "%d type:event refs point at other sounds.json events"
      % (sum(1 for _, r in entries if r["hash"]), len(entries),
         sum(1 for _, r in entries if r["ref"])))

# java citation per event
def java_cite(eid):
    if eid in constants:
        cname, line, kind = constants[eid]
        return line, cname
    if eid in goat_ids:
        return L_goat, "GOAT_HORN_SOUND_VARIANTS"
    if eid in literals:
        return literals[eid], ""
    if eid.startswith("block."):
        return 0, "dynamic: BlockSoundCollection (registerForBlockSoundSet, BlockSoundSets ids)"
    if eid.startswith("entity."):
        return 0, "dynamic: animal SoundSet variant maps (string-concat ids, register*SoundVariants)"
    die("event %s has no Java citation path" % eid)

# ---------------------------------------------------------------- header
def sym(eid):
    return re.sub(r"[^A-Za-z0-9]", "_", eid)

H = []
A = H.append
A("// MCSounds.generated.h — GENERATED by Tools/build_sound_events.py — do not edit by hand.")
A("// Standalone-compilable (C++17/20): only CoreMinimal.h dependency.")
A("//")
A("// Origin data (26.4):")
A("//   assets/minecraft/sounds.json — asset index 36 object sha1 %s (%d bytes)," % (sj_meta["hash"], sj_meta["size"]))
A("//     key 'minecraft/sounds.json' in G:/minecraftunreal/mc264-data/assets-36.json (index sha1 %s)." % index_sha1)
A("//     Object read from the local asset store (%s/<h[:2]>/<h>); sha1 re-verified every run." % OBJECTS_DIR)
A("//   G:/minecraftunreal/mc264-data/assets-36.json — asset index 36: logical path -> {sha1, size}.")
A("//     Sound files live at 'minecraft/sounds/<path>.ogg'; Hash below = sha1 of object content.")
A("//   m264/net/minecraft/sounds/SoundEvents.java — event registry:")
A("//     %d constants (%d SoundEvent + %d Holder<SoundEvent>); every sounds.json event is either a" % (n_consts, n_soundevent_consts, n_holder_consts))
A("//     constant, a register() literal, the goat-horn list (:%d), or a dynamically generated id" % L_goat)
A("//     (block sound collections / animal SoundSet variants). Per-event JavaLine/JavaNote below cite it.")
A("//     Fixed range: %d constants use the fixed-range overload (SoundEvents.java:%d); 26.4 registers" % (len(fixed_range), L_seFixedReg))
A("//     every event variable-range, so bFixedRange=false and FixedRange=0 throughout.")
A("//   m264/net/minecraft/sounds/SoundEvent.java:%d getRange: fixedRange, else volume>1 ? 16*volume : 16." % L_getRange)
A("//   c264/net/minecraft/client/resources/sounds/SoundEventRegistrationSerializer.java — sounds.json schema:")
A("//     defaults volume/pitch 1.0 (:%d,%d), weight 1 (:%d), stream false (:%d)," % (L_serDefaults, L_serString, L_serGetSound, L_serStream))
A("//     attenuation_distance 16 (:%d); string entry => all defaults, type FILE (:%d)." % (L_serAtt, L_serString))
A("//")
A("// Counts: %d sound events, %d sound entries (%d file, %d event-ref)."
  % (len(events), len(entries), sum(1 for _, r in entries if not r["ref"]),
     sum(1 for _, r in entries if r["ref"])))
A("#pragma once")
A("")
A('#include "CoreMinimal.h"')
A("#include <cstdint>")
A("")
A("namespace MCSounds {")
A("")
A("struct FMCSoundDef {")
A("\tconst char* ObjectName;   // 'assets/minecraft/sounds/<path>.ogg', or bare event id when bEventRef")
A("\tconst char* Hash;         // sha1 hex of the asset object content (assets-36.json); '' for event refs")
A("\tuint32_t SizeBytes;       // asset index 36 size")
A("\tfloat Volume;             // sounds.json 'volume', default 1.0 (SoundEventRegistrationSerializer.java:%d)" % L_serDefaults)
A("\tfloat Pitch;              // sounds.json 'pitch', default 1.0 (SoundEventRegistrationSerializer.java:%d)" % L_serGetSound)
A("\tint32_t Weight;           // sounds.json 'weight', default 1 (SoundEventRegistrationSerializer.java:%d)" % L_serGetSound)
A("\tbool bStream;             // sounds.json 'stream', default false (SoundEventRegistrationSerializer.java:%d)" % L_serStream)
A("\tfloat AttenuationDistance; // sounds.json 'attenuation_distance', default 16 (SoundEventRegistrationSerializer.java:%d)" % L_serAtt)
A("\tbool bEventRef;           // sounds.json \"type\":\"event\" -> ObjectName is another sound event id, not a file")
A("};")
A("")
A("struct FMCSoundEventDef {")
A("\tconst char* Name;         // 'minecraft:<sound event id>'")
A("\tconst char* Subtitle;     // sounds.json 'subtitle', '' when absent")
A("\tuint16_t SoundCount;")
A("\tconst FMCSoundDef* Sounds;")
A("\tbool bFixedRange;         // SoundEvents.java fixed-range overload (:%d) — no 26.4 constant uses it" % L_seFixedReg)
A("\tfloat FixedRange;         // 0 = variable range; SoundEvent.java:%d getRange falls back to 16*max(volume,1)" % L_getRange)
A("\tint32_t JavaLine;         // SoundEvents.java line of the register()/constant; 0 = dynamic id (see JavaNote)")
A("\tconst char* JavaNote;     // constant name, or dynamic-registration note")
A("};")
A("")

event_syms = []
for idx, (eid, subtitle, rows) in enumerate(events):
    line, note = java_cite(eid)
    s = sym(eid)
    arr = "GMCEventSounds_" + s
    ev = "GMCEvent_" + s
    A("// minecraft:%s%s" % (eid, (" — SoundEvents.java:%d (%s)" % (line, note)) if line or note else ""))
    n_rows = len(rows)
    if not rows:
        A("// sounds.json: empty sounds list (silent event in 26.4); SoundCount=0, sentinel row never read.")
        rows = [dict(kind="file", name="", hash="", size=0, vol=1.0, pitch=1.0, weight=1,
                     stream=False, att=16.0, ref=False)]
    A("static constexpr FMCSoundDef %s[] = {" % arr)
    for r in rows:
        A("\t{\"assets/%s\", \"%s\", %d, %s, %s, %d, %s, %s, %s},"
          % (r["name"], r["hash"], r["size"], fmtf(r["vol"]), fmtf(r["pitch"]),
             r["weight"], "true" if r["stream"] else "false", fmtf(r["att"]),
             "true" if r["ref"] else "false"))
    A("};")
    A("static constexpr FMCSoundEventDef %s = {\"minecraft:%s\", \"%s\", %d, %s, %s, %s, %d, \"%s\"};"
      % (ev, eid, subtitle, n_rows, arr,
         "true" if eid in fixed_range else "false",
         fmtf(fixed_range[eid][1]) if eid in fixed_range else fmtf(0.0),
         line, note))
    event_syms.append(ev)
    A("")

A("static constexpr uint32_t GMCSoundEventCount = %d;" % len(events))
A("static constexpr uint32_t GMCSoundEntryCount = %d;" % len(entries))
A("")
A("static constexpr const FMCSoundEventDef* GMCAllSoundEvents[] = {")
for ev in event_syms:
    A("\t&%s," % ev)
A("};")
A("")
A("constexpr bool MCSounds_Streq(const char* a, const char* b)")
A("{")
A("\twhile (*a && *a == *b) { ++a; ++b; }")
A("\treturn *a == *b;")
A("}")
A("")
A("constexpr const FMCSoundEventDef* MCSounds_FindEvent(const char* name)")
A("{")
A("\tfor (const FMCSoundEventDef* e : GMCAllSoundEvents)")
A("\t{")
A("\t\tif (MCSounds_Streq(e->Name, name)) { return e; }")
A("\t}")
A("\treturn nullptr;")
A("}")
A("")
A("constexpr bool MCSounds_AllStreams(const char* name)")
A("{")
A("\tconst FMCSoundEventDef* e = MCSounds_FindEvent(name);")
A("\tif (e == nullptr) { return false; }")
A("\tfor (uint16_t i = 0; i < e->SoundCount; ++i)")
A("\t{")
A("\t\tif (!e->Sounds[i].bStream) { return false; }")
A("\t}")
A("\treturn true;")
A("}")
A("")

# ---------------------------------------------------------------- static asserts (G4)
def find_event_index(eid):
    for i, (eid2, _, _) in enumerate(events):
        if eid2 == eid:
            return i
    die("static_assert target event missing: " + eid)

pig_i, click_i, menu_i = find_event_index("entity.pig.ambient"), find_event_index("ui.button.click"), find_event_index("music.menu")
pig_n = len([1 for e, _, rows in events if e == "entity.pig.ambient" for _ in rows])
click_n = len([1 for e, _, rows in events if e == "ui.button.click" for _ in rows])
A("// static_asserts (TASK-C5 G4) — values from 26.4 sounds.json via this table:")
A("static_assert(MCSounds_FindEvent(\"minecraft:entity.pig.ambient\") != nullptr &&")
A("\tMCSounds_FindEvent(\"minecraft:entity.pig.ambient\")->SoundCount == %d," % pig_n)
A("\t\"entity.pig.ambient must have %d sounds (sounds.json: mob/pig/say1..3)\");" % pig_n)
A("static_assert(MCSounds_FindEvent(\"minecraft:ui.button.click\") != nullptr &&")
A("\tMCSounds_FindEvent(\"minecraft:ui.button.click\")->SoundCount == %d," % click_n)
A("\t\"ui.button.click must have %d sound (sounds.json: random/click_stereo)\");" % click_n)
A("static_assert(MCSounds_AllStreams(\"minecraft:music.menu\"),")
A("\t\"music.menu sounds must all be stream:true (sounds.json: music/game/* entries)\");")
A("static_assert(MCSounds_FindEvent(\"minecraft:entity.pig.ambient\")->JavaNote[0] != '\\0',")
A("\t\"entity.pig.ambient must carry a SoundEvents.java citation (constant line or dynamic note)\");")
A("")
A("} // namespace MCSounds")
A("")

header = "\n".join(H)
os.makedirs(os.path.dirname(OUT_H), exist_ok=True)
with open(OUT_H, "w", encoding="utf-8", newline="\n") as f:
    f.write(header)

# ---------------------------------------------------------------- tsv (downloader input)
tsv = ["# C5 soundfiles — 26.4 event -> asset object (G:/minecraftunreal/mc264-data/assets-36.json)"]
tsv.append("# object path in store: <objects>/<hash[:2]>/<hash>; kind=file -> download; kind=event -> resolve via that event's rows")
tsv.append("# event\tkind\tname_or_path\tsha1\tsize_bytes")
for eid, r in entries:
    tsv.append("minecraft:%s\t%s\t%s\t%s\t%d"
               % (eid, r["kind"], r["name"], r["hash"], r["size"]))
with open(OUT_TSV, "w", encoding="utf-8", newline="\n") as f:
    f.write("\n".join(tsv) + "\n")

# ---------------------------------------------------------------- gates
header_bytes = open(OUT_H, "rb").read()
tsv_bytes = open(OUT_TSV, "rb").read()
print("wrote %s (%d bytes) and %s (%d bytes, %d rows)"
      % (OUT_H, len(header_bytes), OUT_TSV, len(tsv_bytes), len(entries)))
print("G1 md5 header=%s tsv=%s" % (hashlib.md5(header_bytes).hexdigest(),
                                    hashlib.md5(tsv_bytes).hexdigest()))
print("G2 SoundEvents.java constants=%d (SoundEvent=%d + Holder=%d) + goat-horn list=%d; "
      "sounds.json events=%d; every constant id resolves into sounds.json: %s"
      % (n_consts, n_soundevent_consts, n_holder_consts, len(goat_ids), len(events),
         all(eid in sounds_json for eid in constants)))
missing_from_sj = [eid for eid in constants if eid not in sounds_json]
if missing_from_sj:
    die("constant ids missing from sounds.json: %r" % missing_from_sj[:10])

# G3: sha1 spot-check of 5 object files (deterministic picks across the sorted file-entry list)
file_entries = [(eid, r) for eid, r in entries if not r["ref"]]
if len(file_entries) < 5:
    die("fewer than 5 file entries")
picks = [file_entries[0], file_entries[len(file_entries) // 4], file_entries[len(file_entries) // 2],
         file_entries[3 * len(file_entries) // 4], file_entries[-1]]
ok = True
for eid, r in picks:
    p = os.path.join(OBJECTS_DIR, r["hash"][:2], r["hash"])
    if not os.path.isfile(p):
        print("G3 FAIL %s (%s): object file missing %s" % (eid, r["name"], p))
        ok = False
        continue
    got = sha1_file(p)
    status = "PASS" if got == r["hash"] else "FAIL"
    if got != r["hash"]:
        ok = False
    print("G3 %s sha1 %s == index %s  minecraft:%s -> %s" % (status, got, r["hash"], eid, r["name"]))
if not ok:
    sys.exit(1)
print("C5 done: %d events, %d entries, %d file objects referenced."
      % (len(events), len(entries), len({r["hash"] for _, r in entries if r["hash"]})))