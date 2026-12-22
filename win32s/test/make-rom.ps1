# Writes ZTEST.SFC, a 32 KiB LoROM test cartridge made for this repository (no third-party code):
#  - uploads a program to the SPC700 that loops a 1 kHz square wave,
#  - draws 21 colored bars (21 distinct CGRAM colors, a hue ramp) and 12 lamps,
#  - every frame it reads the joypad 1 and lights the lamp of each pressed button:
#    row 10, columns 2,4,6...: Right Left Down Up Start Select Y B A X L R.
# Usage: .\make-rom.ps1 -Output ZTEST.SFC
param([string]$Output = 'ZTEST.SFC')
$ErrorActionPreference = 'Stop'
$rom = New-Object byte[] 32768
$c = New-Object 'Collections.Generic.List[byte]'
function B([int[]]$bytes) { foreach ($b in $bytes) { $c.Add([byte]$b) } }
function Reg([int]$reg, [int]$value) { B 0xA9, $value, 0x8D, ($reg -band 255), ($reg -shr 8) }

# --- SPC700 program (same idea as sound-common.ps1: BRR square wave, 16 samples per period) ---
$spc = New-Object 'Collections.Generic.List[byte]'
$spc.AddRange([byte[]](0x04,0x02,0x04,0x02))
$spc.AddRange([byte[]](0xC3,0x77,0x77,0x77,0x77,0x88,0x88,0x88,0x88))
$writes = @(0x6C,0x20, 0x5D,0x02, 0x00,0x7F, 0x01,0x7F, 0x02,0x00, 0x03,0x08,
            0x04,0x00, 0x05,0x8F, 0x06,0xE0, 0x0C,0x7F, 0x1C,0x7F, 0x2C,0x00,
            0x3C,0x00, 0x4D,0x00, 0x3D,0x00, 0x2D,0x00, 0x5C,0x00, 0x4C,0x01)
for ($i = 0; $i -lt $writes.Count; $i += 2) { $spc.AddRange([byte[]](0x8F,$writes[$i],0xF2, 0x8F,$writes[$i+1],0xF3)) }
$spc.AddRange([byte[]](0x2F,0xFE))

# --- 65816 (emulation mode) ---
B 0x78, 0xD8, 0xA2,0xFF, 0x9A
Reg 0x2100 0x80          # forced blank
Reg 0x2105 0             # mode 0
Reg 0x2107 4             # BG1 map at word $0400
Reg 0x210B 0             # BG1 tiles at word $0000
Reg 0x212C 1             # BG1 on
Reg 0x2115 0x80
# tiles 1..3: solid 2bpp colors 1, 2, 3 (tile 0 stays empty)
Reg 0x2116 8; Reg 0x2117 0
foreach ($tile in 1..3) {
    $p0 = if ($tile -band 1) { 255 } else { 0 }
    $p1 = if ($tile -band 2) { 255 } else { 0 }
    foreach ($row in 0..7) { Reg 0x2118 $p0; Reg 0x2119 $p1 }
}
# palette 0: backdrop black, 1 dark gray, 2 bright green, 3 white; palettes 1..7: hue ramp
function Rgb15([double]$h) {
    $r = [math]::Max(0, [math]::Min(1, [math]::Abs(($h * 6) % 6 - 3) - 1))
    $g = [math]::Max(0, [math]::Min(1, 2 - [math]::Abs(($h * 6) % 6 - 2)))
    $b = [math]::Max(0, [math]::Min(1, 2 - [math]::Abs(($h * 6) % 6 - 4)))
    [int]([math]::Round($b * 31) * 1024 + [math]::Round($g * 31) * 32 + [math]::Round($r * 31))
}
Reg 0x2121 0
foreach ($v in 0x0000, 0x2108, 0x03E0, 0x7FFF) { Reg 0x2122 ($v -band 255); Reg 0x2122 ($v -shr 8) }
$n = 0
foreach ($p in 1..7) {
    Reg 0x2121 ($p * 4)
    Reg 0x2122 0; Reg 0x2122 0
    foreach ($k in 1..3) {
        $v = Rgb15 (($n / 21.0))
        # 15-bit color: bits 0-4 red, 5-9 green, 10-14 blue
        Reg 0x2122 ($v -band 255); Reg 0x2122 ($v -shr 8)
        $n++
    }
}
# bars: row 2, columns 1..21
$n = 0
foreach ($col in 1..21) {
    $addr = 0x400 + 2 * 32 + $col
    Reg 0x2116 ($addr -band 255); Reg 0x2117 ($addr -shr 8)
    $pal = 1 + [math]::Floor($n / 3); $tile = 1 + ($n % 3)
    Reg 0x2118 $tile; Reg 0x2119 ($pal * 4)
    $n++
}
# lamp frames: row 9 and 11 white strips above and below the lamps (tile 3)
foreach ($row in 9, 11) {
    foreach ($col in 1..25) {
        $addr = 0x400 + $row * 32 + $col
        Reg 0x2116 ($addr -band 255); Reg 0x2117 ($addr -shr 8)
        Reg 0x2118 3; Reg 0x2119 0
    }
}
Reg 0x4200 1             # auto joypad read
Reg 0x2100 0x0F          # screen on
# frame loop
$loop = $c.Count
B 0xAD,0x10,0x42, 0x10,0xFB                      # wait for vblank: lda $4210 / bpl
B 0xAD,0x12,0x42, 0x29,0x01, 0xD0,0xF9           # wait for the joypad read to end
$buttons = @(@(0x4219,0x01), @(0x4219,0x02), @(0x4219,0x04), @(0x4219,0x08), @(0x4219,0x10), @(0x4219,0x20), @(0x4219,0x40), @(0x4219,0x80),
             @(0x4218,0x80), @(0x4218,0x40), @(0x4218,0x20), @(0x4218,0x10))
