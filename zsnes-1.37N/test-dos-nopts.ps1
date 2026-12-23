# Opens Misc > About > N Options in the DOS client under DOSBox-X, ticks Don't Autodetect Sound,
# opens the NETPLAY menu (Internet, Modem and IPX by default on DOS), saves the configuration and
# prints the ZSNES-N lines of zsnes.cfg. This moves the real mouse, so leave the desktop alone.
param([string]$Exe = "$PSScriptRoot/../build/dos/zs137cw.exe", [string]$ScreenshotDir = "$PSScriptRoot/../screenshots/dos",
      [string]$DosBoxExe, [string]$Tag = 'nopts')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/dosbox-common.ps1"
. "$PSScriptRoot/dosbox-click.ps1"
New-Item -Type Directory -Force $ScreenshotDir | Out-Null
$dir = Join-Path $env:TEMP ('zsnes-dos-nopts-' + [guid]::NewGuid())
New-Item -Type Directory $dir | Out-Null
Copy-Item $Exe (Join-Path $dir 'ZSNESN.EXE')
Set-Content -Encoding ASCII (Join-Path $dir 'zsnes.cfg') @('SaveDirectory = C:\')
$config = New-DosBoxConfig $dir @('AUTOTYPE -w 6 -p 1 z', 'ZSNESN.EXE')
$box = Start-DosBox (Find-DosBox $DosBoxExe) $config
function Shot([string]$name) { Save-WindowImage $box (Join-Path $ScreenshotDir "$Tag-$name.png") }
# GUI pixels (256x224): drawn at twice the size, 64 and 16 pixels into the 640x480 capture.
function Gui([int]$x, [int]$y) { & $click ($x * 2 + 64) ($y * 2 + 16) }
try {
    Start-Sleep -Seconds 12
    $click = New-GuestClicker $box
    Gui 207 8; Gui 210 82
    Shot '1-about'
    Gui 175 39
    Start-Sleep -Milliseconds 500
    Shot '2-options'
    Gui 41 131
    Shot '3-nodetect'
    Gui 165 8
    Shot '4-netmenu'
    Gui 165 8
    Gui 207 8; Gui 210 62
    Start-Sleep -Seconds 1
    Get-Content (Join-Path $dir 'zsnes.cfg') | Where-Object { $_ -match 'Netplay|Autodetect' }
} finally {
    if (!$box.HasExited) { $box.Kill() }
    Start-Sleep 1
    Remove-Item -Recurse -Force $dir -ErrorAction SilentlyContinue
}
