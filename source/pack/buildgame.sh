#!/bin/bash
# builds the program without the Unreal Editor in it: buildgame.sh [Development|Shipping]. Only the sources are mirrored, a test game may be running.
C=${1:-Development}; S='G:\minecraftunreal\dev\stage'; D='G:\minecraftunreal\dev\mcunreal'
MSYS2_ARG_CONV_EXCL="*" robocopy "$S\\Source" "$D\\Source" /MIR /NFL /NDL /NJH /NJS /NP >/dev/null
nice -n 19 "C:/Program Files/Epic Games/UE_5.9/Engine/Build/BatchFiles/Build.bat" MCUnreal Win64 $C -Project="G:/minecraftunreal/dev/mcunreal/MCUnreal.uproject" -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=${J:-12} > /g/minecraftunreal/dev/results/game_raw.txt 2>&1
grep -E "error|Result:" /g/minecraftunreal/dev/results/game_raw.txt | sed -E 's#^.*[\\/](Private|MCTerrainGpu)[\\/]##' | sort -u | cut -c1-280 | head -${N:-40}
