#!/bin/bash
# DOOR=1 bash build.sh: a program for my own tests with the stand-in for Mojang, never to be given out (make.py looks for it).
# build.sh: the program for everyone. A project of its own (dev/pub) with the same sources as the staging copy, MC_PUBLIC=1, its own icon, of NVIDIA's plugins only DLSS with Ray Reconstruction (the user's decision of 2026-12-28, as a beta), and without a single file of Mojang. Result: dev/release/pub
cd /g/minecraftunreal/dev; mkdir -p pub/mcunreal; R() { MSYS2_ARG_CONV_EXCL="*" robocopy "$@" /MIR /NFL /NDL /NJH /NJS /NP > /dev/null; }
# The game without the editor takes its materials from dev/mcunreal/Content/MCBaked. Made anew whenever a file that makes one is newer: 1.0.2 and 1.0.3 went out with the old material of the cracks (2026-12-28)
[ "$1" = code ] || { N=$(grep -rl "MCMat::Keep(\|MCMat::FSlot" stage/Source | xargs ls -t | head -1); [ "$N" -nt mcunreal/Content/MCBaked/MC_DestroyMat.uasset ] && { bash stage/build.sh | tail -1; python pack/bake.py || { echo "THE MATERIALS COULD NOT BE SAVED"; exit 1; }; }; }
W='G:\minecraftunreal\dev'; R "$W\\stage\\Source" "$W\\pub\\mcunreal\\Source" /XF MCTestDoor.h; rm -f pub/mcunreal/Source/mcunreal/Private/Net/MCTestDoor.h; [ -n "$DOOR" ] && cp stage/Source/mcunreal/Private/Net/MCTestDoor.h pub/mcunreal/Source/mcunreal/Private/Net/; touch pub/mcunreal/Source/mcunreal/Private/Net/MCAccount.cpp
# The touch: the compiler does not see that the door came or went. (This remark stood in the middle of the line until 2026-12-30, and nothing behind it was copied: 1.0.8 nearly went out with old materials)
R "$W\\stage\\Shaders" "$W\\pub\\mcunreal\\Shaders"; R "$W\\mcunreal\\Config" "$W\\pub\\mcunreal\\Config"; R "$W\\mcunreal\\Content\\MCBaked" "$W\\pub\\mcunreal\\Content\\MCBaked"; R "$W\\mcunreal\\Plugins\\XeSS" "$W\\pub\\mcunreal\\Plugins\\XeSS"; for p in DLSS StreamlineNGXCommon; do R "$W\\mcunreal\\Plugins\\NVIDIA\\$p" "$W\\pub\\mcunreal\\Plugins\\NVIDIA\\$p" /XD Intermediate; done
for d in Shaders Content/MCBaked; do S0=mcunreal/$d; [ $d = Shaders ] && S0=stage/$d; diff -rq $S0 pub/mcunreal/$d > results/pub_differs.txt || { echo "OLD FILES IN THE PACK: $d"; head -3 results/pub_differs.txt; exit 1; }; done
mkdir -p pub/mcunreal/Build/Windows pub/mcunreal/Content/MCUnreal; cp release/icon.ico pub/mcunreal/Build/Windows/Application.ico
python - <<'P'
import json; j=json.load(open('G:/minecraftunreal/dev/mcunreal/MCUnreal.uproject')); j['Plugins']=[p for p in j['Plugins'] if p['Name'] not in ('StreamlineCore','StreamlineReflex','StreamlineDLSSG')]; json.dump(j,open('G:/minecraftunreal/dev/pub/mcunreal/MCUnreal.uproject','w'),indent=1)
p='G:/minecraftunreal/dev/pub/mcunreal/Config/DefaultInput.ini'; s=open(p,encoding='utf-8').read(); s=s.replace('+ConsoleKeys=Tilde','').replace('bShowConsoleOnFourFingerTap=True','bShowConsoleOnFourFingerTap=False'); open(p,'w',encoding='utf-8').write(s)
P
export MC_PUBLIC=1; U="C:/Program Files/Epic Games/UE_5.9/Engine/Build/BatchFiles"; J=G:/minecraftunreal/dev/pub/mcunreal/MCUnreal.uproject
nice -n 19 "$U/Build.bat" MCUnreal Win64 Development -Project=$J -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=${J2:-12} > results/pub_raw.txt 2>&1; grep -E "error|Result:" results/pub_raw.txt | sort -u | cut -c1-260 | head -20
grep -q "Result: Succeeded" results/pub_raw.txt || exit 1
[ "$1" = code ] || nice -n 19 "$U/Build.bat" MCUnrealEditor Win64 Development -Project=$J -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=${J2:-12} 2>&1 | grep -E "error|Result:" | sort -u | cut -c1-240 | head -8      # the cooking wants it
[ "$1" = code ] || { nice -n 19 "$U/RunUAT.bat" BuildCookRun -project=$J -noP4 -platform=Win64 -target=MCUnreal -clientconfig=Development -skipbuild -nocompile -nocompileuat -cook -stage -pak -iostore -stagingdirectory=G:/minecraftunreal/dev/release/pub -unattended -utf8output > results/pub_pack.txt 2>&1; echo "pack $?"; grep -E "Error:|ERROR|BUILD FAILED|Success -" results/pub_pack.txt | sort -u | cut -c1-240 | head; }

[ "$1" = code ] || for f in mcunreal/Content/MCBaked/*.uasset; do m=$(basename $f .uasset); grep -aq "$m" release/pub/Windows/MCUnreal/Content/Paks/MCUnreal-Windows.utoc || { echo "THE MATERIAL $m IS MISSING FROM THE PACK"; exit 1; }; done
[ "$1" = code ] || grep -aq "m_SimpleVolumetricCloud_Inst" /g/minecraftunreal/dev/release/pub/Windows/MCUnreal/Content/Paks/MCUnreal-Windows.utoc || { echo "THE CLOUDS ARE MISSING FROM THE PACK"; exit 1; } # they were from 1.0.0 to 1.0.2