$k = 0
foreach ($b in $buttons) {
    $addr = 0x400 + 10 * 32 + 2 + 2 * $k
    Reg 0x2116 ($addr -band 255); Reg 0x2117 ($addr -shr 8)
    B 0xAD, ($b[0] -band 255), ($b[0] -shr 8), 0x29, $b[1], 0xF0,0x04, 0xA9,0x02, 0x80,0x02, 0xA9,0x01
    B 0x8D,0x18,0x21, 0xA9,0x00, 0x8D,0x19,0x21
    $k++
}
$jmpAt = $c.Count
B 0x4C, 0, 0                                   # jmp loop (patched below)
# the SPC upload runs once before the loop would be reached: put it in front
$upload = New-Object 'Collections.Generic.List[byte]'
$entry = 0x0D
$upload.AddRange([byte[]](
    0xAD,0x40,0x21, 0xC9,0xAA, 0xD0,0xF9,
    0xAD,0x41,0x21, 0xC9,0xBB, 0xD0,0xF2,
    0xA9,0x00, 0x8D,0x42,0x21, 0xA9,0x02, 0x8D,0x43,0x21,
    0xA9,0x01, 0x8D,0x41,0x21, 0xA9,0xCC, 0x8D,0x40,0x21,
    0xCD,0x40,0x21, 0xD0,0xFB,
    0xA2,0x00,
    0xBD,0x00,0xC0, 0x8D,0x41,0x21, 0x8A, 0x8D,0x40,0x21,
    0xCD,0x40,0x21, 0xD0,0xFB,
    0xE8, 0xE0,$spc.Count, 0xD0,0xEC,
    0xA9,$entry, 0x8D,0x42,0x21, 0xA9,0x02, 0x8D,0x43,0x21,
    0x9C,0x41,0x21, 0x8A, 0x18, 0x69,0x02, 0x8D,0x40,0x21))
# code = reset (sei..txs) + SPC upload + the rest (video setup, loop)
$code = $c.ToArray()
$final = New-Object 'Collections.Generic.List[byte]'
$final.AddRange([byte[]]$code[0..4])
$final.AddRange($upload)
$final.AddRange([byte[]]$code[5..($code.Count - 1)])
$target = 0x8000 + $loop + $upload.Count
$final[$jmpAt + $upload.Count + 1] = [byte]($target -band 255)
$final[$jmpAt + $upload.Count + 2] = [byte]($target -shr 8)
if ($final.Count -gt 0x3F00) { throw 'code too large' }
$final.ToArray().CopyTo($rom, 0)
$spc.ToArray().CopyTo($rom, 0x4000)
$rom[0x7F00] = 0x40
[Text.Encoding]::ASCII.GetBytes('ZSNES-N WIN32S TEST ').CopyTo($rom, 0x7FC0)
$rom[0x7FD5] = 0x20; $rom[0x7FD7] = 5; $rom[0x7FD9] = 1
$rom[0x7FDC] = 255; $rom[0x7FDD] = 255
foreach ($v in 0x7FEA, 0x7FEE, 0x7FFA, 0x7FFE) { $rom[$v] = 0x00; $rom[$v + 1] = 0xFF }
$rom[0x7FFC] = 0x00; $rom[0x7FFD] = 0x80
[IO.File]::WriteAllBytes($Output, $rom)
Write-Output "${Output}: $($final.Count) bytes of code, $($spc.Count) bytes of SPC700 program"
