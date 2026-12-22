# Shared by the DOS sound tests. Dot-source this file.

# LoROM that uploads a program to the SPC700 IPL and plays one looping
# BRR square wave (16 samples per period) at pitch $0800: 1 kHz at 32 kHz.
function New-ToneRom {
    $rom = New-Object byte[] 32768
    $spc = [Collections.Generic.List[byte]]::new()
    $spc.AddRange([byte[]](0x04,0x02,0x04,0x02))                         # $0200 directory
    $spc.AddRange([byte[]](0xC3,0x77,0x77,0x77,0x77,0x88,0x88,0x88,0x88)) # $0204 BRR, end+loop
    $writes = @(0x6C,0x20, 0x5D,0x02, 0x00,0x7F, 0x01,0x7F, 0x02,0x00, 0x03,0x08,
                0x04,0x00, 0x05,0x8F, 0x06,0xE0, 0x0C,0x7F, 0x1C,0x7F, 0x2C,0x00,
                0x3C,0x00, 0x4D,0x00, 0x3D,0x00, 0x2D,0x00, 0x5C,0x00, 0x4C,0x01)
    for ($i = 0; $i -lt $writes.Count; $i += 2) {
        $spc.AddRange([byte[]](0x8F,$writes[$i],0xF2, 0x8F,$writes[$i+1],0xF3))  # mov $F2/$F3,#imm
    }
    $spc.AddRange([byte[]](0x2F,0xFE))                                     # bra $
    $entry = 0x0D
    $code = [byte[]](
        0x78, 0xD8, 0xA2,0xFF, 0x9A,                     # sei, cld, ldx #$ff, txs
        0xAD,0x40,0x21, 0xC9,0xAA, 0xD0,0xF9,            # wait for $AA in $2140
        0xAD,0x41,0x21, 0xC9,0xBB, 0xD0,0xF2,            # and $BB in $2141
        0xA9,0x00, 0x8D,0x42,0x21, 0xA9,0x02, 0x8D,0x43,0x21,  # destination $0200
        0xA9,0x01, 0x8D,0x41,0x21, 0xA9,0xCC, 0x8D,0x40,0x21,  # start transfer
        0xCD,0x40,0x21, 0xD0,0xFB,
        0xA2,0x00,                                       # ldx #0
        0xBD,0x60,0x80, 0x8D,0x41,0x21, 0x8A, 0x8D,0x40,0x21,  # send data[x], index
        0xCD,0x40,0x21, 0xD0,0xFB,
        0xE8, 0xE0,$spc.Count, 0xD0,0xEC,
        0xA9,$entry, 0x8D,0x42,0x21, 0xA9,0x02, 0x8D,0x43,0x21,  # entry $020D
        0x9C,0x41,0x21, 0x8A, 0x18, 0x69,0x02, 0x8D,0x40,0x21,   # run
        0x80,0xFE,                                       # bra $
        0x40)                                            # $8058: rti
    $code.CopyTo($rom, 0)
    $spc.ToArray().CopyTo($rom, 0x60)
    [Text.Encoding]::ASCII.GetBytes('ZSNES-N SOUND TEST   ').CopyTo($rom, 0x7FC0)
    $rom[0x7FD5]=0x20; $rom[0x7FD7]=5; $rom[0x7FD9]=1
    $rom[0x7FDC]=255; $rom[0x7FDD]=255
    foreach ($v in 0x7FEA,0x7FEE,0x7FFA,0x7FFE) { $rom[$v]=0x58; $rom[$v+1]=0x80 }
    $rom[0x7FFC]=0x00; $rom[0x7FFD]=0x80
    return ,$rom
}

# Frequency, level and sounding time of a 16-bit PCM WAV recording. The
# frequency comes from zero crossings over the middle second of the span
# where 50 ms blocks are louder than a third of the loudest block.
function Measure-Wave([string]$Path) {
    $b = [IO.File]::ReadAllBytes($Path)
    $channels = [BitConverter]::ToUInt16($b, 22)
    $rate = [BitConverter]::ToUInt32($b, 24)
    $pos = 12
    while ($pos -lt $b.Length - 8) {
        $id = [Text.Encoding]::ASCII.GetString($b, $pos, 4)
        $size = [BitConverter]::ToUInt32($b, $pos + 4)
        if ($id -eq 'data') { $pos += 8; break }
        $pos += 8 + $size
    }
    $frames = [int](($b.Length - $pos) / (2 * $channels))
    $mono = New-Object double[] $frames
    for ($i = 0; $i -lt $frames; $i++) {
        $o = $pos + $i * 2 * $channels
        $sum = 0
        for ($c = 0; $c -lt $channels; $c++) { $sum += [BitConverter]::ToInt16($b, $o + 2 * $c) }
        $mono[$i] = $sum / $channels
    }
    $none = [pscustomobject]@{ Rms = 0; Hz = 0; Seconds = 0 }
    $block = [int]($rate / 20)
    $levels = @()
    for ($s = 0; $s + $block -le $frames; $s += $block) {
        $mean = 0; for ($i = $s; $i -lt $s + $block; $i++) { $mean += $mono[$i] }; $mean /= $block
        $power = 0; for ($i = $s; $i -lt $s + $block; $i++) { $power += ($mono[$i] - $mean) * ($mono[$i] - $mean) }
        $levels += [math]::Sqrt($power / $block)
    }
    if (!$levels) { return $none }
    $limit = ($levels | Measure-Object -Maximum).Maximum / 3
    if ($limit -le 0) { return $none }
    $first = 0; while ($levels[$first] -lt $limit) { $first++ }
    $last = $levels.Count - 1; while ($levels[$last] -lt $limit) { $last-- }
    $seconds = ($last - $first + 1) / 20
    $length = [math]::Min($rate, ($last - $first + 1) * $block)
    $start = [int](($first + $last + 1) * $block / 2 - $length / 2)
    $mean = 0; for ($i = $start; $i -lt $start + $length; $i++) { $mean += $mono[$i] }; $mean /= $length
    $power = 0; $crossings = 0; $prev = $mono[$start] - $mean
    for ($i = $start + 1; $i -lt $start + $length; $i++) {
        $v = $mono[$i] - $mean; $power += $v * $v
        if (($prev -lt 0) -and ($v -ge 0)) { $crossings++ }
        $prev = $v
    }
    return [pscustomobject]@{
        Rms = [math]::Sqrt($power / $length); Hz = $crossings * $rate / $length; Seconds = $seconds
    }
}

# The Sound Blaster 16 path plays the tone at 1000 Hz. Every other device must
# match it at every rate.
$ToneHz = 1000
