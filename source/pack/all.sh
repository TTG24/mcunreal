#!/bin/bash
# all.sh [bake]: editor build, game build, with "bake" also the materials, then the package: everything a test of the build without the editor needs
cd /g/minecraftunreal/dev; r=$(bash stage/build.sh | tail -1); echo "editor: $r"; r=$(N=25 bash stage/buildgame.sh); echo "game: $r"; [ "$1" = bake ] && timeout 220 python pack/bake.py | head -2; bash pack/pack.sh | grep -v GPUSim
