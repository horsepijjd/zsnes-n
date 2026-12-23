# Misc > About > MISC OPTIONS (the ZSNES-N OPTIONS window) in a DOS client under DOSBox-X, driven by
# DOSBox-X's AUTOTYPE only, so nothing reaches the host desktop:
#  1. Opens the window with M from the About box, presses O (Joypad1 default mode MOUSE), U (keyboard
#     stays on in mouse mode) and A (Don't Autodetect Sound), closes it and saves with Misc > Save CFG.
#     Prints the ZSNES-N lines of zsnes.cfg and checks them.
#  2. Restarts, ticks Misc > GUI Opns > Use Joypad1 (U) and presses Select (Right Shift) twice: Joypad1
#     starts in mouse mode, so the messages are JOYPAD1 DISABLED. and JOYPAD1 NAVIGATION MODE.
# Screenshots: <ScreenshotDir>\<Tag>-*.png.
param([string]$Exe = "$PSScriptRoot/../build/dos/zs137cw.exe", [string]$ScreenshotDir = "$PSScriptRoot/../screenshots/dos",
      [string]$DosBoxExe, [string]$Tag = 'nopts')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/dosbox-common.ps1"
New-Item -Type Directory -Force $ScreenshotDir | Out-Null
$dosbox = Find-DosBox $DosBoxExe
$dir = Join-Path $env:TEMP ('zsnes-dos-nopts-' + [guid]::NewGuid())
New-Item -Type Directory $dir | Out-Null
Copy-Item $Exe (Join-Path $dir 'ZSNESN.EXE')
# zsnes.cfg lines end at a carriage return.
[IO.File]::WriteAllText((Join-Path $dir 'zsnes.cfg'), "SaveDirectory = C:\`r`n")
function Shot([Diagnostics.Process]$box, [string]$name) { Save-WindowImage $box (Join-Path $ScreenshotDir "$Tag-$name.png") }
# Length in characters of the GUI message at the bottom (GUI rows 204..218, 6 pixels a character; 0 = none).
function MessageLength([string]$file) {
    Add-Type -AssemblyName System.Drawing
    $image = [Drawing.Bitmap]::FromFile($file)
    try {
        $left = 999; $right = -1
        for ($gy = 204; $gy -lt 219; $gy++) { for ($gx = 0; $gx -lt 256; $gx++) {
            $c = $image.GetPixel(64 + 2 * $gx + 1, 16 + 2 * $gy + 1)
            if ([Math]::Min($c.R, [Math]::Min($c.G, $c.B)) -gt 150) { $left = [Math]::Min($left, $gx); $right = [Math]::Max($right, $gx) } } }
        if ($right -lt 0) { return 0 }
        return [int][Math]::Round(($right - $left + 2) / 6.0)
    } finally { $image.Dispose() }
}
# AUTOTYPE: the first key after 7 s, then one every 2 s. Shots are taken between keys.
function Run([string[]]$keys, [hashtable]$shots, [int]$seconds) {
    $config = New-DosBoxConfig $dir @("AUTOTYPE -w 7 -p 2 $($keys -join ' ')", 'ZSNESN.EXE')
    $box = Start-DosBox $dosbox $config
    $start = Get-Date
    Write-Host "started DOSBox-X $($box.Id): $($keys -join ' ')"
    try {
        foreach ($at in ($shots.Keys | Sort-Object)) {
            $wait = $at - ((Get-Date) - $start).TotalSeconds
            if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
            Shot $box $shots[$at]
        }
        $wait = $seconds - ((Get-Date) - $start).TotalSeconds
        if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
    } finally {
        if (!$box.HasExited) { $box.Kill() }
        Start-Sleep 1
    }
}
try {
    # z (reminder) 7 s; Right x4 to MISC 9-15; Down x5 to ABOUT 17-25; Enter 27; M 29; O 31; U 33; A 35;
    # Escape x2 37-39 (back to the MISC menu at ABOUT); Up to SAVE CFG 41; Enter 43.
    Run @('z','right','right','right','right','down','down','down','down','down','enter','m','o','u','a','esc','esc','up','enter') `
        @{ 29.0 = '1-about'; 31.0 = '2-options'; 37.0 = '3-options-set' } 48
    $cfg = Get-Content (Join-Path $dir 'zsnes.cfg')
    $cfg | Where-Object { $_ -match 'Netplay|Autodetect|Joypad1' }
    foreach ($line in 'Joypad1Mode = 2', 'Joypad1NavigationNoKeyboard = 0', 'Joypad1MouseNoKeyboard = 0', 'NoSoundAutodetect = 1') {
        if ($cfg -notcontains $line) { throw "zsnes.cfg does not have '$line'" }
    }
    'PASS Misc Options saved in zsnes.cfg'
    # Right x4 to MISC 7-13; Down to GUI OPNS 15; Enter 17; U (Use Joypad1) 19; Right Shift 21 and 23.
    # DOSBox-X and ZSNES take a few seconds to start, so sample the messages from 19 to 30 s.
    $samples = @{}
    foreach ($i in 0..22) { $samples[19 + $i / 2.0] = ('sample-{0:D2}' -f $i) }
    Run @('right','right','right','right','down','enter','u','rshift','rshift') $samples 31
    $messages = @()
    foreach ($i in 0..22) {
        $file = Join-Path $ScreenshotDir ('{0}-sample-{1:D2}.png' -f $Tag, $i)
        $length = MessageLength $file
        if ($length -and ($messages.Count -eq 0 -or $messages[-1][0] -ne $length)) { $messages += ,@($length, $file) }
    }
    $kept = $messages | ForEach-Object { $_[1] }
    Get-ChildItem (Join-Path $ScreenshotDir "$Tag-sample-*.png") | Where-Object { $kept -notcontains $_.FullName } | Remove-Item
    # JOYPAD1 DISABLED. is 17 characters, JOYPAD1 NAVIGATION MODE. 24 (JOYPAD1 MOUSE MODE. would be 19).
    $lengths = $messages | ForEach-Object { $_[0] }
    if (($lengths -join ',') -ne '17,24') { throw "Select messages had $($lengths -join ', ') characters, not 17 (JOYPAD1 DISABLED.) then 24 (JOYPAD1 NAVIGATION MODE.)" }
    Move-Item -Force $messages[0][1] (Join-Path $ScreenshotDir "$Tag-5-select-disabled.png")
    Move-Item -Force $messages[1][1] (Join-Path $ScreenshotDir "$Tag-6-select-navigation.png")
    'PASS Joypad1 started in the default MOUSE mode: Select gave JOYPAD1 DISABLED., then JOYPAD1 NAVIGATION MODE.'
    'Screenshots: ' + (Join-Path $ScreenshotDir "$Tag-*.png")
} finally {
    Remove-Item -Recurse -Force $dir -ErrorAction SilentlyContinue
}
