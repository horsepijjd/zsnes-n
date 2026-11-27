# Exercise the Rust listener and two background Windows emulators with a generated LoROM.
param([string]$ServerExe = "$PSScriptRoot/../zlinker-rs/zlinker-private.exe", [ValidateSet("TCP","UDP")] [string]$Transport = "TCP", [ValidateRange(1,65535)] [int]$Port = 17845,
      [string]$ClientExe = "$PSScriptRoot/zsnes136n.exe", [ValidateSet("136","137","138")][string]$Version = "136")
$ErrorActionPreference = "Stop"
$serverPath = (Resolve-Path -LiteralPath $ServerExe).Path
$testDir = New-Item -Type Directory (Join-Path $env:TEMP ("zlinker-test-" + [guid]::NewGuid()))
$processes = @()
$client = $null
function Read-Bytes($stream, [int]$count) {
    $bytes = New-Object byte[] $count
    $offset = 0
    while ($offset -lt $count) {
        $n = $stream.Read($bytes, $offset, $count - $offset)
        if ($n -eq 0) { throw "Peer closed during a $count-byte message" }
        $offset += $n
    }
    return ,$bytes
}
function Send-Bytes([byte[]]$bytes) { $stream.Write($bytes, 0, $bytes.Length) }
function Expect-Byte([int]$value) {
    $actual = $stream.ReadByte()
    if ($actual -ne $value) { throw "Expected $value, received $actual" }
}
function Return-ToLobby {
    Send-Bytes @(8,3)
    # Wait for the frame barrier before announcing our return to the lobby.
    $frame=Read-Bytes $stream 2
    if ($frame[0] -band 2) { $null=Read-Bytes $stream 6 }
    Send-Bytes @(254)
    do {
        $flag=$stream.ReadByte()
        if ($flag -lt 0) { throw 'EOF while returning to lobby' }
        if ($flag -ne 254) {
            $null=Read-Bytes $stream 1
            if ($flag -band 2) { $null=Read-Bytes $stream 6 }
        }
    } until ($flag -eq 254)
    Send-Bytes @(253); Expect-Byte 253
}
try {
    $server = Start-Process $serverPath -ArgumentList "--bind 127.0.0.1:$Port" -WindowStyle Hidden -PassThru
    $processes += $server
    $deadline = (Get-Date).AddSeconds(10)
    do {
        if ($server.HasExited) { throw "Server exited. The test needs TCP and UDP port $Port." }
        $client = New-Object Net.Sockets.TcpClient
        try { $client.Connect('127.0.0.1',$Port) }
        catch {
            $client.Close()
            if ((Get-Date) -gt $deadline) { throw }
            Start-Sleep -Milliseconds 50
        }
    } until ($client.Connected)
    $stream = $client.GetStream()
    $stream.ReadTimeout = 20000
    $client.NoDelay = $true
    $release = if ($Version -eq '138') { '138n' } else { "$Version " }
    $capability = if ($Version -eq '138') { 70 } else { 78 }
    [byte[]]$identity = @(73,68,222) + [Text.Encoding]::ASCII.GetBytes($release) + @(1,$capability)
    Send-Bytes $identity
    $hello = Read-Bytes $stream 9
    if ($hello[8] -ne 66 -or [Text.Encoding]::ASCII.GetString($hello,3,4) -cne $release) {
        throw "Unexpected reply to the $release identity"
    }
    # 32 KiB LoROM with BRA -2 at reset and 8 KiB of battery-backed SRAM.
    $rom = New-Object byte[] 32768
    for ($i=0; $i -lt 512; $i++) { $rom[$i]=0xea }
    $rom[0]=0x80; $rom[1]=0xfe
    [Text.Encoding]::ASCII.GetBytes('ZLINKER SAVE TEST    ').CopyTo($rom,0x7fc0)
    $rom[0x7fd5]=0x20; $rom[0x7fd6]=2; $rom[0x7fd7]=5; $rom[0x7fd8]=3
    $rom[0x7fd9]=1; $rom[0x7fdc]=255; $rom[0x7fdd]=255; $rom[0x7ffd]=128
    $expected=[byte[]](0..8191 | ForEach-Object { ($_+13) % 256 })
    foreach ($id in 1,2) {
        $dir = New-Item -Type Directory (Join-Path $testDir.FullName $id)
        $exe=Get-Item -LiteralPath $ClientExe
        Copy-Item -LiteralPath $exe.FullName -Destination $dir.FullName
        Get-ChildItem $exe.DirectoryName -Filter '*.dll' | Copy-Item -Destination $dir.FullName
        [IO.File]::WriteAllBytes((Join-Path $dir.FullName 'test.sfc'),$rom)
        $saveDir=New-Item -Type Directory (Join-Path $dir.FullName "saves")
        Set-Content -Encoding ASCII (Join-Path $dir.FullName "zsnesw.cfg") "SaveDirectory = $($saveDir.FullName)"
        [IO.File]::WriteAllBytes((Join-Path $saveDir "test.srm"),$expected)
        $start=New-Object Diagnostics.ProcessStartInfo
        $start.FileName=Join-Path $dir.FullName $exe.Name
        $protocol=$Transport.Substring(0,1)
        $start.Arguments="/${protocol}CCN2 P$id `"$($dir.FullName)`" 127.0.0.1"
        $start.WorkingDirectory=$dir.FullName
        $start.UseShellExecute=$false
        $start.WindowStyle='Hidden'
        $start.EnvironmentVariables['ZSNES_NETPLAY_TEST_PORT']=[string]$Port
        $processes += [Diagnostics.Process]::Start($start)
    }
    # The pad map signals that both real clients have joined.
    do {
        $cmd=$stream.ReadByte()
        switch ($cmd) {
            2 { do { $b=$stream.ReadByte(); if ($b -lt 0) { throw 'Chat EOF' } } while ($b -ne 0) }
            42 {}
            51 { $map=Read-Bytes $stream 2 }
            default { throw "Unexpected lobby command $cmd" }
        }
    } until ($map -and $map[1] -eq 6)
    Send-Bytes @(42)
    Expect-Byte 41
    Send-Bytes ([Text.Encoding]::ASCII.GetBytes(([char]10)+'absent.sfc'+([char]0)))
    Expect-Byte 13
    Send-Bytes ([Text.Encoding]::ASCII.GetBytes(([char]10)+'test.sfc'+([char]0)))
    Expect-Byte 11
    Send-Bytes @(234,0,32,0,0)
    Expect-Byte 233
    $received=Read-Bytes $stream 8192
    if ([Convert]::ToBase64String($received) -cne [Convert]::ToBase64String($expected)) {
        throw 'SRAM mismatch'
    }
    $sum=0
    foreach ($b in $rom) { $sum += $b }
    $lo=$sum -band 255; $hi=($sum -shr 8) -band 255
    Send-Bytes @(30,230,$lo,$hi)
    # A real client may already have requested that the room start.
    $sync=$stream.ReadByte()
    if ($sync -eq 30) { $sync=$stream.ReadByte() }
    if ($sync -ne 230) { throw "Expected checksum sync, received $sync" }
    Expect-Byte $lo; Expect-Byte $hi
    Send-Bytes @(229); Expect-Byte 229
    foreach ($message in '/CLOSECHAT','HI','/OPENCHAT') {
        Send-Bytes ([Text.Encoding]::ASCII.GetBytes(([char]4)+'P1>'+$message+([char]0)))
        $notice=if ($message -eq '/OPENCHAT') { '[PLAYER CHAT OPEN]' } else { '[PLAYER CHAT CLOSED]' }
        Expect-Byte 4
        $text=Read-Bytes $stream ($notice.Length + 1)
        if ([Text.Encoding]::ASCII.GetString($text) -cne ($notice+[char]0)) { throw 'Wrong player chat notice' }
    }
    Send-Bytes ([Text.Encoding]::ASCII.GetBytes(([char]4)+'P1>READY'+([char]0)))
    for ($i=0; $i -lt 90; $i++) {
        Send-Bytes @(0,3)
        $frame=Read-Bytes $stream 2
        if ($frame[0] -band 2) { $null=Read-Bytes $stream 6 }
        if ($frame[0] -band 0xfd) { throw "Unexpected frame flags $($frame[0])" }
    }
    Return-ToLobby
    # Cancel after one complete block. Both emulators must have received
    # exactly the opaque bytes before the cancel command.
    $chunk=[byte[]](0..2046 | ForEach-Object { ($_ * 17) % 256 })
    Send-Bytes @(14,254,15,0,1)
    Send-Bytes $chunk
    Send-Bytes @(15)
    $deadline=(Get-Date).AddSeconds(15)
    foreach ($id in 1,2) {
        $file=Join-Path $testDir.FullName "$id/saves/nettemp.zst"
        do {
            if ((Get-Date) -gt $deadline) { throw "State transfer timeout for player $id" }
            Start-Sleep -Milliseconds 50
            $partial=Get-Item -LiteralPath $file -ErrorAction SilentlyContinue
        } until ($partial -and $partial.Length -eq $chunk.Length)
        if ([Convert]::ToBase64String([IO.File]::ReadAllBytes($file)) -cne [Convert]::ToBase64String($chunk)) {
            throw "State chunk mismatch for player $id"
        }
    }
    # Fixture captured with 1.36N's native state saver on the LoROM above.
    $compressed=[IO.File]::OpenRead((Join-Path $PSScriptRoot 'fixtures/test.zst.gz'))
    $unzip=[IO.Compression.GZipStream]::new($compressed,[IO.Compression.CompressionMode]::Decompress)
    $buffer=New-Object IO.MemoryStream
    try { $unzip.CopyTo($buffer); $state=$buffer.ToArray() }
    finally { $unzip.Dispose(); $compressed.Dispose(); $buffer.Dispose() }
    $size=$state.Length
    Send-Bytes @(14,($size -band 255),(($size -shr 8) -band 255),($size -shr 16))
    for ($offset=0; $offset -lt $size; $offset+=2047) {
        $stream.WriteByte(1)
        $stream.Write($state,$offset,[Math]::Min(2047,$size-$offset))
    }
    Send-Bytes @(30,230,$lo,$hi)
    Expect-Byte 230; Expect-Byte $lo; Expect-Byte $hi
    Send-Bytes @(229); Expect-Byte 229
    for ($i=0; $i -lt 30; $i++) {
        Send-Bytes @(0,3)
        $frame=Read-Bytes $stream 2
        if ($frame[0] -band 2) { $null=Read-Bytes $stream 6 }
        if ($frame[0] -band 0xfd) { throw "Unexpected frame flags after restore" }
    }
    foreach ($id in 1,2) {
        $file=Join-Path $testDir.FullName "$id/saves/nettemp.zst"
        if ([Convert]::ToBase64String([IO.File]::ReadAllBytes($file)) -cne [Convert]::ToBase64String($state)) {
            throw "Restored state mismatch for player $id"
        }
    }
    Return-ToLobby
    Send-Bytes @(40,30,230,$lo,$hi)
    $sync=$stream.ReadByte()
    if ($sync -eq 30) { $sync=$stream.ReadByte() }
    if ($sync -ne 230) { throw "Unexpected checksum response after reset: $sync" }
    Expect-Byte $lo; Expect-Byte $hi
    Send-Bytes @(229); Expect-Byte 229
    for ($i=0; $i -lt 10; $i++) {
        Send-Bytes @(0,3)
        $frame=Read-Bytes $stream 2
        if ($frame[0] -band 2) { $null=Read-Bytes $stream 6 }
        if ($frame[0] -band 0xfd) { throw 'Unexpected flags after reset' }
    }
    "Passed: two $Transport emulators, 8192 SRAM bytes, 90 frames, cancellation, $size state bytes, 30 frames after restore, 10 after synchronized reset."
} finally {
    if ($client) { $client.Close() }
    foreach ($process in $processes) {
        if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() }
    }
    $resolved=(Resolve-Path -LiteralPath $testDir.FullName).Path
    if ((Split-Path $resolved -Parent) -eq (Resolve-Path $env:TEMP).Path -and
        (Split-Path $resolved -Leaf) -match '^zlinker-test-[0-9a-f-]{36}$') {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}

& "$PSScriptRoot/test-three-player.ps1" -ServerExe $serverPath -ClientExe $ClientExe -Transport $Transport -Port $Port -Latency 5
