#!/bin/bash
# build.sh: makes Content/MCUnreal/Data/mcserverdebug.jar (needs a JDK 25 and an unpacked Paper 26.4 server, as below).
cd "$(dirname "$0")"; J="C:/java/jdk-25/bin"; S="C:/paper-server"; OUT=../../Content/MCUnreal/Data/mcserverdebug.jar
CP="$S/versions/26.4/paper-26.4.jar"; while IFS= read -r j; do CP="$CP;$j"; done < <(find "$S/libraries" -name '*.jar'); echo "-cp \"$CP\"" | sed 's#\\#/#g' > cp.args
rm -rf out; mkdir out; "$J/javac.exe" @cp.args -nowarn -d out src/mcunreal/*.java && cp plugin.yml out/ && "$J/jar.exe" cf "$OUT" -C out . && ls -la "$OUT"; rm -rf out cp.args
