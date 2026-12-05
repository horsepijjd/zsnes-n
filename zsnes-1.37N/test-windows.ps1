# Run on an interactive desktop in an x86 MSVC developer shell with Python 3.
param(
    [ValidateSet('137','138','Both')][string]$Release = 'Both',
    [string]$Client137 = "$PSScriptRoot/zsnes137n.exe",
    [string]$Client138 = "$PSScriptRoot/../zsnes-1.38N/zsnes138n.exe",
    [string]$Python = 'python',
    [ValidateRange(1,65530)][int]$Port = 17845,
    [string]$ScreenshotDir
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot/..").Path
$zlinker = if ($env:ZLINKER_RS_DIR) { $env:ZLINKER_RS_DIR } elseif (Test-Path "$repo/zlinker-rs") { "$repo/zlinker-rs" } else { "$repo/../zlinker-rs" }
$directory = if ($env:ZBATTLE_II_DIR) { $env:ZBATTLE_II_DIR } elseif (Test-Path "$repo/zbattle-ii") { "$repo/zbattle-ii" } else { "$repo/../ZBattle-II" }
$zlinker = (Resolve-Path -LiteralPath $zlinker).Path
$directory = (Resolve-Path -LiteralPath $directory).Path
$env:ZLINKER_RS_DIR = $zlinker
$env:ZSNES_N_DIR = $repo
$legacy = Join-Path $repo 'zsnes-1.36N'
$manifest = Join-Path $zlinker 'Cargo.toml'
$buildDir = Join-Path $zlinker 'target/windows-regression'
$privateServer = Join-Path $buildDir 'release/zlinker-private.exe'
$publicServer = Join-Path $buildDir 'release/zlinker-rs.exe'
$directoryManifest = Join-Path $directory 'Cargo.toml'
$directoryBuild = Join-Path $directory 'target/windows-regression'
$directoryServer = Join-Path $directoryBuild 'release/zbattle-ii.exe'
$pythonPath = (Get-Command $Python -CommandType Application).Source
$consoleScreenshots = @{}
$selectorScreenshots = $directoryScreenshots = @()
if ($ScreenshotDir) {
    $consoleScreenshots = @{ ScreenshotDir = Join-Path $ScreenshotDir 'console' }
    $selectorScreenshots = @('--screenshots', (Join-Path $ScreenshotDir 'selector'))
    $directoryScreenshots = @('--screenshots', (Join-Path $ScreenshotDir 'directory-and-p2p'))
}

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program $($Arguments -join ' ') exited with $LASTEXITCODE" }
}

Invoke-Checked cargo @('test','--manifest-path',$manifest,'--target-dir',$buildDir,'--locked')
Invoke-Checked cargo @('build','--manifest-path',$manifest,'--target-dir',$buildDir,'--locked','--release')
if ($Release -ne '137') {
    Invoke-Checked cargo @('build','--manifest-path',$directoryManifest,'--target-dir',$directoryBuild,'--locked','--release')
}
& "$PSScriptRoot/test-native.ps1" -Python $pythonPath

$versions = if ($Release -eq 'Both') { '137','138' } else { $Release }
foreach ($version in $versions) {
    $client = if ($version -eq '137') { $Client137 } else { $Client138 }
    $client = (Resolve-Path -LiteralPath $client).Path
    "Testing ZSNES 1.$($version.Substring(1))N at $client"

    & "$PSScriptRoot/test-gui-video.ps1" -ClientExe $client -Check138Sound:($version -eq '138')
    foreach ($overscan in $false,$true) {
        & "$PSScriptRoot/test-window.ps1" -ClientExe $client -Overscan:$overscan
        & "$PSScriptRoot/test-window.ps1" -ClientExe $client -Integer -Overscan:$overscan
    }
    & "$PSScriptRoot/test-window.ps1" -ClientExe $client -Modes 3,5 -Interpolation
    foreach ($filter in '2xSaI','SuperEagle','Super2xSaI') {
        & "$PSScriptRoot/test-window.ps1" -ClientExe $client -Modes 5 -Filter $filter -Overscan
    }

    foreach ($transport in 'TCP','UDP') {
        & "$legacy/test-netplay.ps1" -ClientExe $client -Version $version -Transport $transport -Port $Port -ServerExe $privateServer
    }
    foreach ($mapping in 'ExLoROM','ExHiROM') {
        & "$legacy/test-three-player.ps1" -ClientExe $client -Players 2 -Mapping $mapping -ZipRom -CheckVideo -Port ($Port+1) -ServerExe $privateServer
    }
    & "$legacy/test-three-player.ps1" -ClientExe $client -Players 2 -Mapping ExLoROM -RomKiB 4128 -ZipRom -CheckVideo -Port ($Port+1) -ServerExe $privateServer
    & "$legacy/test-three-player.ps1" -ClientExe $client -Players 2 -Mapping ExHiROM -RomKiB 6144 -ZipRom -CheckVideo -Port ($Port+1) -ServerExe $privateServer
    foreach ($size in 4096,6144,8192) {
        & "$legacy/test-three-player.ps1" -ClientExe $client -Players 2 -Cartridge SA1 -RomKiB $size -ZipRom -CheckVideo -Port ($Port+1) -ServerExe $privateServer
    }

    if ($version -eq '137') {
        & "$zlinker/test-gui.ps1" -Version 137 -Port ($Port+2) -ServerExe $privateServer @consoleScreenshots
        & "$legacy/test-three-player.ps1" -ClientExe $client -Players 5 -Transport UDP -Macro -RecordMovie -ZipRom -CheckVideo -ImpairUdp -Port ($Port+3) -ServerExe $privateServer
        & "$legacy/test-three-player.ps1" -ClientExe $client -Players 3 -Transport Mixed -Cartridge SuperFX -DisableRollback -Latency 8 -SramSource None -Port ($Port+4) -ServerExe $privateServer
    } else {
        & "$zlinker/test-gui.ps1" -Version 138 -PublicRooms -Port ($Port+2) -ServerExe $publicServer @consoleScreenshots
        Invoke-Checked $pythonPath @('-B',"$zlinker/test-directory.py",'--server',$publicServer,'--directory',$directoryServer)
        Invoke-Checked $pythonPath @('-B',"$zlinker/test-messages.py",'--server',$publicServer)
        Invoke-Checked $pythonPath @('-B',"$zlinker/test-public.py",'--server',$publicServer,'--client',$client)
        Invoke-Checked $pythonPath (@('-B',"$zlinker/test-selector.py",$client,'--server',$publicServer) + $selectorScreenshots)
        Invoke-Checked $pythonPath (@('-B',"$directory/test-windows.py",$client,'--server',$publicServer,'--directory',$directoryServer) + $directoryScreenshots)
        & "$legacy/test-three-player.ps1" -ClientExe $client -PublicRooms -Players 1 -ChatMode -Port ($Port+3) -ServerExe $publicServer
        & "$legacy/test-three-player.ps1" -ClientExe $client -PublicRooms -Players 3 -Transport Mixed -TransferRom -ZipRom -CheckVideo -Port ($Port+4) -ServerExe $publicServer
        & "$legacy/test-three-player.ps1" -ClientExe $client -PublicRooms -IndividualDelay -Players 5 -Transport Mixed -ImpairUdp -Cartridge SA1 -SramSource P2 -Macro -ZipRom -RecordMovie -CheckVideo -Port ($Port+5) -ServerExe $publicServer
    }
}
"Windows regression suite passed for $($versions -join ', ')."
