# Each client drives a separate controller through the normal keyboard mapping.
param([string]$ServerExe = "$PSScriptRoot/../zlinker-rs/zlinker-private.exe",
      [ValidateSet('TCP','UDP','Mixed')] [string]$Transport = 'TCP',
      [ValidateRange(1,19)] [int]$Latency = 3,
      [ValidateRange(1,65535)] [int]$Port = 17845,
      [switch]$Monitor, [switch]$DisableRollback,
      [ValidateSet('P1','P2','None')][string]$SramSource = 'P1',
      [ValidateSet('Normal','ExLoROM','ExHiROM')][string]$Mapping='Normal',
      [ValidateSet(4096,4128,4160,5120,6144,8192)][int]$RomKiB=8192,
      [switch]$TransferRom, [switch]$PublicRooms, [switch]$IndividualDelay,
      [switch]$ImpairUdp, [switch]$ChatMode,
      [ValidateRange(1,5)][int]$Players = 3,
      [string]$ClientExe = "$PSScriptRoot/zsnes136n.exe",
      [switch]$ZipRom, [switch]$RecordMovie, [switch]$CheckVideo, [switch]$Macro,
      [ValidateSet('Standard','SA1','SuperFX')][string]$Cartridge = 'Standard',
      [ValidateSet('All','Data')][string]$SecureNetplay,
      [string]$NetplayCertificate, [string]$NetplayPrivateKey, [string]$NetplayCA,
      # Pads (0-based) that run the DOS client in DOSBox-X instead of $ClientExe.
      [int[]]$DosPads = @(), [string]$DosClientExe, [string]$DosBoxExe, [string]$PacketDriver,
      # Saves DOSBox-X window captures of DOS pads after joining and after the run.
      [string]$DosScreenshotDir, [string]$DosScreenshotName = 'dos',
      # Pads (0-based) that run an i386 SDL client in WSL. The ZLinker server then
      # runs in WSL too, because WSL cannot open connections to Windows.
      [int[]]$LinuxPads = @(), [string]$LinuxClientExe,
      [string]$LinuxServerExe = "$PSScriptRoot/../zlinker-rs/target/debug/zlinker-private",
      # Pads (0-based) played by a client inside a virtual machine (win32s/test). $GuestStart gets the pad,
      # the protocol letter, the ZSNES_NETPLAY_TEST_* settings, the pad's host directory (sync.sfc, input.bin)
      # and its save directory (sync.srm), and starts the guest client. $GuestPoll gets the pad and the save
      # directory and copies the guest's sync.zst there when it exists.
      [int[]]$GuestPads = @(), [scriptblock]$GuestStart, [scriptblock]$GuestPoll, [int]$GuestTimeout = 240)
