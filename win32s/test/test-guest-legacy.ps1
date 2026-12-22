# Null-modem or IPX netplay between two Win32s-build clients in two QEMU guests, as
# zsnes-1.37N/test-dos-legacy.ps1 does for the DOS port in DOSBox-X:
#   NullModem: COM1 of the first guest is linked to COM1 of the second (QEMU -serial tcp).
#   IPX:       both guests' NE2000 cards share one Ethernet segment (QEMU -netdev socket,mcast);
#              both guests need an IPX protocol for Winsock (NWLink on NT, IPX/SPX on Windows 95).
# Both replay scripted pad input into a ROM that records the controllers on every vblank; the
# script compares the two save states. Screenshots: <work>\<os>\legacy-<mode>-*.png
#   .\win32s\test\test-guest-legacy.ps1 -Mode NullModem -First nt31 -Second w95 -Release 138
param([ValidateSet('NullModem','IPX')][string]$Mode = 'NullModem',
      [ValidateSet('nt31','w95','wfw')][string]$First = 'nt31',
      [ValidateSet('nt31','w95','wfw')][string]$Second = 'w95',
      [ValidateSet('137','138','139')][string]$Release = '138',
      [int]$Port = 4611, [int]$Timeout = 400,
      [string]$FirstDisk, [string]$SecondDisk)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/zvm.ps1"
