# Opens the NETPLAY menu of a DOS client under DOSBox-X for combinations of the Misc Options netplay
# kinds (Show Internet/Modem/IPX Netplay in zsnes.cfg) and saves screenshots <ScreenshotDir>\<Tag>-<kinds>.png
# (kinds: none, i, m, x, im, ix, mx, imx). Keys come from DOSBox-X's AUTOTYPE (Z for the reminder,
# then Right three times from the GAME menu to NETPLAY), so nothing reaches the host desktop.
param([string]$Exe = "$PSScriptRoot/../build/dos/zs139cw.exe", [string]$ScreenshotDir = "$PSScriptRoot/../screenshots/dos",
      [string]$DosBoxExe, [string]$Tag = 'netmenu', [string[]]$Kinds = @('none','i','m','x','im','ix','mx','imx'))
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/dosbox-common.ps1"
New-Item -Type Directory -Force $ScreenshotDir | Out-Null
$dosbox = Find-DosBox $DosBoxExe
foreach ($kind in $Kinds) {
    $dir = Join-Path $env:TEMP ('zsnes-dos-netmenu-' + [guid]::NewGuid())
    New-Item -Type Directory $dir | Out-Null
    Copy-Item $Exe (Join-Path $dir 'ZSNESN.EXE')
    $show = if ($kind -eq 'none') { '' } else { $kind }
    # zsnes.cfg lines end at a carriage return.
    [IO.File]::WriteAllText((Join-Path $dir 'zsnes.cfg'), (@('SaveDirectory = C:\',
        "ShowInternetNetplay = $([int]$show.Contains('i'))", "ShowModemNetplay = $([int]$show.Contains('m'))",
        "ShowIPXNetplay = $([int]$show.Contains('x'))", 'NoSoundAutodetect = 1') -join "`r`n") + "`r`n")
    $config = New-DosBoxConfig $dir @('AUTOTYPE -w 7 -p 1 z right right right', 'ZSNESN.EXE')
    $box = Start-DosBox $dosbox $config
    try {
        Start-Sleep -Seconds 15
        $shot = Join-Path $ScreenshotDir "$Tag-$kind.png"
        Save-WindowImage $box $shot
        "$kind -> $shot"
    } finally {
        if (!$box.HasExited) { $box.Kill() }
        Start-Sleep 1
        Remove-Item -Recurse -Force $dir -ErrorAction SilentlyContinue
    }
}
