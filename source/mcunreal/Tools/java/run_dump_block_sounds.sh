#!/bin/bash
# Regenerates Content/MCUnreal/Data/mcblocksounds.bin with the 26.4 client's own classes (client jar + PrismLauncher's libraries).
D=$(cd "$(dirname "$0")/../.." && pwd); J="/c/java/jdk-25/bin"
CP=$(python - <<'P'
import json, os
r = os.environ['APPDATA'].replace('\\', '/') + '/PrismLauncher/'; out = ['G:/minecraftunreal/mc264-data/client-26.4.jar']
libs = [l['name'] for l in json.load(open(r + 'meta/net.minecraft/26.4.json'))['libraries']] + [f'org.lwjgl:{m}:3.4.3-mojang' for m in ('lwjgl', 'lwjgl-natives-windows', 'lwjgl-stb', 'lwjgl-stb-natives-windows', 'lwjgl-opengl', 'lwjgl-jemalloc', 'lwjgl-jemalloc-natives-windows', 'lwjgl-sdl')]
for n in libs:
    p = n.split(':'); f = r + 'libraries/' + p[0].replace('.', '/') + f'/{p[1]}/{p[2]}/{p[1]}-{p[2]}' + (f'-{p[3]}' if len(p) > 3 else '') + '.jar'
    if os.path.exists(f): out.append(f)
print(';'.join(out))
P
)
O=$(cygpath -w "$(mktemp -d)")
"$J/javac.exe" -cp "$CP" -d "$O" "$(cygpath -w $D/Tools/java/DumpBlockSounds.java)" "$(cygpath -w $D/Tools/java/DumpTags.java)" 2>&1 | grep -v '^Note' | head -${LINES_MAX:-30}
cd "$O" && "$J/java.exe" --enable-native-access=ALL-UNNAMED -cp "$O;$CP" DumpBlockSounds "$(cygpath -m $D/Content/MCUnreal/Data/mcblocksounds.bin)" "$(cygpath -m $D/Content/MCUnreal/Data/mcblocksoundsets.txt)" 2>&1 | grep -v '^\s*at java\|WARNING:' | tail -24
