@echo off
rem Builds bridge\mcunreal-bridge.jar for Java 25, the Java that Minecraft 26.4.1 runs with. Only needed after a change: the built file lies here already.
setlocal
set "JDK=%JAVA_HOME%"
for /d %%D in ("%ProgramFiles%\Amazon Corretto\jdk25*") do set "JDK=%%D"
if exist "%~dp0classes" rmdir /s /q "%~dp0classes"
"%JDK%\bin\javac.exe" --release 25 -encoding UTF-8 -Xlint:all -d "%~dp0classes" "%~dp0src\mcunreal\Bridge.java" || exit /b 1
"%JDK%\bin\jar.exe" --create --file "%~dp0mcunreal-bridge.jar" --date 2026-12-26T00:00:00Z --main-class mcunreal.Bridge -C "%~dp0classes" . || exit /b 1
rmdir /s /q "%~dp0classes"
echo Built mcunreal-bridge.jar
