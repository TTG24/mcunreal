#!/usr/bin/env python3
"""Q05 build_sounds.py - prepare ALL game sounds from the vanilla asset index.

Reads the PrismLauncher asset index used by Minecraft 26.4
(%APPDATA%/PrismLauncher/meta/net.minecraft/26.4.json -> assetIndex.id ->
indexes/<id>.json), parses minecraft/sounds.json from the object store
(objects/<first 2 hex of sha1>/<sha1>), copies every referenced .ogg into
G:/minecraftunreal/mcunreal/Content/MCUnreal/SoundsOgg/<path>.ogg and writes
G:/minecraftunreal/mcunreal/Content/MCUnreal/Data/mcsounds.bin (little endian):

  "MCS2" | i32 nEvents { u16 len, name; u8 replace; u16 len, subtitle key; u16 nSounds {
      u16 len, path-or-event-name; u8 isEvent; f32 volume; f32 pitch;
      i32 weight; u8 stream; i32 attenuationDistance; u8 preload } }

Defaults ported from
G:/minecraftunreal/java-src/c264/net/minecraft/client/resources/
sounds/SoundEventRegistrationSerializer.java:
  replace                = false   (line 24)
  volume                 = 1.0     (lines 39, 52)
  pitch                  = 1.0     (lines 39, 54)
  weight                 = 1       (lines 39, 56)
  preload                = false   (lines 39, 58)
  stream                 = false   (lines 39, 59)
  attenuation_distance   = 16      (lines 39, 60)
  Sound.Type             = FILE    (lines 39, 51)
Standard library only.
"""
import json
import os
import shutil
import struct
import sys

PRISM = os.path.join(os.environ["APPDATA"], "PrismLauncher")
VERSION_META = os.path.join(PRISM, "meta", "net.minecraft", "26.4.json")
PROJ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OGG_OUT = os.path.join(PROJ, "Content", "MCUnreal", "SoundsOgg")
BIN_OUT = os.path.join(PROJ, "Content", "MCUnreal", "Data", "mcsounds.bin")


def wstr(buf, s):
    b = s.encode("utf-8")
    if len(b) > 0xFFFF:
        raise ValueError("string too long: %r" % s)
    return buf + struct.pack("<H", len(b)) + b


def asset_path(objects_root, entry):
    h = entry["hash"]
    return os.path.join(objects_root, h[:2], h)


def main():
    # Resolve the asset index id for 26.4 from its version metadata.
    with open(VERSION_META, encoding="utf-8") as f:
        meta = json.load(f)
    index_id = meta["assetIndex"]["id"]
    index_file = os.path.join(PRISM, "assets", "indexes", index_id + ".json")
    with open(index_file, encoding="utf-8") as f:
        index = json.load(f)
    objects_root = os.path.join(PRISM, "assets", "objects")

    sj_entry = index["objects"]["minecraft/sounds.json"]
    with open(asset_path(objects_root, sj_entry), encoding="utf-8") as f:
        sounds_json = json.load(f)

    os.makedirs(OGG_OUT, exist_ok=True)
    os.makedirs(os.path.dirname(BIN_OUT), exist_ok=True)

    events = []          # (name, replace, [(path, isEvent, vol, pitch, weight, stream, att, preload)])
    copied = set()       # relative ogg paths already copied
    missing = []         # (event, sound path) not present in the index
    total_ogg_bytes = 0

    for event_name, ev in sounds_json.items():
        # SoundEventRegistrationSerializer.java line 24: replace default false.
        replace = 1 if ev.get("replace", False) else 0
        sound_list = []
        for s in ev.get("sounds", []):
            if isinstance(s, str):
                # Plain string entry: Serializer line 38-39, all defaults.
                path = s
                is_event = 0
                volume, pitch, weight = 1.0, 1.0, 1
                stream, preload, att = 0, 0, 16
            else:
                # Object entry: Serializer lines 49-62.
                path = s["name"]
                is_event = 1 if s.get("type", "file") == "event" else 0  # line 51
                volume = float(s.get("volume", 1.0))          # line 52
                pitch = float(s.get("pitch", 1.0))            # line 54
                weight = int(s.get("weight", 1))              # line 56
                preload = 1 if s.get("preload", False) else 0  # line 58
                stream = 1 if s.get("stream", False) else 0    # line 59
                att = int(s.get("attenuation_distance", 16))   # line 60
            path = path.removeprefix("minecraft:")
            if is_event:
                sound_list.append((path, 1, volume, pitch, weight, stream, att, preload))
                continue
            rel = path + ".ogg"
            key = "minecraft/sounds/" + rel
            obj = index["objects"].get(key)
            if obj is None:
                missing.append((event_name, rel))
            elif rel not in copied:
                copied.add(rel)
                dst = os.path.join(OGG_OUT, rel.replace("/", os.sep))
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                src = asset_path(objects_root, obj)
                shutil.copyfile(src, dst)
                total_ogg_bytes += os.path.getsize(dst)
            sound_list.append((rel, is_event, volume, pitch, weight, stream, att, preload))
        events.append((event_name, replace, ev.get("subtitle") or "", sound_list))

    buf = b"MCS2"
    buf += struct.pack("<i", len(events))
    for name, replace, subtitle, sl in events:
        buf = wstr(buf, name)
        buf += struct.pack("<B", replace)
        buf = wstr(buf, subtitle)
        buf += struct.pack("<H", len(sl))
        for path, is_event, volume, pitch, weight, stream, att, preload in sl:
            buf = wstr(buf, path)
            buf += struct.pack("<BffiBiB", is_event, volume, pitch, weight, stream, att, preload)
    with open(BIN_OUT, "wb") as f:
        f.write(buf)

    n_sounds = sum(len(sl) for _, _, _, sl in events)
    print("asset index: %s (sounds.json sha1 %s)" % (index_id, sj_entry["hash"]))
    print("events: %d" % len(events))
    print("sound entries: %d" % n_sounds)
    print("ogg files copied: %d" % len(copied))
    print("missing files: %d" % len(missing))
    for ev, rel in missing[:20]:
        print("  MISSING %s -> %s" % (ev, rel))
    print("ogg bytes total: %d" % total_ogg_bytes)
    print("mcsounds.bin size: %d bytes -> %s" % (len(buf), BIN_OUT))
    return 0


if __name__ == "__main__":
    sys.exit(main())