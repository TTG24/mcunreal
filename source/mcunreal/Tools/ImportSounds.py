# Tools/ImportSounds.py — P7S offline sound import (editor commandlet).
# Run: "C:/Program Files/Epic Games/UE_5.9/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
#        "G:\minecraftunreal\mcunreal\MCUnreal.uproject" -run=pythonscript
#        -script="G:\minecraftunreal\mcunreal\Tools\ImportSounds.py" -abslog="...ImportSounds.log"
#
# Imports the P7S subset of 26.4 sound oggs (C5B-extracted at G:/minecraftunreal/mc264-data/sounds/<h2>/<hash>.ogg)
# into /Game/MCUnreal/Sounds/<hash[:10]> as USoundWave assets via USoundFactory (Engine
# Editor/AudioEditor/Classes/Factories/SoundFactory.h:175 "ogg;OGG Vorbis bitstream format").
#
# Subset selection (TASK-P7S.md): block sound sets for join-area + common blocks
# (stone, grass[=dirt/gravel set in 26.4, Blocks.java:108], wood/planks, gravel, sand, glass),
# player hurt/step/land, UI click. Asset name = sha1 hash prefix (10 hex chars) — deterministic,
# matches the Hash column in Generated/MCSounds.generated.h so C++ can resolve event->asset.
#
# Mode: set MC_IMPORT_MODE env var to "spike" (block.stone.break only, 4 files) or "full".
import os
import unreal

DATA = "G:/minecraftunreal/mc264-data"
OGG_ROOT = os.path.join(DATA, "sounds")
TSV = os.path.join(DATA, "soundfiles.tsv")
DEST = "/Game/MCUnreal/Sounds"

MODE = os.environ.get("MC_IMPORT_MODE", "full")

# Event prefixes for the full subset. block.* sets: stone/grass/wood/gravel/sand/glass cover
# join-area terrain (dirt->GRAVEL set per Blocks.java:108, chest/planks->WOOD) + common builds.
FULL_PREFIXES = [
    "minecraft:block.stone.",
    "minecraft:block.grass.",
    "minecraft:block.wood.",
    "minecraft:block.gravel.",
    "minecraft:block.sand.",
    "minecraft:block.glass.",
]
# Exact events: player hurt (entity.player.hurt, SoundEvents.java:924 -> damage/hit1-3.ogg) and
# landing. 26.4 has NO "player.land" event; the landing sounds are entity.player.small_fall /
# big_fall (damage/fallsmall.ogg, damage/fallbig.ogg). Player step = block step events (no
# dedicated player step sound in 26.4). UI click per task (Gui read-only, sound only).
FULL_EVENTS = [
    "minecraft:entity.player.hurt",
    "minecraft:entity.player.small_fall",
    "minecraft:entity.player.big_fall",
    "minecraft:ui.button.click",
]
# P4F mob ambient/hurt/death (GA5 + damage/death sounds). Event keys verified
# present in Generated/MCSounds.generated.h; 26.4 creeper has NO ambient event
# (MCSounds.generated.h only defines creeper.death/creeper.hurt), so creeper
# contributes hurt+death only -> 17 event keys total.
MOB_EVENTS = [
    "minecraft:entity.pig.ambient",
    "minecraft:entity.pig.hurt",
    "minecraft:entity.pig.death",
    "minecraft:entity.sheep.ambient",
    "minecraft:entity.sheep.hurt",
    "minecraft:entity.sheep.death",
    "minecraft:entity.chicken.ambient",
    "minecraft:entity.chicken.hurt",
    "minecraft:entity.chicken.death",
    "minecraft:entity.wolf.ambient",
    "minecraft:entity.wolf.hurt",
    "minecraft:entity.wolf.death",
    "minecraft:entity.zombie.ambient",
    "minecraft:entity.zombie.hurt",
    "minecraft:entity.zombie.death",
    "minecraft:entity.creeper.hurt",
    "minecraft:entity.creeper.death",
]


def read_manifest():
    """soundfiles.tsv: event \t kind \t name_or_path \t sha1 \t size. kind=file rows only."""
    rows = []
    with open(TSV, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            parts = line.split("\t")
            if len(parts) != 5 or parts[1] != "file":
                continue
            event, _kind, path, sha1, size = parts
            rows.append((event, path, sha1, int(size)))
    return rows


def main():
    if MODE == "spike":
        rows = [r for r in read_manifest() if r[0].startswith("minecraft:block.stone.break")]
    else:
        # .idle events (e.g. block.sand.idle, 21 ambient-loop files) excluded: not played by
        # break/place/hit/step/fall paths.
        rows = [r for r in read_manifest()
                if not r[0].endswith(".idle")
                and (any(r[0].startswith(p) for p in FULL_PREFIXES)
                     or r[0] in FULL_EVENTS or r[0] in MOB_EVENTS)]
    # de-dupe by sha1 (same file can back multiple events)
    seen = {}
    for event, path, sha1, size in rows:
        seen.setdefault(sha1, (event, path, size))
    unreal.log(f"[ImportSounds] mode={MODE} events={len(rows)} unique-ogg={len(seen)}")

    os.makedirs(os.path.join("G:/minecraftunreal/mcunreal/Content/MCUnreal/Sounds"), exist_ok=True)

    imported = 0
    failed = []
    for sha1, (event, path, size) in sorted(seen.items(), key=lambda kv: kv[1][0]):
        ogg = os.path.join(OGG_ROOT, sha1[:2], sha1 + ".ogg").replace("\\", "/")
        if not os.path.isfile(ogg.replace("/", "\\")):
            failed.append((event, sha1, "missing ogg"))
            continue
        asset_name = "s_" + sha1[:10]
        task = unreal.AssetImportTask()
        task.filename = ogg
        task.destination_path = DEST
        task.destination_name = asset_name
        task.automated = True
        task.replace_existing = True
        task.save = True
        try:
            # UE 5.9: AssetTools is NOT an EditorSubsystem (spike run 2026-12-20:
            # get_editor_subsystem(unreal.AssetTools) -> "Cannot nativize 'AssetTools' as 'Class'").
            # Correct accessor: AssetToolsHelpers.get_asset_tools().
            tool = unreal.AssetToolsHelpers.get_asset_tools()
            tool.import_asset_tasks([task])
            imported += 1
        except Exception as e:  # noqa: BLE001
            failed.append((event, sha1, str(e)))

    unreal.log(f"[ImportSounds] imported={imported} failed={len(failed)}")
    for f in failed:
        unreal.log_error(f"[ImportSounds] FAIL {f}")

    # GS1 spot-check support: dump duration of every imported USoundWave.
    assets = unreal.EditorAssetLibrary.list_assets(DEST, recursive=False, include_folder=False)
    for a in assets:
        sw = unreal.EditorAssetLibrary.load_asset(a)
        if sw and isinstance(sw, unreal.SoundWave):
            unreal.log(f"[ImportSounds] DUR {a} duration={sw.duration:.4f}s")
    unreal.log(f"[ImportSounds] DONE total-assets={len(assets)}")


main()