$ErrorActionPreference = 'Stop'
if ($DosPads.Count) {
    if (!$DosClientExe) { throw '-DosPads needs -DosClientExe' }
    if ($CheckVideo) { throw '-CheckVideo reads the Windows surface and cannot check DOS pads' }
    if (@($DosPads | Where-Object { $_ -lt 0 -or $_ -ge $Players }).Count) { throw '-DosPads must name pads below -Players' }
    . "$PSScriptRoot/../zsnes-1.37N/dosbox-common.ps1"
    $dosBox = Find-DosBox $DosBoxExe
    $dosClient = Get-Item -LiteralPath $DosClientExe
}
$serverHost = '127.0.0.1'
$dosServerHost = '10.0.2.2'
if ($LinuxPads.Count) {
    if (!$LinuxClientExe) { throw '-LinuxPads needs -LinuxClientExe' }
    if ($CheckVideo -or $ImpairUdp) { throw '-CheckVideo and -ImpairUdp run only on Windows pads' }
    if (@($LinuxPads | Where-Object { $_ -lt 0 -or $_ -ge $Players -or $DosPads -contains $_ }).Count) { throw '-LinuxPads must name other pads below -Players' }
    function ConvertTo-WslPath([string]$path) { (wsl.exe wslpath -a ($path -replace '\\','/')).Trim() }
    $linuxClient = ConvertTo-WslPath (Resolve-Path -LiteralPath $LinuxClientExe).Path
    $wslServer = ConvertTo-WslPath (Resolve-Path -LiteralPath $LinuxServerExe).Path
    $serverHost = (wsl.exe -e sh -c "ip -4 -o addr show eth0 | sed 's/.*inet \([0-9.]*\).*/\1/'").Trim()
    $dosServerHost = $serverHost
    $guiAck = Join-Path $PSScriptRoot '../zsnes-1.37N/tests/gui-acknowledged.dat'
}
$manualStart = $PublicRooms -and !$ChatMode
$largeSA1 = $Cartridge -eq 'SA1' -and $PSBoundParameters.ContainsKey('RomKiB')
$roomInfo = @()
if ($ImpairUdp -and $Transport -eq 'TCP') { throw '-ImpairUdp needs UDP or Mixed transport' }
if (($TransferRom -or $SramSource -eq 'P2') -and $Players -lt 2) { throw 'This save or ROM scenario needs at least two players' }
if ($SecureNetplay) {
    if ($LinuxPads.Count -or $DosPads.Count) { throw '-SecureNetplay uses Windows clients' }
    if (!$NetplayCertificate -or !$NetplayPrivateKey -or !$NetplayCA) {
        throw '-SecureNetplay needs the server certificate, private key, and client CA bundle'
    }
    $NetplayCertificate = (Resolve-Path -LiteralPath $NetplayCertificate).Path
    $NetplayPrivateKey = (Resolve-Path -LiteralPath $NetplayPrivateKey).Path
    $NetplayCA = (Resolve-Path -LiteralPath $NetplayCA).Path
}
$root = New-Item -Type Directory (Join-Path $env:TEMP ("zlinker-input-" + [guid]::NewGuid()))
$children = @()
$relays = @()
function Send-Operator([string]$command) {
    $server.StandardInput.WriteLine("say $command")
    $server.StandardInput.Flush()
}
function Wait-Room([string[]]$expected) {
    $deadline = (Get-Date).AddSeconds(20)
    do {
        Send-Operator '/GAMEINFO 0'
        Send-Operator '/MYIP'
        $script:roomInfo = @()
        do {
            $read = $server.StandardOutput.ReadLineAsync()
            if (!$read.Wait(3000) -or $null -eq $read.Result) { throw "No reply from public server on port $Port" }
            $line = $read.Result
            $endOfReply = $line.StartsWith('op-chat SERVER LISTENER ')
            if (!$endOfReply -and $line.StartsWith('op-chat ')) { $script:roomInfo += $line.Substring(8) }
        } until ($endOfReply)
        if (@($expected | Where-Object { $_ -notin $script:roomInfo }).Count -eq 0) { return }
        Start-Sleep -Milliseconds 50
    } while ((Get-Date) -lt $deadline)
    throw "Room did not report $($expected -join ', '). Last reply was $($roomInfo -join ', ')."
}
function Get-Buttons([int]$pad,[int]$tick) {
    # Distinct buttons per pad. Include taps, overlapping holds and releases.
    $buttons = 0
    if ($tick -ge 10 -and $tick -lt 70) {
        $period = @(5,7,11,13,17)[$pad]
        if ((($tick-10) % $period) -lt 3) { $buttons = @(0x8000,0x4000,0x0080,0x1000,0x2000)[$pad] }
        if ($tick -ge 30 -and $tick -lt 45) { $buttons = $buttons -bor @(0x0100,0x0200,0x0800,0x0400,0x0010)[$pad] }
        if ($tick -eq 61) { $buttons = $buttons -bor @(0x0010,0x0020,0x0040,0x0080,0x8000)[$pad] }
    }
    if ($Macro -and $pad -eq 0 -and $tick -eq 81) { return 0x1000 }
    return $buttons
}
function Get-ExpectedButtons([int]$pad,[int]$tick) {
    if ($Macro -and $pad -eq 0 -and $tick -ge 81 -and $tick -le 83) { return 0x0040 }
    return Get-Buttons $pad $tick
}
function New-TestRom {
    $rom = New-Object byte[] 32768
    for ($i=0; $i -lt 512; $i++) { $rom[$i]=0xea }
    # Native mode, 16-bit A/X, stack at $1fff. Put "P3INPUT!" at $7e1000.
    [byte[]]$reset=@(0x18,0xfb,0xc2,0x30,0xa2,0xff,0x1f,0x9a)
    for ($i=0; $i -lt 8; $i+=2) {
        $tag='P3INPUT!'
        $reset+=@(0xa9,[byte]$tag[$i],[byte]$tag[$i+1],0x8d,$i,0x10)
    }
    # Enable NMI and auto joypad read, then copy 8 KiB of cartridge SRAM
    # from $70:0000 to $7e:3000 for inspection in the client's save state.
    # Bright red backdrop on all visible lines for the surface readback.
    $reset+=@(0xe2,0x20,0xa9,0x80,0x8d,0,0x21,0x9c,0x21,0x21,
              0xa9,31,0x8d,0x22,0x21,0x9c,0x22,0x21,0xa9,15,0x8d,0,0x21,0xc2,0x20)
    $reset+=@(0x9c,8,0x10,0xe2,0x20,0xa9,0x81,0x8d,0,0x42,
              0xc2,0x30,0xa2,0,0,0xbf,0,0,0x70,0x9f,0,0x30,0x7e,
              0xe8,0xe8,0xe0,0,0x20,0xd0,0xf1,0x80,0xfe)
    $reset.CopyTo($rom,0)
    # NMI: record P1, P2, and multitap P3 at $1100+cursor, one row per vblank.
    [byte[]]$nmi=@(0xc2,0x30,0x48,0xda,0xad,0x10,0x42,0xae,8,0x10,0xe0,0,6,0xb0,27,
                    0xad,0x18,0x42,0x9d,0,0x11,0xad,0x1a,0x42,0x9d,2,0x11,
                    0xad,0x1e,0x42,0x9d,4,0x11,0xe8,0xe8,0xe8,0xe8,0xe8,0xe8,0x8e,8,0x10,0xfa,0x68,0x40)
    if ($Players -gt 3) {
        # Read the three auto-read registers before selecting the other pair.
        # Strobe the multitap and shift both serial bits into 16-bit WRAM words.
        [byte[]]$body = @(0xad,0x18,0x42,0x9d,0,0x11,0xad,0x1a,0x42,0x9d,2,0x11,
                          0xad,0x1e,0x42,0x9d,4,0x11,0xe2,0x20,0x9c,1,0x42,
                          0xa9,1,0x8d,0x16,0x40,0x9c,0x16,0x40,0xa0,16,0)
        # 8-bit A reads $4017 exactly once. 16-bit ROL shifts the previous carry.
        [byte[]]$shift = @(0xad,0x17,0x40,0x4a,0xc2,0x20,0x3e,6,0x11,
                           0xe2,0x20,0x4a,0xc2,0x20,0x3e,8,0x11,0xe2,0x20,0x88)
        $body += $shift + @(0xd0,(256-$shift.Length-2),0xc2,0x20,0x8a,0x18,0x69,10,0,0x8d,8,0x10)
        # $1100..$19ff holds 230 complete ten-byte rows below the stack.
        $nmi = @(0xc2,0x30,0x48,0xda,0x5a,0xad,0x10,0x42,0xae,8,0x10,
                 0xe0,0xfc,8,0xb0,$body.Length) + $body + @(0x7a,0xfa,0x68,0x40)
    }
    $nmi.CopyTo($rom,0x100)
    [Text.Encoding]::ASCII.GetBytes('ZLINKER PAD TEST     ').CopyTo($rom,0x7fc0)
    $rom[0x7fd5]=0x20; $rom[0x7fd6]=2; $rom[0x7fd7]=5; $rom[0x7fd8]=3; $rom[0x7fd9]=1
    $rom[0x7fdc]=255; $rom[0x7fdd]=255
    $rom[0x7fea]=0; $rom[0x7feb]=0x81; $rom[0x7ffd]=0x80
    if ($Cartridge -eq 'SA1') {
        $rom[0x7fd5]=0x23; $rom[0x7fd6]=0x35; $rom[0x7fd8]=7
        # Have the coprocessor jump from cartridge ROM to an ordinary IRAM
        # routine. The main CPU waits for its shared byte before running the test.
        [byte[]]$loader=@(0xe2,0x20)
        if ($largeSA1) {
            $large = New-Object byte[] ($RomKiB*1024)
            $rom[0x7fd7] = if ($RomKiB -eq 4096) {12} else {13}
            $probeTag = [Text.Encoding]::ASCII.GetBytes('SA1PROBE')
            for ($i=0; $i -lt $probeTag.Length; $i++) {
                $loader+=@(0xa9,$probeTag[$i],0x8d,(0xe0+$i),0x0f)
            }
            # Convert a packed pixel in the upper half of BW-RAM. The legacy
            # scratch table at ROM + 5 MiB overwrote the second group's sentinel.
            $loader+=@(0xa9,1,0x8f,0,0,0x42,0x8d,0x31,0x22,0xa9,0x10,0x8d,0x30,0x22,
                       0x9c,0x32,0x22,0x9c,0x33,0x22,0xa9,2,0x8d,0x34,0x22,
                       0x9c,0x35,0x22,0x9c,0x36,0x22,0xaf,0,0,0x42,0x8d,0xe8,0x0f,0xc9,0x80,0xf0,1,0xdb)
            $groups = [int]([Math]::Ceiling($RomKiB/1024))
            for ($i=0; $i -lt 4; $i++) {
                $group=$groups-4+$i
                $value=0x51+7*$i
                $large[$group*0x100000+0x720]=$value
                $loader+=@(0xa9,$group,0x8d,(0x20+$i),0x22,0xaf,0x20,0x07,(0xc0+16*$i),
                           0x8d,(0xe9+$i),0x0f,0xc9,$value,0xf0,1,0xdb)
            }
            if ($RomKiB -gt 4096) {
                # Select group 7 in both ROM apertures and copy a byte through DMA.
                # For a shorter image group 7 repeats the final populated ROM segment.
                $loader+=@(0xa9,0x87,0x8d,0x23,0x22,0xaf,0x20,0x87,0xa0,0xc9,0x66,0xf0,1,0xdb,
                           0x9c,0x30,0x22,0xa9,1,0x8d,0x38,0x22,0x9c,0x39,0x22,
                           0xa9,0x20,0x8d,0x32,0x22,0xa9,7,0x8d,0x33,0x22,0xa9,0xf0,0x8d,0x34,0x22,
                           0xa9,0x20,0x8d,0x35,0x22,0x9c,0x36,0x22,0xad,0x20,0x30,0xc9,0x66,0xf0,1,0xdb)
            }
        }
        [byte[]]$routine=@(0xe2,0x20,0xa9,0x5a,0x8d,1,0x30,0x80,0xfe)
        for ($i=0;$i -lt $routine.Length;$i++) { $loader+=@(0xa9,$routine[$i],0x8d,$i,0x31) }
        $loader+=@(0x9c,1,0x30,0x9c,3,0x22,0xa9,0x86,0x8d,4,0x22,0x9c,0,0x22,
                   0xad,1,0x30,0xc9,0x5a,0xd0,0xf9,0x4c,0,0x80)
        $loader.CopyTo($rom,0x300)
        ([byte[]]@(0x5c,0,0x31,0)).CopyTo($rom,0x600)
        $rom[0x7ffd]=0x83
        if ($largeSA1) {
            $rom.CopyTo($large,0)
            $large[0x720]=0x51
            return ,$large
        }
    }
    if ($Cartridge -eq 'SuperFX') { $rom[0x7fd6]=0x15; $rom[0x7fd8]=6 }
    if ($Mapping -ne 'Normal') {
        if ($Cartridge -ne 'Standard') {throw 'Extended mapper test uses a standard cartridge'}
        if ($RomKiB -lt 4128 -or ($Mapping -eq 'ExHiROM' -and $RomKiB -lt 4160)) {throw 'The extended header must fit in the fixture'}
        $large=New-Object byte[] ($RomKiB*1024)
        $boot=if ($Mapping -eq 'ExLoROM') {0x400000} else {0x408000}
        $rom.CopyTo($large,$boot)
        $header=$boot+0x7fc0
        $large[$header+0x15]=if ($Mapping -eq 'ExLoROM') {0x20} else {0x25}
        $large[$header+0x17]=13
        # Read both ROM halves, including the last banks in the mirrored upper half.
        # The normal input-test program boots only if the cartridge mapping agrees.
        [byte[]]$stub=@(0xe2,0x20)
        $probes=if ($Mapping -eq 'ExLoROM') {
            @(@(0x7d8700,0x7e8700),@(0xff8720,0x3f8720),@(0x400740,0x600740),@(0xc00780,0x200780))
        } else {
            @(@(0x3e8700,0x7e8700),@(0x7d0740,0x7d0740),@(0xc08720,0x008720),@(0xc00780,0x000780))
        }
        $value=0x81
        foreach ($probe in $probes) {
            $addr=$probe[0]
            $offset=$probe[1]
            if ($offset -ge 0x400000) { $offset=0x400000+($offset-0x400000)%($large.Length-0x400000) }
            $large[$offset]=$value
            $stub+=@(0xaf,($addr -band 255),(($addr -shr 8) -band 255),($addr -shr 16),0xc9,$value,0xf0,1,0xdb)
            $value+=7
        }
        $stub+=@(0x4c,0x00,0x80)
        $stub.CopyTo($large,$boot+0x300);$large[$header+0x3c]=0;$large[$header+0x3d]=0x83
        return ,$large
    }
    return ,$rom
}
try {
    if ($ImpairUdp -and !('UdpLossRelay' -as [type])) { Add-Type -Path "$PSScriptRoot/fixtures/UdpLossRelay.cs" }
    $log=Join-Path $root.FullName 'server.log'
    $serverArgs=if ($LinuxPads.Count) { "--bind 0.0.0.0:$Port" } else { "--bind 127.0.0.1:$Port" }
    if ($Monitor) { $serverArgs+=' --monitor' }
    if ($SecureNetplay) {
        $crypto = Join-Path $root.FullName 'crypto.conf'
        Copy-Item -LiteralPath $NetplayCertificate -Destination (Join-Path $root.FullName 'cert.pem')
        Copy-Item -LiteralPath $NetplayPrivateKey -Destination (Join-Path $root.FullName 'key.pem')
        Set-Content -Encoding ASCII -LiteralPath $crypto -Value @(
            "mode=$($SecureNetplay.ToLowerInvariant())", 'force=true', 'certificate=cert.pem', 'private_key=key.pem')
        $serverArgs += ' --crypto-config "' + $crypto + '"'
    }
    if ($ChatMode -and (!$PublicRooms -or $Players -ne 1)) {throw '-ChatMode requires -PublicRooms -Players 1'}
    if ($TransferRom -and !$PublicRooms) {throw '-TransferRom requires a public room'}
    if ($PublicRooms) {
        $config = Join-Path $root.FullName 'zlinker.conf'
        Set-Content -Encoding ASCII -LiteralPath $config -Value @('ping_seconds=1','timeout_seconds=5')
        if ($TransferRom) { Add-Content -Encoding ASCII -LiteralPath $config -Value 'rom_transfer=rom_rooms' }
        $serverArgs += ' --config "' + $(if ($LinuxPads.Count) { ConvertTo-WslPath $config } else { $config }) + '"'
    }
    if ($IndividualDelay -and (!$PublicRooms -or $Latency+$Players-1 -gt 19)) {throw 'Individual delay needs a public room and per-player delays of at most 19 ticks'}
    if ($manualStart) {
        $start = New-Object Diagnostics.ProcessStartInfo
        $start.FileName = (Resolve-Path -LiteralPath $ServerExe).Path
        $start.Arguments = "$serverArgs --control"
        if ($LinuxPads.Count) {
            $start.FileName = 'wsl.exe'
            $start.Arguments = "-e $wslServer $serverArgs --control"
        }
        $start.WorkingDirectory = $root.FullName
        $start.UseShellExecute = $false
        $start.CreateNoWindow = $true
        $start.RedirectStandardInput = $true
        $start.RedirectStandardOutput = $true
        $start.RedirectStandardError = $true
        $server = [Diagnostics.Process]::Start($start)
        $serverErrors = $server.StandardError.ReadToEndAsync()
    } else {
        if ($LinuxPads.Count) {
            $server = Start-Process wsl.exe -ArgumentList "-e $wslServer $serverArgs" -WorkingDirectory $root.FullName -WindowStyle Hidden -RedirectStandardError $log -PassThru
        } else {
            $server = Start-Process (Resolve-Path -LiteralPath $ServerExe).Path -ArgumentList $serverArgs -WorkingDirectory $root.FullName -WindowStyle Hidden -RedirectStandardError $log -PassThru
        }
    }
    $children+=$server
    $saveBytes = switch ($Cartridge) { 'SA1' {131072} 'SuperFX' {65536} default {8192} }
    $rom=New-TestRom
    $dirs=@()
    $dosSaveDirs=@()
    $dosBoxes=@{}
    $guestDirs=@{}
    function Save-DosShots([string]$stage) {
        if (!$DosScreenshotDir) { return }
        New-Item -ItemType Directory -Force $DosScreenshotDir | Out-Null
        foreach ($pad in $dosBoxes.Keys) {
            Save-WindowImage $dosBoxes[$pad] (Join-Path $DosScreenshotDir "$DosScreenshotName-P$($pad+1)-$stage.png")
        }
    }
    $client = Get-Item -LiteralPath $ClientExe
    $stride = if ($Players -gt 3) { 10 } else { 6 }
    $expectedSeats = @()
    foreach ($pad in 0..($Players-1)) {
        $dir=New-Item -Type Directory (Join-Path $root.FullName "P$($pad+1)")
        $isDos = $DosPads -contains $pad
        $isLinux = $LinuxPads -contains $pad
        $isGuest = $GuestPads -contains $pad
        if ($isLinux) {
            # HOME holds the SDL profile. The acknowledged GUI file skips the reminder.
            $saveDir=New-Item -Type Directory (Join-Path $dir 'saves')
            $profile=New-Item -Type Directory (Join-Path $dir 'home/.zsnes')
            Set-Content -Encoding ASCII (Join-Path $profile 'zsnesl.cfg') "SaveDirectory = $(ConvertTo-WslPath $saveDir.FullName)/"
            Copy-Item -LiteralPath $guiAck -Destination (Join-Path $profile 'zguicfgl.dat')
        } elseif ($isGuest) {
            $saveDir=New-Item -Type Directory (Join-Path $dir 'SAVES')
        } elseif ($isDos) {
            # The DOS guest sees this directory as C:\ and needs 8.3 names.
            $saveDir=New-Item -Type Directory (Join-Path $dir 'SAVES')
            Set-Content -Encoding ASCII (Join-Path $dir 'zsnes.cfg') 'SaveDirectory = C:\SAVES'
            Copy-Item -LiteralPath $dosClient.FullName -Destination (Join-Path $dir 'ZSNESN.EXE')
            if (Test-Path -LiteralPath (Join-Path $dosClient.DirectoryName 'CWSDPMI.EXE')) {
                Copy-Item -LiteralPath (Join-Path $dosClient.DirectoryName 'CWSDPMI.EXE') -Destination $dir.FullName
            }
        } else {
            $saveDir=New-Item -Type Directory (Join-Path $dir 'save files')
            Set-Content -Encoding ASCII (Join-Path $dir 'zsnesw.cfg') "SaveDirectory = $($saveDir.FullName)"
            Get-ChildItem -Path $client.DirectoryName -Filter '*.dll' | Copy-Item -Destination $dir.FullName
            Copy-Item -LiteralPath $client.FullName -Destination $dir.FullName
            if ($SecureNetplay) {
                $mode = if ($SecureNetplay -eq 'All') { 1 } else { 2 }
                # Force the chosen mode, verify certificates and use the fixture CA bundle.
                $settings = "ZNET1 $mode 1 0 1" + (' 0' * 9) + ' 0 0 1'
                Set-Content -Encoding ASCII -LiteralPath (Join-Path $dir 'ZNET.CFG') -Value $settings
                Copy-Item -LiteralPath $NetplayCA -Destination (Join-Path $dir 'CACERT.PEM')
            }
        }
        $dirs+=$saveDir.FullName
        # 8-bit DOS modes and the SDL dummy driver may omit the 64x56 thumbnail.
        if ($isDos -or $isLinux -or $isGuest) { $dosSaveDirs+=$saveDir.FullName }
        if ($isGuest) { $guestDirs[$saveDir.FullName]=$pad }
        [IO.File]::WriteAllBytes((Join-Path $dir 'sync.sfc'),$rom)
        if ($ZipRom) {
            Add-Type -AssemblyName System.IO.Compression
            $stream = [IO.File]::Create((Join-Path $dir 'sync.zip'))
            $archive = New-Object IO.Compression.ZipArchive($stream,[IO.Compression.ZipArchiveMode]::Create)
            try {
                $note = $archive.CreateEntry('readme.txt').Open()
                $note.WriteByte(48+$pad)
                $note.Dispose()
                $entry = $archive.CreateEntry("game$pad.sfc").Open()
                if ($pad % 2) {
                    # A nonzero sum catches netplay checksums that include this header.
                    $header = New-Object byte[] 512
                    $header[8] = 64 + $pad
                    $header[511] = 255
                    $entry.Write($header,0,$header.Length)
                }
                $entry.Write($rom,0,$rom.Length)
                $entry.Dispose()
            } finally { $archive.Dispose(); $stream.Dispose() }
            Remove-Item -LiteralPath (Join-Path $dir 'sync.sfc')
        }
        $sram=New-Object byte[] $saveBytes
        for ($i=0;$i -lt $sram.Length;$i++) { $sram[$i]=($i*17+($i -shr 8)+($i -shr 16)*7+13+$pad) -band 255 }
        [IO.File]::WriteAllBytes((Join-Path $saveDir 'sync.srm'),$sram)
        if (($SramSource -eq 'P2' -and $pad -eq 1) -or ($SramSource -ne 'P2' -and $pad -eq 0)) {
            $expectedSram = $sram.Clone()
            if ($SramSource -eq 'None') { for ($j=0;$j -lt $saveBytes;$j++) { $expectedSram[$j]=255 } }
        }
        if ($Macro -and $pad -eq 0) {
            # The normal per-game combo format. Start triggers X for three input ticks.
            $combo=New-Object byte[] 89
            [Text.Encoding]::ASCII.GetBytes('Key Combination File').CopyTo($combo,0)
            $combo[20]=26; $combo[21]=1; $combo[22]=1
            $combo[43]=7; $combo[44]=38; $combo[85]=28
            [IO.File]::WriteAllBytes((Join-Path $saveDir 'sync.cmb'),$combo)
        }
        $words=New-Object IO.MemoryStream
        $writer=New-Object IO.BinaryWriter($words)
        $samples = if ($manualStart) { 225 } else { 115 }
        for ($t=0;$t -lt $samples;$t++) { $writer.Write([uint16](Get-Buttons $pad $t)) }
        $inputPath=Join-Path $dir 'input.bin'
        [IO.File]::WriteAllBytes($inputPath,$words.ToArray())
        $writer.Dispose(); $words.Dispose()
        $start=New-Object Diagnostics.ProcessStartInfo
        $start.FileName=Join-Path $dir $client.Name
        $protocol=if ($Transport -eq 'UDP' -or ($Transport -eq 'Mixed' -and $pad -gt 0)) { 'U' } else { 'T' }
        $clientPort = $Port
        if ($protocol -eq 'U' -and $ImpairUdp) {
            $relay = New-Object UdpLossRelay $Port
            $relays += $relay
            $clientPort = $relay.Port
        }
        $start.Arguments="/${protocol}CCN2 P$($pad+1) `"$($dir.FullName)`" $serverHost"
        $start.WorkingDirectory=$dir.FullName
        $start.UseShellExecute=$false
        $start.WindowStyle='Hidden'
        if ($PublicRooms) {
            $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_ROOM']=if ($ChatMode) {'CHAT'} elseif ($pad -eq 0) {'LOAD'} else {'/J 0'}
            if ($manualStart) { $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_MANUAL_START']='1' }
            if ($IndividualDelay) { $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_PERSONAL']="/DELAY $($Latency+$pad)" }
        }
        if ($TransferRom) {
            if ($pad -eq 0) {
                $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_OFFER_ROM']='1'
            } elseif ($pad -eq $Players-1) {
                foreach ($cart in 'sync.sfc','sync.zip') {
                    $cartPath=Join-Path $dir $cart
                    if (Test-Path -LiteralPath $cartPath) {Remove-Item -LiteralPath $cartPath}
                }
                $missingDir=$dir
                $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_CART']='1'
            }
        }
        $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_PLAYERS']=[string]$Players
        if ($CheckVideo) { $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_VIDEO']='1' }
        if ($Macro -and $pad -eq 0) { $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_MACRO']='1' }
        if ($ZipRom) { $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_ZIP']='1' }
        if ($RecordMovie) { $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_MOVIE']='1' }
        $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_INPUT']=$inputPath
        $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_PORT']=[string]$clientPort
        $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_LATENCY']=[string]$Latency
        if ($DisableRollback) { $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_NO_ROLLBACK']='1' }
        if ($SramSource -eq 'P2') { $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_SRAM']='Remote' }
        if ($SramSource -eq 'None') { $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_SRAM']='None' }
        if ($isLinux) {
            $environment=@("HOME=$(ConvertTo-WslPath (Join-Path $dir 'home'))", 'SDL_VIDEODRIVER=dummy', 'SDL_AUDIODRIVER=dummy',
                            'ZSNES_SANTA=off', 'ZSNES_APRIL_FOOLS=off', "ZSNES_TEST_CONNECT=$protocol", "ZSNES_TEST_NICK=P$($pad+1)",
                            "ZSNES_TEST_DIR=$(ConvertTo-WslPath $dir.FullName)", 'ZSNES_TEST_HOST=127.0.0.1')
            foreach ($name in @($start.EnvironmentVariables.Keys)) {
                if ($name -like 'ZSNES_NETPLAY_TEST_*') { $environment += "$($name.ToUpperInvariant())=$($start.EnvironmentVariables[$name])" }
            }
            $environment = @($environment | Where-Object { $_ -notlike 'ZSNES_NETPLAY_TEST_INPUT=*' }) + "ZSNES_NETPLAY_TEST_INPUT=$(ConvertTo-WslPath $inputPath)"
            $linux=New-Object Diagnostics.ProcessStartInfo
            $linux.FileName='wsl.exe'
            $linux.Arguments="--cd $(ConvertTo-WslPath $dir.FullName) -e env $(($environment | ForEach-Object { '`"' + $_ + '`"' }) -join ' ') $linuxClient"
            $linux.UseShellExecute=$false
            $linux.CreateNoWindow=$true
            $children+=[Diagnostics.Process]::Start($linux)
        } elseif ($isGuest) {
            $environment=@{}
            foreach ($name in @($start.EnvironmentVariables.Keys)) {
                if ($name -like 'ZSNES_NETPLAY_TEST_*') { $environment[$name.ToUpperInvariant()]=$start.EnvironmentVariables[$name] }
            }
            & $GuestStart $pad $protocol $environment $dir.FullName $saveDir.FullName
        } elseif ($isDos) {
            # Same settings, passed through the DOS environment. The guest reaches
            # the host loopback, including UDP relays, at 10.0.2.2.
            $environment=@{}
            foreach ($name in @($start.EnvironmentVariables.Keys)) {
                if ($name -like 'ZSNES_NETPLAY_TEST_*') { $environment[$name.ToUpperInvariant()]=$start.EnvironmentVariables[$name] }
            }
            $environment['ZSNES_NETPLAY_TEST_INPUT']='C:\INPUT.BIN'
            $command="ZSNESN.EXE /${protocol}CCN2 P$($pad+1) C:\ $dosServerHost"
            # Dismiss the one-time GUI reminder from inside the guest.
            $config=New-DosBoxConfig $dir.FullName @('AUTOTYPE -w 6 -p 1 z',$command) $environment ('AC:DE:48:88:99:{0:X2}' -f (0xA0+$pad)) -Network -PacketDriver $PacketDriver
            $dosBoxes[$pad]=Start-DosBox $dosBox $config
            $children+=$dosBoxes[$pad]
        } else {
            $children+=[Diagnostics.Process]::Start($start)
        }
        if ($manualStart) {
            $seat = $pad+1
            $wireTransport = if ($protocol -eq 'U') { 'UDP' } else { 'TCP' }
            $delay = $Latency + ([int]$IndividualDelay.IsPresent)*$pad
            $expectedSeats += "P$seat P$seat | $wireTransport | $delay FRAMES | PADS $seat"
            if ($IndividualDelay) {
                Wait-Room (@('DELAY INDIVIDUAL') + $expectedSeats)
            } else {
                # With shared delay, P1 applies the requested setting when the last pad is assigned.
                $romName = if ($ZipRom) { 'sync.zip' } else { 'sync.sfc' }
                Wait-Room @("ROM $romName", "PLAYERS $seat/5")
            }
            if ($TransferRom -and $pad -eq 0) {
                Wait-Room @('ROM TRANSFER ON')
            }
            continue
        }
        $deadline=(Get-Date).AddSeconds($(if ($isGuest) {$GuestTimeout} elseif ($isDos) {60} else {20}))
        while (!(Select-String -LiteralPath $log -Pattern "peer $pad connected" -Quiet)) {
            if ($server.HasExited -or (Get-Date) -gt $deadline) { throw "Failed to connect player $($pad+1): $(Get-Content $log -Raw)" }
            Start-Sleep -Milliseconds 50
        }
        $isUdp = Select-String -LiteralPath $log -Pattern "peer $pad connected .*\(UDP\)" -Quiet
        if ($isUdp -ne ($protocol -eq 'U')) { throw "Unexpected transport for client $pad" }
    }
    if ($manualStart) {
        $owner = if ($SramSource -eq 'None') { 'NONE' } else { $SramSource }
        $backBuffer = if ($DisableRollback) { 'OFF' } else { 'ON' }
        Wait-Room ($expectedSeats + @("SAVE $owner", "BACK BUFFER $backBuffer"))
        Send-Operator '/J 0'
        Send-Operator '/S'
    }
    Save-DosShots 'joined'
    $timeout=if ($TransferRom) {45+[math]::Ceiling($rom.Length/16384)} else {45}
    # Emulated DOS machines start more slowly and run the frame loop on an emulated CPU.
    if ($DosPads.Count) { $timeout+=90 }
    if ($LinuxPads.Count) { $timeout+=30 }
    if ($GuestPads.Count) { $timeout+=$GuestTimeout }
    $deadline=(Get-Date).AddSeconds($timeout)
    # Only an assigned public room negotiates the one-sample-per-vblank cadence.
    $vblanksPerSample = if ($manualStart) { 1 } else { 2 }
    $inputDelay=$Latency
    $framesToCheck=206
    foreach ($dir in $dirs) {
        $file=Join-Path $dir 'sync.zst'
        do {
            if ($server.HasExited -or (Get-Date) -gt $deadline) {
                $details = if ($manualStart) { $roomInfo -join ', ' } else { Get-Content $log -Raw }
                throw "No complete emulator snapshot in $dir. $details"
            }
            Start-Sleep -Milliseconds 50
            if ($guestDirs.ContainsKey($dir)) { Start-Sleep 2; & $GuestPoll $guestDirs[$dir] $dir }
            $info=Get-Item -LiteralPath $file -ErrorAction SilentlyContinue
        } until ($info -and $info.Length -ge $(if ($dosSaveDirs -contains $dir) {266879} else {274047}))
        if ($dosSaveDirs -contains $dir) { Save-DosShots 'played' }
        $state=[IO.File]::ReadAllBytes($file)
        $ascii=[Text.Encoding]::ASCII.GetString($state)
        $tag=$ascii.IndexOf('P3INPUT!',[StringComparison]::Ordinal)
        if ($tag -lt 0) {
            $probe=$ascii.IndexOf('SA1PROBE',[StringComparison]::Ordinal)
            if ($probe -ge 0) { throw "SA-1 ROM did not initialize in $dir. Probe bytes were $([BitConverter]::ToString($state,$probe+8,5))." }
            throw ("ROM did not initialize in {0}. Saved PC was {1:X4}." -f $dir,[BitConverter]::ToUInt16($state,54))
        }
        if ($CheckVideo -and !(Get-ChildItem (Split-Path $dir -Parent) -Filter 'scanline224.ok' -Recurse)) {
            throw "Final scanline did not show the ROM backdrop in $dir"
        }
        $encoding = [Text.Encoding]::GetEncoding(28591)
        $image = $encoding.GetString($state)
        $expectedImage = $encoding.GetString($expectedSram)
        if ($Cartridge -eq 'Standard') {
            if (![string]::Equals($image.Substring($tag+0x2000,$saveBytes),$expectedImage,[StringComparison]::Ordinal)) {
                throw "ROM read incorrect cartridge SRAM in $dir"
            }
        } elseif ($image.IndexOf($expectedImage,[StringComparison]::Ordinal) -lt 0) {
            throw "State lacks expected $saveBytes bytes of $Cartridge RAM in $dir"
        }
        if ($RecordMovie) {
            $moviePath=Join-Path $dir 'sync.zmv'
            $movie=[IO.File]::ReadAllBytes($moviePath)
            $movieImage=$encoding.GetString($movie)
            if (!$movieImage.Contains($expectedImage)) { throw "Initial SRAM missing in $moviePath" }
            # Enhancement-chip RAM is embedded in the savestate. The native movie
            # header follows the state, then the GUI loader's regular SRAM block
            # (capped at 64 KiB) and finally the controller stream.
            $header=$movieImage.LastIndexOf('1.37',[StringComparison]::Ordinal)-11
            if ($header -lt 0 -or $header+16 -gt $movie.Length -or
                $movie[$header+1] -ne 0x2e -or $movie[$header+2] -ne 1) {
                throw "Missing 1.36 movie header with multitap metadata in $moviePath"
            }
            if ([BitConverter]::ToUInt32($movie,$header+7) -gt 3) {
                throw "Invalid 1.36 execution state in $moviePath"
            }
            if ($movie[$header+15] -gt 1 -or ($Players -gt 2 -and $movie[$header+15] -ne 1)) {
                throw "Invalid multitap setting in $moviePath"
            }
            $offset=$header+16+[Math]::Min($saveBytes,65536)
            $moviePads=@(0,0,0,0,0)
            $frame=0
            while ($offset -lt $movie.Length) {
                $type=$movie[$offset++]
                if ($type -eq 0) {
                    if ($offset+20 -gt $movie.Length) { throw "Truncated movie frame $frame" }
                    for ($j=0;$j -lt 5;$j++) { $moviePads[$j]=[BitConverter]::ToUInt16($movie,$offset+4*$j+2) }
                    $offset+=20
                } elseif ($type -ne 1) { throw "Invalid movie opcode in frame $frame" }
                for ($j=0;$j -lt $Players;$j++) {
                    $want=Get-ExpectedButtons $j ([Math]::Floor($frame/$vblanksPerSample)-$inputDelay-([int]$IndividualDelay.IsPresent)*$j)
                    if ($moviePads[$j] -ne $want) { throw "Movie $moviePath frame $frame pad $j has $($moviePads[$j]), expected $want" }
                }
                $frame++
            }
            if ($frame -lt $framesToCheck) { throw "Movie ended after $frame frames" }
        }
        $count=[BitConverter]::ToUInt16($state,$tag+8)/$stride
        if ($count -lt $framesToCheck) { throw "Only $count vblank samples captured in $dir" }
        for ($f=0;$f -lt $framesToCheck;$f++) {
            $tick=[Math]::Floor($f/$vblanksPerSample)-$inputDelay
            for ($pad=0;$pad -lt $Players;$pad++) {
                $actual=[BitConverter]::ToUInt16($state,$tag+256+$stride*$f+2*$pad)
                $expected=Get-ExpectedButtons $pad ($tick-([int]$IndividualDelay.IsPresent)*$pad)
                if ($actual -ne $expected) {
                    throw ("{0} vblank {1}, pad {2}: expected {3:X4}, got {4:X4}" -f $dir,$f,($pad+1),$expected,$actual)
                }
            }
        }
    }
    if ($TransferRom) {
        if ((Test-Path (Join-Path $missingDir 'sync.sfc')) -or (Test-Path (Join-Path $missingDir 'sync.zip'))) {
            throw 'The received ROM was written to disk'
        }
        "Verified in-memory delivery of the $($rom.Length)-byte cartridge to the last player."
    }
    if ($Mapping -ne 'Normal') { "Verified both ROM halves of the $RomKiB KiB $Mapping cartridge." }
    if ($largeSA1) { "Verified ROM banks after BW-RAM writes and character conversion on the $RomKiB KiB SA-1 cartridge." }
    if ($RecordMovie) {
        # A separate offline emulator plays the native movie through the GUI player.
        $offline=New-Item -ItemType Directory (Join-Path $root.FullName 'playback')
        $original=Split-Path $dirs[0] -Parent
        Copy-Item -LiteralPath $client.FullName -Destination $offline.FullName
        $romName=if ($ZipRom) { 'sync.zip' } else { 'sync.sfc' }
        Copy-Item -LiteralPath (Join-Path $original $romName),(Join-Path $dirs[0] 'sync.zmv') -Destination $offline.FullName
        $dump=Join-Path $offline 'playback.bin'
        $start=New-Object Diagnostics.ProcessStartInfo
        $start.FileName=Join-Path $offline $client.Name
        $start.WorkingDirectory=$offline.FullName
        $start.UseShellExecute=$false
        $start.WindowStyle='Hidden'
        $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_PLAYBACK']=$dump
        if ($ZipRom) { $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_ZIP']='1' }
        $play=[Diagnostics.Process]::Start($start)
        $children+=$play
        $deadline=(Get-Date).AddSeconds(30)
        while (!(Test-Path -LiteralPath $dump) -or (Get-Item -LiteralPath $dump).Length -lt 65536) {
            if ($play.HasExited -or (Get-Date) -gt $deadline) { throw "Offline movie playback did not complete" }
            Start-Sleep -Milliseconds 100
        }
        $ram=[IO.File]::ReadAllBytes($dump)
        if ([BitConverter]::ToUInt16($ram,0x1008) -lt $framesToCheck*$stride) { throw "Playback ROM did not capture enough frames" }
        for ($f=0;$f -lt $framesToCheck;$f++) {
            for ($j=0;$j -lt $Players;$j++) {
                $actual=[BitConverter]::ToUInt16($ram,0x1100+$stride*$f+2*$j)
                $want=Get-ExpectedButtons $j ([Math]::Floor($f/$vblanksPerSample)-$inputDelay-([int]$IndividualDelay.IsPresent)*$j)
                if ($actual -ne $want) { throw "Offline playback frame $f pad $j got $actual, expected $want" }
            }
        }
        "Passed native movie recording and offline playback on $Players controllers."
    }
    foreach ($relay in $relays) {
        if ($relay.Error -or $relay.Dropped -ne 5 -or $relay.Reordered -ne 1 -or $relay.Repairs -lt 1) {
            throw "UDP impairment check failed: drops=$($relay.Dropped), reorders=$($relay.Reordered), repairs=$($relay.Repairs), $($relay.Error)"
        }
    }
    if ($ImpairUdp) { "Verified UDP retransmission, four-frame gap repair and reordered delivery on $($relays.Count) links." }
    $reportedDelay = if ($IndividualDelay) { "$Latency through $($Latency+$Players-1)" } else { "$Latency" }
    "Passed: $Players $Transport clients, SRAM source $SramSource, configured save directories, $saveBytes $Cartridge SRAM bytes and all $Players pads on $framesToCheck consecutive vblanks with $reportedDelay ticks of input delay (rollback disabled: $DisableRollback)."
} finally {
    foreach ($relay in $relays) { $relay.Dispose() }
    foreach ($p in $children) { if (!$p.HasExited) { $p.Kill(); $p.WaitForExit() } }
    # Killing wsl.exe leaves the Linux processes running.
    if ($LinuxPads.Count) {
        wsl.exe -e pkill -f $linuxClient
        wsl.exe -e pkill -f $wslServer
    }
    if ($serverErrors -and $serverErrors.IsCompleted) { Write-Verbose $serverErrors.Result }
    $resolved=(Resolve-Path -LiteralPath $root.FullName).Path
    if ((Split-Path $resolved -Parent) -eq (Resolve-Path $env:TEMP).Path -and
        (Split-Path $resolved -Leaf) -match '^zlinker-input-[0-9a-f-]{36}$') {
        # A client that is still closing must not hide the test's own error.
        Remove-Item -LiteralPath $resolved -Recurse -Force -ErrorAction SilentlyContinue
    }
}
