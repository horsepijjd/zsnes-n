# DOS client suite for DOSBox-X. Runs internet netplay against Windows and DOS
# peers, the cartridge, save, movie and lobby features through the shared
# multiplayer harness, and the IPX, dial-up modem and null-modem links. Needs the MinGW DOSBox-X
# build (slirp networking) and the Windows clients for mixed games.
param([string]$Dir = $PSScriptRoot,
      [ValidateSet('137','138','139','both')][string]$Release = 'both',
      [string]$DosBoxExe,
      [string]$PacketDriver,
      [string]$ScreenshotDir,
      [string]$Client137 = "$PSScriptRoot/zsnes137n.exe",
      [string]$Client138 = "$PSScriptRoot/../zsnes-1.38N/zsnes138n.exe",
      [string]$ServerExe = "$PSScriptRoot/../../zlinker-rs/target/release/zlinker-private.exe",
      [string]$PublicServerExe = "$PSScriptRoot/../../zlinker-rs/target/release/zlinker-rs.exe",
      [string]$Client139 = "$PSScriptRoot/../zsnes-1.39N/zsnes139n.exe")
$ErrorActionPreference = 'Stop'
$harness = "$PSScriptRoot/../zsnes-1.36N/test-three-player.ps1"
$legacy = "$PSScriptRoot/test-dos-legacy.ps1"
$results = @()
$failed = 0
$port = 18100
function Invoke-Case([string]$name, [string]$script, [hashtable]$arguments) {
    $script:port++
    if (!$arguments.ContainsKey('Port')) { $arguments.Port = $script:port }
    if ($DosBoxExe) { $arguments.DosBoxExe = $DosBoxExe }
    if ($ScreenshotDir) {
        if ($script -eq $legacy) { $arguments.ScreenshotDir = $ScreenshotDir }
        else { $arguments.DosScreenshotDir = $ScreenshotDir; $arguments.DosScreenshotName = ($name -replace '[^A-Za-z0-9]+','-').Trim('-').ToLowerInvariant() }
    }
    $started = Get-Date
    try {
        $lines = & $script @arguments 2>&1 | ForEach-Object { "$_" } | Where-Object { $_ -match '^(Passed|Verified)' }
        $script:results += "[PASS] $name ($([int]((Get-Date)-$started).TotalSeconds) s): $($lines -join ' ')"
    } catch {
        $script:failed++
        $script:results += "[FAIL] ${name}: $($_.Exception.Message -replace '\s+',' ')"
    }
    Write-Host $script:results[-1]
}
$releases = if ($Release -eq 'both') { '137','138' } else { ,$Release }
foreach ($r in $releases) {
    $plain = Join-Path $Dir "zs${r}dos.exe"
    $cwsd = Join-Path $Dir "zs${r}cw.exe"
    $pmode = Join-Path $Dir "zs${r}pm.exe"
    $windows = switch ($r) {
        '137' { $Client137 }
        '138' { $Client138 }
        '139' { $Client139 }
    }
    $common = @{ ServerExe = $ServerExe; ClientExe = $windows; PacketDriver = $PacketDriver }
    function Case([string]$name, [hashtable]$extra) {
        $arguments = $common.Clone()
        foreach ($key in $extra.Keys) { $arguments[$key] = $extra[$key] }
        Invoke-Case "$r $name" $harness $arguments
    }
    # Transports and executables. CWSDPMI.EXE must sit next to the plain build.
    Case 'TCP Windows+DOS (CWSDSTUB)' @{ Players=2; Transport='TCP'; DosPads=@(1); DosClientExe=$cwsd }
    Case 'UDP Windows+DOS (PMODSTUB)' @{ Players=2; Transport='UDP'; DosPads=@(1); DosClientExe=$pmode }
    Case 'TCP DOS+DOS (CWSDPMI.EXE)' @{ Players=2; Transport='TCP'; DosPads=@(0,1); DosClientExe=$plain }
    Case 'Mixed 3 players, DOS first' @{ Players=3; Transport='Mixed'; DosPads=@(0,2); DosClientExe=$cwsd }
    Case 'UDP impaired link' @{ Players=2; Transport='UDP'; ImpairUdp=$true; DosPads=@(1); DosClientExe=$cwsd }
    # Cartridges, saves, macros and movies.
    Case 'ZIP ROM with headers' @{ Players=2; ZipRom=$true; DosPads=@(0,1); DosClientExe=$cwsd }
    Case 'SA-1 save RAM' @{ Players=2; Cartridge='SA1'; DosPads=@(1); DosClientExe=$cwsd }
    Case 'Super FX save RAM' @{ Players=2; Cartridge='SuperFX'; DosPads=@(1); DosClientExe=$cwsd }
    Case '8 MiB SA-1' @{ Players=2; Cartridge='SA1'; RomKiB=8192; DosPads=@(0,1); DosClientExe=$cwsd }
    Case '8 MiB ExHiROM' @{ Players=2; Mapping='ExHiROM'; RomKiB=8192; DosPads=@(1); DosClientExe=$cwsd }
    Case '6 MiB ExLoROM' @{ Players=2; Mapping='ExLoROM'; RomKiB=6144; DosPads=@(1); DosClientExe=$cwsd }
    Case 'SRAM from P2, no rollback, delay 8' @{ Players=2; SramSource='P2'; DisableRollback=$true; Latency=8; DosPads=@(1); DosClientExe=$cwsd }
    Case 'Macro and DOS movie, Windows playback' @{ Players=2; Macro=$true; RecordMovie=$true; DosPads=@(0); DosClientExe=$cwsd }
    Case 'Five players with multitap' @{ Players=5; Transport='Mixed'; DosPads=@(1,3); DosClientExe=$cwsd }
    if ($r -in '138','139') {
        $public = @{ ServerExe = $PublicServerExe; PublicRooms = $true }
        if ($r -eq '139') {
            Case 'Public ZIP-ROM room, two DOS players' (@{ Players=2; Transport='Mixed'; ZipRom=$true; RecordMovie=$true; DosPads=@(0,1); DosClientExe=$cwsd } + $public)
        }
        Case 'Public room, individual delay' (@{ Players=3; Transport='Mixed'; IndividualDelay=$true; DosPads=@(0,2); DosClientExe=$cwsd } + $public)
        Case 'Public room ROM transfer to DOS' (@{ Players=2; TransferRom=$true; DosPads=@(1); DosClientExe=$cwsd } + $public)
        Case 'Public room ROM transfer from DOS' (@{ Players=2; TransferRom=$true; DosPads=@(0); DosClientExe=$cwsd } + $public)
        Case 'Public chat room, one DOS player' (@{ Players=1; ChatMode=$true; DosPads=@(0); DosClientExe=$cwsd } + $public)
    }
    Invoke-Case "$r IPX (CWSDSTUB)" $legacy @{ Mode='IPX'; ClientExe=$cwsd }
    Invoke-Case "$r modem dial-up (PMODSTUB)" $legacy @{ Mode='Modem'; ClientExe=$pmode }
    Invoke-Case "$r null modem (CWSDPMI.EXE)" $legacy @{ Mode='NullModem'; ClientExe=$plain }
}
""
$results
if ($failed) { throw "$failed DOS case(s) failed" }
