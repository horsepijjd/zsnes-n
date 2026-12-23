# Opens the NETPLAY menu of a Win32s build on this computer for every combination of the Misc Options
# netplay kinds (Show Internet/Modem/IPX Netplay in zsnesw.cfg) and saves PrintWindow screenshots
# <Out>\<Tag>-<kinds>-<release>-menu.png (kinds: none, i, m, x, im, ix, mx, imx). With -Reference, a
# ZSNES 1.51 screenshot of its NETPLAY menu (512x448), the "none" menu box must match it pixel for pixel
# (colors within 3 steps).
# Input goes to the program's window only (host-gui.ps1: posted test mouse messages).
param([ValidateSet('137','138','139')][string]$Release = '139', [string]$Out = 'C:\Users\john\work\zsnes-test\host-gui',
      [string]$Tag = 'netmenu', [string]$Reference, [string[]]$Kinds = @('none','i','m','x','im','ix','mx','imx'))
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$failures = 0
foreach ($kind in $Kinds) {
    $cfg = @("ShowInternetNetplay = $([int]$kind.Contains('i'))", "ShowModemNetplay = $([int]$kind.Contains('m'))",
             "ShowIPXNetplay = $([int]$kind.Contains('x'))")
    if ($kind -eq 'none') { $cfg = @('ShowInternetNetplay = 0', 'ShowModemNetplay = 0', 'ShowIPXNetplay = 0') }
    & "$PSScriptRoot/host-gui.ps1" -Release $Release -Out $Out -Tag "$Tag-$kind" -NoReminder -Cfg $cfg `
        -Steps @('wait:1000', '165,8', 'move:250,210', 'wait:600', 'shot:menu') | Out-Null
    $shot = Join-Path $Out "$Tag-$kind-$Release-menu.png"
    "$kind -> $shot"
    if ($kind -eq 'none' -and $Reference) {
        # The menu box and its shadow: GUI x 138..214, y 15..37 (doubled in the 512x448 window).
        $a = [Drawing.Bitmap]::FromFile($shot); $b = [Drawing.Bitmap]::FromFile($Reference)
        try {
            # ZSNES-N's Windows front ends show the GUI one GUI line (two pixels) lower than 1.51, so
            # compare at the best vertical shift.
            $best = $null
            foreach ($shift in -4..4) {
                $diff = 0
                for ($y = 30; $y -lt 76; $y++) { for ($x = 276; $x -lt 430; $x++) {
                    # The two programs' output paths round some colors differently by one step.
                    $p = $a.GetPixel($x, $y + $shift); $q = $b.GetPixel($x, $y)
                    if ([Math]::Abs($p.R - $q.R) -gt 3 -or [Math]::Abs($p.G - $q.G) -gt 3 -or [Math]::Abs($p.B - $q.B) -gt 3) { $diff++ } } }
                if ($null -eq $best -or $diff -lt $best[0]) { $best = @($diff, $shift) }
            }
            if ($best[0]) { "FAIL none: $($best[0]) pixels differ from the ZSNES 1.51 menu (shift $($best[1]))"; $failures++ }
            else { "PASS none: same pixels as the ZSNES 1.51 NETPLAY menu (shift $($best[1]))" }
        } finally { $a.Dispose(); $b.Dispose() }
    }
}
if ($failures) { exit 1 }
