#!/bin/bash
# pack.sh [Development|Shipping]: cooks and stages the build without the editor to dev/pack/out. The program itself comes from stage/buildgame.sh, the materials from pack/bake.py.
C=${1:-Development}; cd /g/minecraftunreal/dev
nice -n 19 "C:/Program Files/Epic Games/UE_5.9/Engine/Build/BatchFiles/RunUAT.bat" BuildCookRun -project=G:/minecraftunreal/dev/mcunreal/MCUnreal.uproject -noP4 -platform=Win64 -target=MCUnreal -clientconfig=$C -skipbuild -nocompile -nocompileuat -cook -stage -pak -iostore -stagingdirectory=G:/minecraftunreal/dev/pack/out -unattended -utf8output > results/pack_raw.txt 2>&1
echo "exit $?"; grep -E "Error:|ERROR|BUILD SUCCESSFUL|BUILD FAILED|Success -" results/pack_raw.txt | sort -u | cut -c1-300 | head -25; du -sh pack/out/* 2>/dev/null
