#!/bin/bash
# Compiles the motions of all creatures (Entity/MCMobMotion.cpp) outside Unreal and compares them with what Minecraft itself answered (dev_tests/entity_poses.txt, made by
# java/run_dump_entities.sh from your own copy; never public). check_poses.sh [Kind]
D=$(cd "$(dirname "$0")/.." && pwd -W); cd "$D"
V=$(ls -d "/c/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/MSVC/"*/bin/Hostx64/x64/cl.exe | head -1); V=${V%/bin/*}; K="C:/Program Files (x86)/Windows Kits/10"; S=$(ls "/c/Program Files (x86)/Windows Kits/10/Include" | grep '^10' | tail -1)
export INCLUDE="$(cygpath -w "$V/include");$K/Include/$S/ucrt;$K/Include/$S/um;$K/Include/$S/shared" LIB="$(cygpath -w "$V/lib/x64");$K/Lib/$S/ucrt/x64;$K/Lib/$S/um/x64"
O=$(cygpath -m "${TMPDIR:-/tmp}/posecheck"); mkdir -p "$O"; P=${SRC:-Source/mcunreal/Private}
MSYS2_ARG_CONV_EXCL='*' "$V/bin/Hostx64/x64/cl.exe" /nologo /std:c++20 /EHsc /O1 /MP /W0 /I$P /Fo"$O/" /Fe"$O/posecheck.exe" $P/Entity/MCMobMotion.cpp $P/Entity/MCModelRuntime.cpp Tools/dev_tests/pose_check.cpp > "$O/log.txt" 2>&1 || { grep -c 'error C' "$O/log.txt"; grep 'error' "$O/log.txt" | sort -u -t: -k3 | head -${ERRS:-40}; exit 1; }
"$O/posecheck.exe" Content/MCUnreal/Data/mcentities.bin Tools/dev_tests/entity_poses.txt $1
