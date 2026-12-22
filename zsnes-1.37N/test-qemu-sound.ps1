# Plays the SPC700 test tone on sound cards emulated by QEMU under FreeDOS
# and checks QEMU's WAV recording. This covers the PCI drivers (AC97, Intel
# HD Audio, ES1370) that DOSBox-X does not emulate, plus QEMU's ISA cards.
#
# QEMU runs through WSL on Windows, or directly when this script runs on
# Linux. -FreeDos is the FreeDOS 1.4 LiteUSB image (FD14LITE.img). The
# script boots a copy whose FDAUTO.BAT runs the client from a second disk
# built by QEMU from a host directory, then powers off. mtools edits the
# copy. Pass -Qemu and -Mtools when the tools are not on PATH, and
# -LibraryPath and -QemuData (passed as -L) for an unpacked QEMU.
#
#   .\zsnes-1.37N\test-qemu-sound.ps1 -Exe build\dos\zs139cw.exe -FreeDos ~/freedos/FD14LITE.img
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$FreeDos,
    [string]$Qemu = 'qemu-system-x86_64',
    [string]$Mtools = '',
    [string]$LibraryPath = '',
    [string]$QemuData = '',
    [ValidateSet('AC97','HDA','ES1370','WSS','GUS','SB16')][string[]]$Card = @('AC97','HDA','ES1370'),
    [ValidateRange(0,6)][int[]]$Rate = @(0,1,2,3,4,5,6),
    [int]$Frames = 180,
    [switch]$Jemm,
    [switch]$NoKvm,
    [string]$OutDir
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/sound-common.ps1"
$onWindows = $env:OS -eq 'Windows_NT'
$Exe = (Resolve-Path -LiteralPath $Exe).Path
if (!$OutDir) { $OutDir = Join-Path ([IO.Path]::GetTempPath()) ('zsnes-qemu-' + [guid]::NewGuid()) }
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path -LiteralPath $OutDir).Path

