# Two DOS clients in DOSBox-X play over IPX (DOSBox-X IPX tunnel), a dial-up
# modem link (DOSBox-X Hayes emulation on COM2; the guest dials the host) or a
# null-modem cable (DOSBox-X nullmodem on COM2, no AT commands). Both replay scripted pad input into
# a generated ROM that records the controller registers on every vblank.
# The script compares both emulators' recordings and saves screenshots.
param([ValidateSet('IPX','Modem','NullModem')][string]$Mode = 'IPX',
      [string]$ClientExe = "$PSScriptRoot/../zsnes-1.38N/zs138dos.exe",
      [string]$DosBoxExe,
      [string]$ScreenshotDir,
      [ValidateRange(1024,65000)][int]$Port = 21300)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/dosbox-common.ps1"
$dosBox = Find-DosBox $DosBoxExe
$client = Get-Item -LiteralPath $ClientExe
$root = New-Item -Type Directory (Join-Path $env:TEMP ('zsnes-dos-legacy-' + [guid]::NewGuid()))
$children = @()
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
    # LoROM with 8 KiB SRAM. Reset copies SRAM to $7e3000 and tags $7e1000.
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
function Save-Shot([Diagnostics.Process]$process, [string]$name) {
    if (!$ScreenshotDir) { return }
    New-Item -ItemType Directory -Force $ScreenshotDir | Out-Null
    Save-WindowImage $process (Join-Path $ScreenshotDir "$name.png")
}
try {
    $rom = New-PadRom
    $names = 'HOST','GUEST'
    $dirs = @()
    foreach ($pad in 0,1) {
        $dir = New-Item -Type Directory (Join-Path $root.FullName $names[$pad])
        $save = New-Item -Type Directory (Join-Path $dir 'SAVES')
        $dirs += $dir.FullName
        Copy-Item -LiteralPath $client.FullName -Destination (Join-Path $dir 'ZSNESN.EXE')
        $dpmi = Join-Path $client.DirectoryName 'CWSDPMI.EXE'
        if (Test-Path -LiteralPath $dpmi) { Copy-Item -LiteralPath $dpmi -Destination $dir.FullName }
        Set-Content -Encoding ASCII (Join-Path $dir 'zsnes.cfg') 'SaveDirectory = C:\SAVES'
        [IO.File]::WriteAllBytes((Join-Path $dir 'SYNC.SFC'), $rom)
        $sram = New-Object byte[] 8192
        for ($i=0; $i -lt $sram.Length; $i++) { $sram[$i] = ($i*17 + ($i -shr 8) + 13 + $pad) -band 255 }
        [IO.File]::WriteAllBytes((Join-Path $save 'SYNC.SRM'), $sram)
        $words = New-Object IO.MemoryStream
        $writer = New-Object IO.BinaryWriter($words)
        for ($t=0; $t -lt 115; $t++) { $writer.Write([uint16](Get-Buttons $pad $t)) }
        [IO.File]::WriteAllBytes((Join-Path $dir 'INPUT.BIN'), $words.ToArray())
        $writer.Dispose(); $words.Dispose()
    }
    $environment = @{ ZSNES_NETPLAY_TEST_INPUT = 'C:\INPUT.BIN' }
    # A fresh GUI shows a one-time reminder that waits for Z. DOSBox-X types it
    # inside the guest, so no host keyboard input is involved.
    $dismiss = 'AUTOTYPE -w 6 -p 1 z'
    if ($Mode -eq 'IPX') {
        $extra = @('[ipx]','ipx=true')
        $host_ = @("IPXNET STARTSERVER $Port", $dismiss, 'ZSNESN.EXE /ICCN2 HOST C:\')
        $guest = @("IPXNET CONNECT 127.0.0.1 $Port", $dismiss, 'ZSNESN.EXE /ICLN2 GUEST C:\SYNC.SFC')
        $hostExtra = $guestExtra = $extra
    } elseif ($Mode -eq 'NullModem') {
        # A cable between the two COM2 ports. With usedtr each side sees carrier
        # only after the other emulator raises DTR, as with a real cable.
        $hostExtra = @('[serial]','serial1=disabled',"serial2=nullmodem port:$Port usedtr:1")
        $guestExtra = @('[serial]','serial1=disabled',"serial2=nullmodem server:127.0.0.1 port:$Port usedtr:1")
        $host_ = @($dismiss, 'ZSNESN.EXE /MDCN2 HOST C:\')
        $guest = @($dismiss, 'ZSNESN.EXE /MELN2 GUEST C:\SYNC.SFC')
    } else {
        # ZSNES defaults to COM2 on IRQ 3. The guest dials a phonebook number.
        $book = Join-Path $dirs[1] 'PHONES.TXT'
        Set-Content -Encoding ASCII -LiteralPath $book "5551234 127.0.0.1:$Port"
        $hostExtra = @('[serial]','serial1=disabled',"serial2=modem listenport:$Port")
        $guestExtra = @('[serial]','serial1=disabled','serial2=modem',"phonebookfile=$book")
        $host_ = @($dismiss, 'ZSNESN.EXE /MSCN2 HOST C:\')
        $guest = @($dismiss, 'ZSNESN.EXE /MCLN2 GUEST C:\SYNC.SFC 5551234')
    }
    $hostConfig = New-DosBoxConfig $dirs[0] $host_ $environment 'AC:DE:48:88:99:B0' -Extra $hostExtra
    $guestConfig = New-DosBoxConfig $dirs[1] $guest $environment 'AC:DE:48:88:99:B1' -Extra $guestExtra
    $hostBox = Start-DosBox $dosBox $hostConfig
    $children += $hostBox
    Start-Sleep -Seconds 6
    $guestBox = Start-DosBox $dosBox $guestConfig
    $children += $guestBox
    $prefix = $Mode.ToLowerInvariant()
    Save-Shot $hostBox "$prefix-host-connect"
    # The guest's reminder closes after six seconds, then it searches or dials.
    Start-Sleep -Seconds 9
    Save-Shot $guestBox "$prefix-guest-connect"
    $deadline = (Get-Date).AddSeconds(150)
    $states = @()
    $shotGame = $false
    foreach ($dir in $dirs) {
        $file = Join-Path $dir 'SAVES/SYNC.ZST'
        do {
            if ((Get-Date) -gt $deadline -or $hostBox.HasExited -or $guestBox.HasExited) {
                Save-Shot $hostBox "$prefix-host-timeout"
                Save-Shot $guestBox "$prefix-guest-timeout"
                throw "No save state from $(Split-Path $dir -Leaf) over $Mode"
            }
            Start-Sleep -Milliseconds 500
            if (!$shotGame -and (Get-Date) -gt $deadline.AddSeconds(-140)) {
                Save-Shot $hostBox "$prefix-host-game"
                Save-Shot $guestBox "$prefix-guest-game"
                $shotGame = $true
            }
            $info = Get-Item -LiteralPath $file -ErrorAction SilentlyContinue
        } until ($info -and $info.Length -ge 266879)
        Start-Sleep -Milliseconds 500
        $states += ,[IO.File]::ReadAllBytes($file)
    }
    Save-Shot $hostBox "$prefix-host-done"
    Save-Shot $guestBox "$prefix-guest-done"
    $latin = [Text.Encoding]::GetEncoding(28591)
    $tags = $states | ForEach-Object { $latin.GetString($_).IndexOf('P3INPUT!',[StringComparison]::Ordinal) }
    if ($tags -contains -1) { throw 'The test ROM did not start on both emulators' }
    $frames = 206
    foreach ($i in 0,1) {
        $count = [BitConverter]::ToUInt16($states[$i],$tags[$i]+8)/6
        if ($count -lt $frames) { throw "Only $count vblanks recorded by $($names[$i])" }
    }
    # Both machines must see identical controllers and the same cartridge save.
    for ($f=0; $f -lt $frames; $f++) {
        for ($j=0; $j -lt 2; $j++) {
            $a = [BitConverter]::ToUInt16($states[0],$tags[0]+256+6*$f+2*$j)
            $b = [BitConverter]::ToUInt16($states[1],$tags[1]+256+6*$f+2*$j)
            if ($a -ne $b) { throw ('Desynchronized at vblank {0}, pad {1}: {2:X4} vs {3:X4}' -f $f,($j+1),$a,$b) }
        }
    }
    $sramA = $latin.GetString($states[0],$tags[0]+0x2000,8192)
    $sramB = $latin.GetString($states[1],$tags[1]+0x2000,8192)
    if ($sramA -cne $sramB) { throw 'The two emulators started with different SRAM' }
    # Each pad carries one player's script, delayed by the link latency.
    # One sample covers two vblanks, as in the legacy two-player protocol.
    $matched = @()
    foreach ($player in 0,1) {
        $found = $null
        foreach ($pad in 0,1) {
            foreach ($rate in 1,2) {
                foreach ($delay in 0..12) {
                    $ok = $true
                    $active = 0
                    for ($f=0; $f -lt $frames -and $ok; $f++) {
                        $want = Get-Buttons $player ([Math]::Floor($f/$rate)-$delay)
                        if ($want) { $active++ }
                        $ok = [BitConverter]::ToUInt16($states[0],$tags[0]+256+6*$f+2*$pad) -eq $want
                    }
                    if ($ok -and $active -gt 20 -and !$found) { $found = "pad $($pad+1), $delay-sample delay, $rate vblank(s) per sample" }
                }
            }
        }
        if (!$found) {
            $seen = foreach ($pad in 0,1) { $values = @(for ($f=0; $f -lt $frames; $f++) { '{0:X}' -f [BitConverter]::ToUInt16($states[0],$tags[0]+256+6*$f+2*$pad) }) | Select-Object -Unique; "pad $($pad+1): $($values -join ',')" }
            throw "$($names[$player])'s input script was not found on any pad ($($seen -join '; '))"
        }
        $matched += "$($names[$player]) on $found"
    }
    "Passed: DOS $Mode netplay, $frames identical vblanks on both emulators, shared SRAM, $($matched -join '; ')."
} finally {
    foreach ($process in $children) { if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() } }
    $resolved = (Resolve-Path -LiteralPath $root.FullName).Path
    if ((Split-Path $resolved -Parent) -eq (Resolve-Path $env:TEMP).Path -and
        (Split-Path $resolved -Leaf) -match '^zsnes-dos-legacy-[0-9a-f-]{36}$') {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
