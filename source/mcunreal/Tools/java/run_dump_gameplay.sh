#!/bin/bash
# Regenerates Content/MCUnreal/Data/mcgameplay.bin from the Paper 26.4 classes.
S="/c/paper-server"; J="/c/java/jdk-25/bin"
# The Paper jar goes first: it carries patched copies of library classes (com.mojang.logging.LogUtils).
CP="C:/paper-server/versions/26.4/paper-26.4.jar;"$(find "$S/libraries" -name '*.jar' | sed 's#^/e/#E:/#' | tr '\n' ';')
D=/g/minecraftunreal/mcunreal; O=$(cygpath -w "$(mktemp -d)")
"$J/javac.exe" -cp "$CP" -d "$O" "$(cygpath -w $D/Tools/java/DumpGameplay.java)" 2>&1 | grep -v '^Note' | head -20
cd "$O" && "$J/java.exe" -cp "$O;$CP" DumpGameplay "$(cygpath -m $D/Content/MCUnreal/Data/mcgameplay.bin)" 2>&1 | tail -14