function ConvertTo-UnixPath([string]$Path) {
    if (!$onWindows) { return $Path }
    $full = [IO.Path]::GetFullPath($Path)
    return '/mnt/' + $full.Substring(0,1).ToLower() + $full.Substring(2).Replace('\','/')
}

# Runs a shell command line in WSL or locally.
function Invoke-Unix([string]$Command) {
    # QEMU warns on stderr, for example about the unused recording voice.
    $ErrorActionPreference = 'Continue'
    if ($onWindows) {
        $output = & wsl.exe -e sh -c $Command 2>&1
    } else {
        $output = & sh -c $Command 2>&1
    }
    $code = $LASTEXITCODE
    $output | ForEach-Object { "$_" -replace "`0", '' }
    $global:LASTEXITCODE = $code
}

function Quote([string]$s) { return "'" + $s.Replace("'", "'\''") + "'" }

$mt = if ($Mtools) { $Mtools.TrimEnd('/') + '/' } else { '' }
$env_ = "MTOOLS_SKIP_CHECK=1"
if ($LibraryPath) { $env_ += " LD_LIBRARY_PATH=$(Quote $LibraryPath)" }
$image = if ($FreeDos.StartsWith('~') -or $FreeDos.StartsWith('/')) { $FreeDos } else { ConvertTo-UnixPath (Resolve-Path -LiteralPath $FreeDos).Path }
$cards = @{
    AC97   = @{ Device = '-device AC97,audiodev=a0' }
    HDA    = @{ Device = '-device intel-hda -device hda-output,audiodev=a0' }
    ES1370 = @{ Device = '-device ES1370,audiodev=a0' }
    # QEMU puts the codec at iobase. A WSS card has it 4 ports above 530h.
    WSS    = @{ Device = '-device cs4231a,audiodev=a0,iobase=0x534,irq=9,dma=3'; Id = 5 }
    GUS    = @{ Device = '-device gus,audiodev=a0,iobase=0x240,irq=7,dma=3'; Id = 4; Env = 'SET ULTRASND=240,3,3,7,7' }
    SB16   = @{ Device = '-device sb16,audiodev=a0,iobase=0x220,irq=5,dma=1,dma16=5'; Id = 0; Env = 'SET BLASTER=A220 I5 D1 H5 T6' }
}
$rates = 8000,11025,22050,44100,16000,32000,48000
$rom = New-ToneRom
$results = @()
$failed = 0
foreach ($name in $Card) {
    foreach ($r in $Rate) {
        $dir = Join-Path $OutDir "$name-$r"
        $disk = Join-Path $dir 'disk'
        New-Item -ItemType Directory -Force $disk | Out-Null
        Copy-Item -LiteralPath $Exe -Destination (Join-Path $disk 'ZSNES.EXE')
        [IO.File]::WriteAllBytes((Join-Path $disk 'TONE.SFC'), $rom)
        $id = if ($null -ne $cards[$name].Id) { $cards[$name].Id } else { 1 }
        Set-Content -Encoding ASCII -LiteralPath (Join-Path $disk 'ZSNES.CFG') -Value @(
            'Sound = 1', "SoundRate = $r", 'Stereo = 1', 'GUIDisable = 1', 'EnterSkip = 1',
            "SoundDevice = $id", 'Volume = 100', 'SaveDirectory = D:\')
        $auto = @('@echo off', 'SET DOSDIR=C:\FREEDOS', 'SET PATH=%DOSDIR%\BIN', "SET ZSNES_SOUND_TEST_FRAMES=$Frames")
        if ($cards[$name].Env) { $auto += $cards[$name].Env }
        $auto += @('D:', 'ZSNES.EXE TONE.SFC > RUN.TXT', 'C:\FREEDOS\BIN\FDAPM POWEROFF')
        Set-Content -Encoding ASCII -LiteralPath (Join-Path $dir 'FDAUTO.BAT') -Value $auto
        $memory = if ($Jemm) { 'DEVICE=\FREEDOS\BIN\JEMMEX.EXE NOEMS' } else { 'DEVICE=\FREEDOS\BIN\HIMEMX.EXE' }
        Set-Content -Encoding ASCII -LiteralPath (Join-Path $dir 'FDCONFIG.SYS') -Value @(
            'LASTDRIVE=Z', 'FILES=40', 'BUFFERS=20', 'DOS=HIGH', $memory,
            'SHELL=\COMMAND.COM \FREEDOS\BIN /E:2048 /P=\FDAUTO.BAT')

        $u = ConvertTo-UnixPath $dir
        $boot = "$u/boot.img"
        $wave = "$u/out.wav"
        $qemuCmd = "$env_ timeout 180 $(Quote $Qemu) -machine pc -m 64 -display none -nic none -no-reboot " +
            "$(if ($QemuData) { "-L $(Quote $QemuData) " })-enable-kvm -cpu host -drive file=$(Quote $boot),format=raw,if=ide,index=0 " +
            "-drive file=fat:rw:$(Quote "$u/disk"),format=raw,if=ide,index=1 " +
            "-audiodev wav,id=a0,path=$(Quote $wave) $($cards[$name].Device)"
        $script = @(
            'set -e',
            "cp $(Quote $image) $(Quote $boot)",
            "$env_ ${mt}mcopy -o -i $(Quote $boot)@@32256 $(Quote "$u/FDAUTO.BAT") ::/FDAUTO.BAT",
            "$env_ ${mt}mcopy -o -i $(Quote $boot)@@32256 $(Quote "$u/FDCONFIG.SYS") ::/FDCONFIG.SYS",
            # KVM needs the host to allow nested virtualization; fall back to TCG.
            "if [ -w /dev/kvm ] && [ $(if ($NoKvm) {1} else {0}) = 0 ]; then $qemuCmd; else $($qemuCmd.Replace('-enable-kvm -cpu host ', '-cpu pentium3 ')); fi"
        ) -join "`n"
        Invoke-Unix $script | Set-Content -LiteralPath (Join-Path $dir 'qemu.log')
        $report = @{}
        $reportPath = Join-Path $disk 'SNDTEST.TXT'
        if (Test-Path -LiteralPath $reportPath) {
            foreach ($line in Get-Content -LiteralPath $reportPath) { $k, $v = $line -split '=', 2; $report[$k] = $v }
        }
        $wavePath = Join-Path $dir 'out.wav'
        $m = if (Test-Path -LiteralPath $wavePath) { Measure-Wave $wavePath } else { [pscustomobject]@{ Rms = 0; Hz = 0; Seconds = 0 } }
        # The tone must last for most of the run, so dropouts and stalls fail.
        # QEMU paces some cards by host time: Mpxplay 1.68 playing an exact
        # 1 kHz WAV on its AC97 records at 966 Hz, hence the 5% tolerance.
        $ok = $m.Rms -gt 500 -and [math]::Abs($m.Hz - $ToneHz) -lt 50 -and $m.Seconds -ge $Frames / 60 * 0.8
        if (!$ok) { $failed++ }
        $results += [pscustomobject]@{
            Card = $name; Rate = $rates[$r]; Driver = $report['card']; CardRate = $report['rate']
            Render = $report['render']; Hz = $m.Hz; Rms = [int]$m.Rms; Seconds = $m.Seconds; Result = if ($ok) { 'PASS' } else { 'FAIL' }
        }
        $results[-1] | Format-Table -HideTableHeaders | Out-String | Write-Host -NoNewline
    }
}
$results | Format-Table -AutoSize
Write-Host "Results and recordings: $OutDir"
if ($failed) { throw "$failed sound case(s) failed" }
