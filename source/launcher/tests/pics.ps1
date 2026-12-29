# Builds and draws pictures without opening a window: pics.ps1 [numbers]
param([string[]]$n = @(), [string]$to = 'G:/minecraftunreal/launcher/data-test/pics')
& "$PSScriptRoot/../build.bat" 2>&1 | Where-Object { $_ -match 'error|warn.*CS' } ; if ($LASTEXITCODE) { exit 1 }
& "$PSScriptRoot/../bin/MCUnrealLauncher.exe" --data G:/minecraftunreal/launcher/data-test/pics --pictures $to @n 2>&1 | Out-String
