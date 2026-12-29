@echo off
rem Starts MCUnreal for playing without a frame limit (Max Framerate in the Video Settings still counts). Automated tests keep the project's 30 fps cap.
rem   play.bat          DirectX 12 or Vulkan, as chosen in Options, Video Settings, Graphics API
rem   play.bat dx12     DirectX 12 this time     play.bat vulkan     Vulkan this time
rem   play.bat editor   the same game inside the Unreal Editor's program, as until 2026-12-28: slower, needs more memory
rem Renews the Minecraft sign-in when there is one (signin.bat); does nothing otherwise.
python "%~dp0signin.py" --refresh
set API=
set EXE=%~dp0mcunreal\Game\MCUnreal\Binaries\Win64\MCUnreal.exe
set FIRST=-UserDir=G:/minecraftunreal/mcunreal/
set INI=%~dp0mcunreal\Saved\Config\Windows\GameUserSettings.ini
if /i "%~1"=="editor" set EXE=C:/Program Files/Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe
if /i "%~1"=="editor" set FIRST="G:/minecraftunreal/mcunreal/MCUnreal.uproject" -game
if /i "%~1"=="editor" set INI=%~dp0mcunreal\Saved\Config\WindowsEditor\GameUserSettings.ini
set MARK=%~dp0mcunreal\Saved\vulkan_starting
rem The game removes the mark when its title screen is up. Still there: Vulkan did not get that far last time, so this start uses DirectX 12.
if exist "%MARK%" (
  echo Vulkan did not start last time, using DirectX 12. Start again to try Vulkan once more.
  set API=-dx12
  del "%MARK%"
) else (
  findstr /i /c:"PreferredRHI=vulkan" "%INI%" >nul 2>nul && echo started > "%MARK%"
)
if /i "%~1"=="dx12" set API=-dx12
if /i "%~1"=="vulkan" set API=-vulkan
if "%API%"=="-dx12" if exist "%MARK%" del "%MARK%"
start "" "%EXE%" %FIRST% %API% -windowed -ResX=1920 -ResY=1080 -mc.username=Player "-ExecCmds=mc.test.cmdfile.path mc_cmd_Player.txt,t.MaxFPS 0" "-LogCmds=LogMCNoise off" "-abslog=G:/minecraftunreal/mcunreal/Saved/Logs/Player.log"
