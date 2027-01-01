$ErrorActionPreference = "Stop"
$installDir = Join-Path $env:LOCALAPPDATA "Programs\TypeFlow"
New-Item -ItemType Directory -Force -Path $installDir | Out-Null

$srcExe = Join-Path $PSScriptRoot "typeflow.exe"
$dstExe = Join-Path $installDir "typeflow.exe"
Copy-Item -Force $srcExe $dstExe

$srcUninst = Join-Path $PSScriptRoot "uninstall.ps1"
$dstUninst = Join-Path $installDir "uninstall.ps1"
Copy-Item -Force $srcUninst $dstUninst

# Create Start Menu shortcut
$startMenu = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs"
$lnkPath = Join-Path $startMenu "TypeFlow.lnk"
$ws = New-Object -ComObject WScript.Shell
$sc = $ws.CreateShortcut($lnkPath)
$sc.TargetPath = $dstExe
$sc.WorkingDirectory = $installDir
$sc.Description = "TypeFlow - Typing Practice & Music"
$sc.Save()

# Register in Windows Apps & Features (HKCU)
$regPath = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\TypeFlow"
New-Item -Path $regPath -Force | Out-Null
Set-ItemProperty -Path $regPath -Name "DisplayName" -Value "TypeFlow"
Set-ItemProperty -Path $regPath -Name "DisplayVersion" -Value "0.2.0"
Set-ItemProperty -Path $regPath -Name "Publisher" -Value "TypeFlow"
Set-ItemProperty -Path $regPath -Name "InstallLocation" -Value $installDir
Set-ItemProperty -Path $regPath -Name "DisplayIcon" -Value $dstExe
Set-ItemProperty -Path $regPath -Name "UninstallString" -Value "powershell.exe -NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File `"$dstUninst`""
Set-ItemProperty -Path $regPath -Name "NoModify" -Value 1 -Type DWord
Set-ItemProperty -Path $regPath -Name "NoRepair" -Value 1 -Type DWord

# Launch TypeFlow after install
Start-Process -FilePath $dstExe
