# Clicks through the DOS Internet window's network settings in DOSBox-X and
# prints the zsnes.cfg Net keys and WATTCP.CFG it leaves. This moves the real
# mouse and types keys, so leave the desktop alone while it runs.
param([string]$Exe = "$PSScriptRoot/../zsnes-1.38N/zs138cw.exe", [string]$ScreenshotDir = "$PSScriptRoot/../screenshots/dos",
      [string]$DosBoxExe, [string]$PacketDriver,
      [ValidateSet('NoFile','WattFile','Dhcp','DhcpCfg')][string]$Case = 'NoFile')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/dosbox-common.ps1"
. "$PSScriptRoot/dosbox-click.ps1"
$shots = $ScreenshotDir; New-Item -Type Directory -Force $shots | Out-Null
$dir = Join-Path $env:TEMP ('zsnes-dos-netui-' + [guid]::NewGuid())
New-Item -Type Directory $dir | Out-Null
Copy-Item $Exe (Join-Path $dir 'ZSNESN.EXE')
$dpmi = Join-Path (Split-Path $Exe) 'CWSDPMI.EXE'
if (Test-Path -LiteralPath $dpmi) { Copy-Item -LiteralPath $dpmi $dir }
Set-Content -Encoding ASCII (Join-Path $dir 'zsnes.cfg') (@('SaveDirectory = C:\') + $(if ($Case -eq 'DhcpCfg') {'NetMode = DHCP'}))
$net = $Case -ne 'NoFile'
$config = New-DosBoxConfig $dir @('AUTOTYPE -w 6 -p 1 z', 'ZSNESN.EXE') -Network:$net -PacketDriver $PacketDriver
if ($net) {
    # Values that differ from slirp's, so the boxes show the file was read.
    Set-Content -Encoding ASCII (Join-Path $dir 'WATTCP.CFG') @('my_ip = 10.0.2.40', 'netmask = 255.255.255.0', 'gateway = 10.0.2.2', 'nameserver = 10.0.2.3')
}
$box = Start-DosBox (Find-DosBox $DosBoxExe) $config
function Shot([string]$name) { Save-WindowImage $box (Join-Path $shots "$name.png") }
function Field([int]$y, [string]$text) {
    & $click 340 $y
    Send-GuestText $box ("`b" * 16 + $text)
}
try {
    Start-Sleep -Seconds 12
    $click = New-GuestClicker $box
    & $click 392 30
    & $click 395 58
    Start-Sleep -Seconds $(if ($Case -eq 'DhcpCfg') {15} else {1})
    $tag = @{NoFile='nofile';WattFile='wattcp';Dhcp='dhcp';DhcpCfg='dhcpcfg'}[$Case]
    Shot "netui-$tag-1-default"
    if ($Case -like 'Dhcp*') {
        if ($Case -eq 'Dhcp') { & $click 296 298 }
        & $click 194 407
        $w=[Diagnostics.Stopwatch]::StartNew(); while ($w.Elapsed.TotalSeconds -lt 60 -and !(Select-String -Quiet -Pattern '^NetIP' -LiteralPath (Join-Path $dir 'zsnes.cfg'))) { Start-Sleep 1 }
        "APPLY finished after $([int]$w.Elapsed.TotalSeconds) s"; Start-Sleep 1
        Shot "netui-$tag-2-applied"
    } elseif ($net) {
        Field 320 '10.0.2.77'
        Shot "netui-$tag-2-edited"
        & $click 366 407
        Start-Sleep -Seconds 1
        Shot "netui-$tag-3-saved"
        & $click 194 407
        Start-Sleep -Seconds 1
        Shot "netui-$tag-4-applied"
    } else {
        & $click 380 298
        Field 320 '10.0.2.99'
        Field 340 '255.255.255.0'
        Field 360 '10.0.2.2'
        Field 380 '10.0.2.3'
        Shot "netui-$tag-2-static"
        & $click 194 407
        Start-Sleep -Seconds 1
        Shot "netui-$tag-3-applied"
        & $click 366 407
        Start-Sleep -Seconds 1
        Shot "netui-$tag-4-saved"
    }
    "--- zsnes.cfg Net keys"
    Get-Content (Join-Path $dir 'zsnes.cfg') | Select-String '^Net'
    "--- WATTCP.CFG"
    if (Test-Path (Join-Path $dir 'WATTCP.CFG')) { Get-Content (Join-Path $dir 'WATTCP.CFG') } else { '(none)' }
} finally {
    if (!$box.HasExited) { $box.Kill() }
    Write-Host "DOSBox-X test files are in $dir"
}
