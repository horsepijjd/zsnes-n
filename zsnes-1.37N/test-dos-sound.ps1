# Plays a 1 kHz SPC700 test tone through each DOS sound output under
# DOSBox-X and checks the recorded audio. DX-CAPTURE /A records DOSBox-X's
# mixer to a WAV file. ZSNES_SOUND_TEST_FRAMES makes the client exit after
# a fixed number of frames and write SNDTEST.TXT with the rates it used.
#
#   .\zsnes-1.37N\test-dos-sound.ps1 -Exe build\dos\zs139cw.exe -DosBoxExe <dosbox-x.exe>
#
# -Device selects outputs by name: SB16, Speaker, LPT, GUS, WSS.
# -Rate selects SoundRate values (0-6). Every device is tested at every
# rate by default.
param(
    [Parameter(Mandatory)][string]$Exe,
    [string]$DosBoxExe,
    [ValidateSet('SB16','Speaker','LPT','GUS','WSS')][string[]]$Device = @('SB16','Speaker','LPT','GUS','WSS'),
    [ValidateRange(0,6)][int[]]$Rate = @(0,1,2,3,4,5,6),
    [int]$Frames = 180,
    [string]$OutDir
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/dosbox-common.ps1"
. "$PSScriptRoot/sound-common.ps1"
$box = Find-DosBox $DosBoxExe
$Exe = (Resolve-Path -LiteralPath $Exe).Path
if (!$OutDir) { $OutDir = Join-Path ([IO.Path]::GetTempPath()) ('zsnes-sound-' + [guid]::NewGuid()) }
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path -LiteralPath $OutDir).Path

$devices = @{
    SB16    = @{ Id = 0; Extra = @('[sblaster]','sbtype=sb16','sbbase=220','irq=7','dma=1','hdma=5') }
    Speaker = @{ Id = 2; Extra = @('[sblaster]','sbtype=none','[speaker]','pcspeaker=true') }
    LPT     = @{ Id = 3; Extra = @('[sblaster]','sbtype=none','[speaker]','disney=true','[parallel]','parallel1=disabled') }
    GUS     = @{ Id = 4; Extra = @('[sblaster]','sbtype=none','[gus]','gus=true','gusbase=240','gusirq=5','gusdma=3') }
    WSS     = @{ Id = 5; Extra = @('[sblaster]','sbtype=none','[wss]','wss=true','wssbase=530','irq=7','dma=3') }
}
$rates = 8000,11025,22050,44100,16000,32000,48000
$rom = New-ToneRom
$results = @()
$failed = 0
foreach ($name in $Device) {
    foreach ($r in $Rate) {
        $dir = Join-Path $OutDir "$name-$r"
        New-Item -ItemType Directory -Force (Join-Path $dir 'capture') | Out-Null
        Copy-Item -LiteralPath $Exe -Destination (Join-Path $dir 'ZSNES.EXE')
        $cwsdpmi = Join-Path (Split-Path $Exe) 'CWSDPMI.EXE'
        if (Test-Path -LiteralPath $cwsdpmi) { Copy-Item -LiteralPath $cwsdpmi -Destination $dir }
        [IO.File]::WriteAllBytes((Join-Path $dir 'TONE.SFC'), $rom)
        Set-Content -Encoding ASCII -LiteralPath (Join-Path $dir 'ZSNES.CFG') -Value @(
            'Sound = 1', "SoundRate = $r", 'Stereo = 1', 'GUIDisable = 1', 'EnterSkip = 1',
            "SoundDevice = $($devices[$name].Id)", 'Volume = 100', 'SaveDirectory = C:\')
        $extra = @('[dosbox]',"captures=$(Join-Path $dir 'capture')",'[mixer]','rate=48000') + $devices[$name].Extra
        $config = New-DosBoxConfig -Directory $dir -Extra $extra -Environment @{ ZSNES_SOUND_TEST_FRAMES = $Frames } `
            -Commands @('DX-CAPTURE /A ZSNES.EXE TONE.SFC > RUN.TXT')
        $process = Start-DosBox $box $config
        if (!$process.WaitForExit(120000)) { $process.Kill(); throw "$name at $($rates[$r]) Hz did not exit" }
        $wave = Get-ChildItem -LiteralPath (Join-Path $dir 'capture') -Filter *.wav | Select-Object -First 1
        $report = @{}
        $reportPath = Join-Path $dir 'SNDTEST.TXT'
        if (Test-Path -LiteralPath $reportPath) {
            foreach ($line in Get-Content -LiteralPath $reportPath) { $k, $v = $line -split '=', 2; $report[$k] = $v }
        }
        $m = if ($wave) { Measure-Wave $wave.FullName } else { [pscustomobject]@{ Rms = 0; Hz = 0; Seconds = 0 } }
        # The tone must last for most of the run, so dropouts and stalls fail.
        $ok = $m.Rms -gt 500 -and [math]::Abs($m.Hz - $ToneHz) -lt 10 -and $m.Seconds -ge $Frames / 60 * 0.8
        if (!$ok) { $failed++ }
        $results += [pscustomobject]@{
            Device = $name; Rate = $rates[$r]; Card = $report['rate']; Render = $report['render']
            Hz = $m.Hz; Rms = [int]$m.Rms; Seconds = $m.Seconds; Result = if ($ok) { 'PASS' } else { 'FAIL' }
        }
        $results[-1] | Format-Table -HideTableHeaders | Out-String | Write-Host -NoNewline
    }
}
$results | Format-Table -AutoSize
Write-Host "Results and captures: $OutDir"
if ($failed) { throw "$failed sound case(s) failed" }
