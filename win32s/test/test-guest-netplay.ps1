# Netplay between a Win32s-build client in a QEMU guest (Windows NT 3.1, Windows 95 or WfW 3.11 with
# TCP/IP-32) and the host's ZSNES-N client of the same release, through a host ZLinker private room.
# It runs zsnes-1.36N\test-three-player.ps1 with pad 2 in the guest: that script generates the ROM that
# records both pads on every vblank, scripts both controllers and checks both clients' save states.
#   .\win32s\test\test-guest-netplay.ps1 -Os nt31 -Release 138 -Transport UDP
# The guest reaches the host loopback at 10.0.2.2. Screenshots go to <work>\<os>\np-<release>-<transport>-*.png.
param([ValidateSet('nt31','w95','wfw','os2')][string]$Os = 'nt31',
      [ValidateSet('137','138','139')][string]$Release = '138',
      [ValidateSet('TCP','UDP')][string]$Transport = 'TCP',
      [int]$Port = 17861,
      [string]$HostClient, [string]$GuestClient,
      [string]$ServerExe = "$PSScriptRoot/../../../zlinker-rs/target/release/zlinker-private.exe",
      [switch]$DisableRollback, [string[]]$Extra = @(),
      # Encrypted netplay (1.39N): All or Data, with the server certificate checked against -CA.
      [ValidateSet('','All','Data')][string]$SecureNetplay = '', [string]$Certificate = 'C:\Users\john\work\zsnes-test\certs\cert.pem',
      [string]$Key = 'C:\Users\john\work\zsnes-test\certs\key.pem', [string]$CA = 'C:\Users\john\work\zsnes-test\certs\ca.pem',
      # Guest client: no ML-KEM hybrid groups, prefer X25519 and ChaCha20 (fast enough for an emulated 1990s CPU).
      [switch]$Classic)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/zvm.ps1"
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$short = $Release.Substring(1)
if (!$HostClient) { $HostClient = "$root/zsnes-1.${short}N/zsnes${Release}n-vc6.exe" }
if (!$GuestClient) { $GuestClient = "$root/build/win32s/$Release/ZSNES${short}W.EXE" }
$exeName = Split-Path -Leaf $GuestClient
$iniName = [IO.Path]::ChangeExtension($exeName, '.INI')
$boot = @{ nt31 = 80; w95 = 165; wfw = 60; os2 = 150 }[$Os]
# OS/2 shows its graphical boot logo before CHKDSK (after an unclean stop) and the desktop.
$settle = @{ nt31 = 20; w95 = 40; wfw = 15; os2 = 150 }[$Os]
$shots = Join-Path $script:ZT $Os
$tag = "np-$Release-$Transport$(if ($SecureNetplay) { "-$SecureNetplay" })"
New-Item -ItemType Directory -Force $shots | Out-Null
# The hooks run inside test-three-player.ps1, so they take their settings from global variables.
$global:ZG = @{ Os = $Os; Exe = $exeName; Ini = $iniName; Client = (Resolve-Path $GuestClient).Path; Boot = $boot; Shots = $shots; Tag = $tag; Here = $PSScriptRoot; Settle = $settle; Polls = 0; Secure = $SecureNetplay; CA = $CA; Classic = [bool]$Classic }

