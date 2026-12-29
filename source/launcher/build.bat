@echo off
rem Builds the launcher into launcher\bin (or into the folder named by LAUNCHER_BIN, while the launcher is open). "build.bat tests" also builds the two stand-ins for the tests. Needs the .NET SDK 10; asks the internet for nothing.
setlocal
set DOTNET_CLI_TELEMETRY_OPTOUT=1
set DOTNET_NOLOGO=1
set DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE=1
if not defined LAUNCHER_BIN set LAUNCHER_BIN=bin
set DOTNET=dotnet
set MCTESTARG=
if /i "%~1"=="tests" set MCTESTARG=-p:McTest=1
if exist "%ProgramFiles%\dotnet\dotnet.exe" set "DOTNET=%ProgramFiles%\dotnet\dotnet.exe"
call :one src\MCUnrealLauncher.csproj %LAUNCHER_BIN% || exit /b 1
if /i not "%~1"=="tests" goto done
call :one tests\standin_game\standin_game.csproj data-test\standin_game || exit /b 1
call :one tests\standin_official\standin_official.csproj data-test\standin_official || exit /b 1
:done
echo Done. Start it with "MCUnreal Launcher.bat".
exit /b 0
:one
"%DOTNET%" build "%~dp0%~1" -c Release -o "%~dp0%~2" --configfile "%~dp0src\NuGet.config" %MCTESTARG% -v quiet -clp:ErrorsOnly;Summary
if errorlevel 1 (echo Building %~1 failed. & exit /b 1)
exit /b 0