if ($First -eq $Second) { throw 'Use two different guests (each has its own disk copy and QMP port)' }
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$short = $Release.Substring(1)
$exe = "$root/build/win32s/$Release/ZSNES${short}W.EXE"
$exeName = Split-Path -Leaf $exe
$boot = @{ nt31 = 80; w95 = 190; wfw = 60 }
function Get-Buttons([int]$pad,[int]$tick) {
    $buttons = 0
    if ($tick -ge 10 -and $tick -lt 70) {
        $period = @(5,7)[$pad]
        if ((($tick-10) % $period) -lt 3) { $buttons = @(0x8000,0x4000)[$pad] }
        if ($tick -ge 30 -and $tick -lt 45) { $buttons = $buttons -bor @(0x0100,0x0200)[$pad] }
        if ($tick -eq 61) { $buttons = $buttons -bor @(0x0010,0x0020)[$pad] }
    }
    return $buttons
}
function New-PadRom {
    # The ROM of test-dos-legacy.ps1: reset copies SRAM to $7e3000 and tags $7e1000 'P3INPUT!';
    # NMI stores P1, P2 and P3 at $7e1100 + six bytes per vblank.
    $rom = New-Object byte[] 32768
    for ($i=0; $i -lt 512; $i++) { $rom[$i]=0xea }
    [byte[]]$reset=@(0x18,0xfb,0xc2,0x30,0xa2,0xff,0x1f,0x9a)
    $tag='P3INPUT!'
    for ($i=0; $i -lt 8; $i+=2) { $reset+=@(0xa9,[byte]$tag[$i],[byte]$tag[$i+1],0x8d,$i,0x10) }
    $reset+=@(0xe2,0x20,0xa9,0x80,0x8d,0,0x21,0x9c,0x21,0x21,
              0xa9,31,0x8d,0x22,0x21,0x9c,0x22,0x21,0xa9,15,0x8d,0,0x21,0xc2,0x20)
    $reset+=@(0x9c,8,0x10,0xe2,0x20,0xa9,0x81,0x8d,0,0x42,
              0xc2,0x30,0xa2,0,0,0xbf,0,0,0x70,0x9f,0,0x30,0x7e,
              0xe8,0xe8,0xe0,0,0x20,0xd0,0xf1,0x80,0xfe)
    $reset.CopyTo($rom,0)
    [byte[]]$nmi=@(0xc2,0x30,0x48,0xda,0xad,0x10,0x42,0xae,8,0x10,0xe0,0,6,0xb0,27,
                    0xad,0x18,0x42,0x9d,0,0x11,0xad,0x1a,0x42,0x9d,2,0x11,
                    0xad,0x1e,0x42,0x9d,4,0x11,0xe8,0xe8,0xe8,0xe8,0xe8,0xe8,0x8e,8,0x10,0xfa,0x68,0x40)
    $nmi.CopyTo($rom,0x100)
    [Text.Encoding]::ASCII.GetBytes('ZLINKER PAD TEST     ').CopyTo($rom,0x7fc0)
    $rom[0x7fd5]=0x20; $rom[0x7fd6]=2; $rom[0x7fd7]=5; $rom[0x7fd8]=3; $rom[0x7fd9]=1
    $rom[0x7fdc]=255; $rom[0x7fdd]=255
    $rom[0x7fea]=0; $rom[0x7feb]=0x81; $rom[0x7ffd]=0x80
    return ,$rom
}
$rom = New-PadRom
$guests = @($First, $Second)
$names = 'HOST','GUEST'
$tag = "legacy-$($Mode.ToLower())-$Release"
foreach ($os in $guests) { foreach ($d in "$tag-saves", "$tag-log") { $x = Join-Path $script:ZT "$os\$d"; if (Test-Path $x) { Remove-Item -Recurse -Force $x } } }
foreach ($pad in 0,1) {
    $os = $guests[$pad]
    $src = Join-Path $script:ZT "lg-$os"
    if (Test-Path $src) { Remove-Item -Recurse -Force $src }
    $np = New-Item -ItemType Directory (Join-Path $src 'NP')
    $save = New-Item -ItemType Directory (Join-Path $np 'SAVES')
    Copy-Item $exe (Join-Path $np $exeName)
    [IO.File]::WriteAllBytes((Join-Path $np 'SYNC.SFC'), $rom)
    $sram = New-Object byte[] 8192
    for ($i=0; $i -lt $sram.Length; $i++) { $sram[$i] = ($i*17 + ($i -shr 8) + 13 + $pad) -band 255 }
    [IO.File]::WriteAllBytes((Join-Path $save 'SYNC.SRM'), $sram)
    $words = New-Object IO.MemoryStream; $writer = New-Object IO.BinaryWriter($words)
    for ($t=0; $t -lt 115; $t++) { $writer.Write([uint16](Get-Buttons $pad $t)) }
    [IO.File]::WriteAllBytes((Join-Path $np 'INPUT.BIN'), $words.ToArray()); $writer.Dispose()
    # COM1 at the highest common rate of QEMU's emulated UART; DOS's default is COM2.
    Set-Content -Encoding Ascii (Join-Path $np 'ZSNESW.CFG') @('SaveDirectory = D:\NP\SAVES')
    Set-Content -Encoding Ascii (Join-Path $np ([IO.Path]::ChangeExtension($exeName, '.INI'))) @('[Win32s]', 'Trace=1', 'ComPort=1', '[Environment]', 'ZSNES_NETPLAY_TEST_INPUT=D:\NP\INPUT.BIN')
}
if ($Mode -eq 'NullModem') {
    $extra = @(@('-serial', "tcp:127.0.0.1:${Port},server,nowait"), @('-serial', "tcp:127.0.0.1:${Port}"))
    $net = @('', '')
    $cmd = @("d:\np\$exeName /MDCN2 HOST d:\np\", "d:\np\$exeName /MELN2 GUEST d:\np\SYNC.SFC")
} else {
    $extra = @(@(), @())
    $net = @("socket,id=n0,mcast=230.0.0.1:$Port", "socket,id=n0,mcast=230.0.0.1:$Port")
    $cmd = @("d:\np\$exeName /ICCN2 HOST d:\np\", "d:\np\$exeName /ICLN2 GUEST d:\np\SYNC.SFC")
}
$deadline = $null
try {
    foreach ($pad in 0,1) {
        $os = $guests[$pad]
        Stop-ZVm $os
        $disk = if ($pad -eq 0) { $FirstDisk } else { $SecondDisk }
        if ($disk) { Copy-Item $disk (Join-Path $script:ZT "$os\disk.img") -Force; Start-ZVm $os -Source (Join-Path $script:ZT "lg-$os") -Extra $extra[$pad] -Net $net[$pad] }
        else { Start-ZVm $os -Fresh -Source (Join-Path $script:ZT "lg-$os") -Extra $extra[$pad] -Net $net[$pad] }
    }
    Start-Sleep ([math]::Max($boot[$First], $boot[$Second]))
    # The ZSNES one-time reminder (press Z) appears with the GUI; ZSNESW.CFG/ZGUICFGW.DAT start fresh,
    # so dismiss it in both guests a few seconds after the start.
    foreach ($pad in 0,1) { Use-ZVm $guests[$pad]; Q-Shot (Join-Path $script:ZT "$($guests[$pad])\$tag-0-desktop.png"); Invoke-ZRun $guests[$pad] $cmd[$pad]; Start-Sleep 3 }
    Start-Sleep 25
    foreach ($pad in 0,1) { Use-ZVm $guests[$pad]; Q-Shot (Join-Path $script:ZT "$($guests[$pad])\$tag-1-start.png"); Qmp 'sendkey z' | Out-Null }
    $deadline = (Get-Date).AddSeconds($Timeout)
    $states = @($null, $null)
    $shots = 0
    while ((Get-Date) -lt $deadline -and ($states[0] -eq $null -or $states[1] -eq $null)) {
        Start-Sleep 5
        foreach ($pad in 0,1) {
            $os = $guests[$pad]
            # Repeat the Z for the reminder while the guests may still be starting.
            if ($shots -lt 12 -and $shots % 2 -eq 0) { Use-ZVm $os; Qmp 'sendkey z 300' | Out-Null }
            if ($shots % 4 -eq 0) { Use-ZVm $os; Q-Shot (Join-Path $script:ZT ("$os\$tag-2-run-{0:D2}.png" -f $shots)) }
            if ($states[$pad] -ne $null) { continue }
            $out = Join-Path $script:ZT "$os\$tag-saves"
            & $script:ZPython "$PSScriptRoot\fat16get.py" (Join-Path $script:ZT "$os\xfer.img") 'NP\SAVES' 'SYNC.ZST' $out | Out-Null
            $f = Join-Path $out 'SYNC.ZST'
            if ((Test-Path $f) -and (Get-Item $f).Length -ge 266879) { Start-Sleep 3; & $script:ZPython "$PSScriptRoot\fat16get.py" (Join-Path $script:ZT "$os\xfer.img") 'NP\SAVES' 'SYNC.ZST' $out | Out-Null; $states[$pad] = [IO.File]::ReadAllBytes($f) }
        }
        $shots++
    }
    foreach ($pad in 0,1) { Use-ZVm $guests[$pad]; Q-Shot (Join-Path $script:ZT "$($guests[$pad])\$tag-3-end.png") }
    if ($states[0] -eq $null -or $states[1] -eq $null) { throw "No save state from $(if ($states[0] -eq $null) { $First } else { $Second }) over $Mode" }
    $latin = [Text.Encoding]::GetEncoding(28591)
    $tags = $states | ForEach-Object { $latin.GetString($_).IndexOf('P3INPUT!', [StringComparison]::Ordinal) }
    if ($tags -contains -1) { throw 'The test ROM did not start on both emulators' }
    $frames = 206
    foreach ($i in 0,1) { $count = [BitConverter]::ToUInt16($states[$i], $tags[$i]+8)/6; if ($count -lt $frames) { throw "Only $count vblanks recorded by $($names[$i])" } }
    for ($f=0; $f -lt $frames; $f++) { for ($j=0; $j -lt 2; $j++) {
        $a = [BitConverter]::ToUInt16($states[0], $tags[0]+256+6*$f+2*$j); $b = [BitConverter]::ToUInt16($states[1], $tags[1]+256+6*$f+2*$j)
        if ($a -ne $b) { throw ('Desynchronized at vblank {0}, pad {1}: {2:X4} vs {3:X4}' -f $f,($j+1),$a,$b) } } }
    $matched = @()
    foreach ($player in 0,1) {
        $found = $null
        foreach ($pad in 0,1) { foreach ($rate in 1,2) { foreach ($delay in 0..12) {
            $ok = $true; $active = 0
            for ($f=0; $f -lt $frames -and $ok; $f++) { $want = Get-Buttons $player ([Math]::Floor($f/$rate)-$delay); if ($want) { $active++ }; $ok = [BitConverter]::ToUInt16($states[0], $tags[0]+256+6*$f+2*$pad) -eq $want }
            if ($ok -and $active -gt 20 -and !$found) { $found = "pad $($pad+1), $delay-sample delay, $rate vblank(s) per sample" } } } }
        if (!$found) { throw "$($names[$player])'s input script was not found on any pad" }
        $matched += "$($names[$player]) ($($guests[$player])) on $found"
    }
    "Passed: $Mode netplay $First <-> $Second, release $Release, $frames identical vblanks, $($matched -join '; ')."
} finally {
    Start-Sleep 3
    foreach ($os in $guests) { Stop-ZVm $os; & $script:ZPython "$PSScriptRoot\fat16get.py" (Join-Path $script:ZT "$os\xfer.img") 'NP' '*.LOG' (Join-Path $script:ZT "$os\$tag-log") | Out-Null }
}
