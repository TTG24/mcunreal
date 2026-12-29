#!/bin/bash
# stage.sh: puts dev/stage into the test copy and builds it, gently (the user may be playing)
cd /g/minecraftunreal; S='G:\minecraftunreal\dev\stage'; D='G:\minecraftunreal\dev\mcunreal'
MSYS2_ARG_CONV_EXCL="*" robocopy "$S\\Source" "$D\\Source" /MIR /NDL /NJH /NJS /NP /FP /NS /NC | tr -d '\r\t' | sed 's/^ *//' | grep -E '^[A-Z]:' | grep -v EXTRA | sed "s#stage.Source#mcunreal\\\\Source#" | tr '\\\\' '/' | while read -r f; do [ -f "$f" ] && touch "$f"; done # a file that was changed while the last build ran is older than its result: the compiler left it out (2026-12-28)
 cp dev/stage/Shaders/MCTerrain/* dev/mcunreal/Shaders/MCTerrain/
( cd dev/mcunreal/Binaries/Win64 && rm -f *.held* 2>/dev/null; for f in UnrealEditor-MCUnreal UnrealEditor-MCTerrainGpu; do for e in dll pdb; do [ -f $f.$e ] && { python -c "open('$f.$e','r+b').close()" 2>/dev/null || mv $f.$e $f.$(date +%s).held.$e; }; done; done )
nice -n 19 "C:/Program Files/Epic Games/UE_5.9/Engine/Build/BatchFiles/Build.bat" MCUnrealEditor Win64 Development -Project="G:/minecraftunreal/dev/mcunreal/MCUnreal.uproject" -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=${J:-8} > dev/results/build_raw.txt 2>&1
grep -aE "error|Result:" dev/results/build_raw.txt | sed -E 's#^.*[\\/](Private|MCTerrainGpu)[\\/]##' | sort -u | cut -c1-280 | head -25
