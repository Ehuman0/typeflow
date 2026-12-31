$installDir = Join-Path $env:LOCALAPPDATA "Programs\TypeFlow"
$lnkPath = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs\TypeFlow.lnk"
$regPath = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\TypeFlow"

Get-Process -Name "typeflow" -ErrorAction SilentlyContinue | Stop-Process -Force
if (Test-Path $lnkPath) { Remove-Item -Force $lnkPath }
if (Test-Path $regPath) { Remove-Item -Recurse -Force $regPath }
if (Test-Path $installDir) { Remove-Item -Recurse -Force $installDir -ErrorAction SilentlyContinue }