$start = {
    param($pad, $protocol, $environment, $dir, $saveDir)
    $g = $global:ZG; $Os = $g.Os; $exeName = $g.Exe; $iniName = $g.Ini; $GuestClient = $g.Client; $boot = $g.Boot; $shots = $g.Shots; $tag = $g.Tag
    . "$($g.Here)/zvm.ps1"
    $src = Join-Path $script:ZT "np-$Os"
    if (Test-Path $src) { Remove-Item -Recurse -Force $src }
    $np = New-Item -ItemType Directory (Join-Path $src 'NP')
    New-Item -ItemType Directory (Join-Path $np 'SAVES') | Out-Null
    Copy-Item -LiteralPath $GuestClient -Destination (Join-Path $np $exeName)
    Copy-Item -LiteralPath (Join-Path $dir 'sync.sfc') -Destination (Join-Path $np 'SYNC.SFC')
    Copy-Item -LiteralPath (Join-Path $dir 'input.bin') -Destination (Join-Path $np 'INPUT.BIN')
    Copy-Item -LiteralPath (Join-Path $saveDir 'sync.srm') -Destination (Join-Path $np 'SAVES\SYNC.SRM')
    if ($g.Secure) {
        # As test-three-player.ps1 sets up its own clients: forced mode, certificate check, the CA bundle.
        $mode = if ($g.Secure -eq 'All') { 1 } else { 2 }
        # Methods: X25519+ML-KEM-768, P256+ML-KEM-768, P384+ML-KEM-1024, X25519, P256, P384, AES-128-GCM,
        # AES-256-GCM, CHACHA20-POLY1305; 0 allow, 1 prefer, 2 disallow (zsnes-1.36/src/win/netcrypt.c).
        $methods = if ($g.Classic) { ' 2 2 2 1 0 0 0 0 1' } else { ' 0' * 9 }
        $custom = if ($g.Classic) { 1 } else { 0 }
        Set-Content -Encoding Ascii (Join-Path $np 'ZNET.CFG') ("ZNET1 $mode 1 $custom 1" + $methods + ' 0 0 1')
        Copy-Item $g.CA (Join-Path $np 'CACERT.PEM')
    }
    if (Test-Path -LiteralPath (Join-Path $dir 'CACERT.PEM')) { Copy-Item -LiteralPath (Join-Path $dir 'CACERT.PEM') -Destination $np }
    Set-Content -Encoding Ascii (Join-Path $np 'ZSNESW.CFG') 'SaveDirectory = D:\NP\SAVES'
    $environment['ZSNES_NETPLAY_TEST_INPUT'] = 'D:\NP\INPUT.BIN'
    $ini = @('[Win32s]', 'Trace=1', '[Environment]') + @($environment.Keys | Sort-Object | ForEach-Object { "$_=$($environment[$_])" })
    Set-Content -Encoding Ascii (Join-Path $np $iniName) $ini
    Write-Host "guest settings: $($ini -join '; ')"
    Stop-ZVm $Os
    Start-ZVm $Os -Fresh -Source $src
    # A guest boot sometimes stops at a text-mode cursor when the host is busy; boot it once more.
    try { $waited = Wait-ZDesktop $Os -Max ($boot * 3) -Settle $g.Settle }
    catch { Write-Host "guest: $_, booting again"; Stop-ZVm $Os; Start-ZVm $Os -Fresh -Source $src; $waited = Wait-ZDesktop $Os -Max ($boot * 3) -Settle $g.Settle }
    # The fixed boot time stays the minimum: WfW shows a 640x480 logo long before its desktop.
    if ($waited -lt $boot) { Start-Sleep ($boot - $waited); $waited = $boot }
    Write-Host "guest: desktop after $waited s"
    Q-Shot (Join-Path $shots "$tag-0-desktop.png")
    Invoke-ZRun $Os "d:\np\$exeName /${protocol}CCN2 P$($pad+1) d:\np 10.0.2.2"
    Write-Host "guest: started $exeName as P$($pad+1) over $protocol"
}
$poll = {
    param($pad, $saveDir)
    $g = $global:ZG; $Os = $g.Os; $shots = $g.Shots; $tag = $g.Tag
    . "$($g.Here)/zvm.ps1"
    Use-ZVm $Os
    $g.Polls++
    if ($g.Polls % 5 -eq 1) { Q-Shot (Join-Path $shots ("$tag-1-playing-{0:D2}.png" -f [math]::Min($g.Polls, 99))) }
    & $script:ZPython "$($g.Here)\fat16get.py" (Join-Path $script:ZT "$Os\xfer.img") 'NP\SAVES' 'SYNC.ZST' $saveDir | Out-Null
    $got = Join-Path $saveDir 'SYNC.ZST'
    if (Test-Path -LiteralPath $got) { Move-Item -LiteralPath $got -Destination (Join-Path $saveDir 'sync.zst') -Force }
}
$args3 = @{ ServerExe = $ServerExe; ClientExe = $HostClient; Players = 2; Transport = $Transport; Port = $Port
            GuestPads = @(1); GuestStart = $start; GuestPoll = $poll; GuestTimeout = $boot * 6 + 250; DisableRollback = $DisableRollback }
if ($SecureNetplay) { $args3.SecureNetplay = $SecureNetplay; $args3.NetplayCertificate = $Certificate; $args3.NetplayPrivateKey = $Key; $args3.NetplayCA = $CA }
try {
    & "$root/zsnes-1.36N/test-three-player.ps1" @args3
    Q-Shot (Join-Path $shots "$tag-2-done.png")
} finally {
    Start-Sleep 3
    Stop-ZVm $Os
    & $script:ZPython "$PSScriptRoot\fat16get.py" (Join-Path $script:ZT "$Os\xfer.img") 'NP' '*.LOG' (Join-Path $shots "$tag-log") | Out-Null
}
