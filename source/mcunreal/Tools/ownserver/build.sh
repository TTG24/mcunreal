#!/bin/bash
# build.sh: makes Content/MCUnreal/Data/mcownserver.jar (JDK 25 and Mojang's official server jar as below; nothing is downloaded).
cd "$(dirname "$0")"; J="C:/java/jdk-25/bin"; S="${S:-../../../mc264-data/server-26.4.1.jar}"; OUT=${OUT:-../../Content/MCUnreal/Data/mcownserver.jar}
rm -rf out official; mkdir -p out/first official; "$J/javac.exe" -d out/first src/mcunreal/Unpack.java && "$J/java.exe" -cp out/first mcunreal.Unpack "$S" official || exit 1
echo "-cp \"$(cat official/classpath.txt)\"" > cp.args; mkdir out/all; "$J/javac.exe" @cp.args -Xlint:-options -nowarn -d out/all src/mcunreal/*.java || { rm -rf out official cp.args; exit 1; }
"$J/jar.exe" cf "$OUT" -C out/all . && ls -la "$OUT"; rm -rf out official cp.args
