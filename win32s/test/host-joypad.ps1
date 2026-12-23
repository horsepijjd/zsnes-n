# Joypad1 defaults in Misc > About > MISC OPTIONS on this computer (GDI front end, so posted key
# messages reach the key table): chooses MOUSE as the default mode, unticks "keyboard off in MOUSE",
# saves, checks zsnesw.cfg, ticks Use Joypad1, saves, restarts and presses Select (Right Shift) twice
# and Start (Enter) once. Screenshots <Out>\joypad-<release>-*.png show the messages: from mouse mode
# Select gives JOYPAD1 DISABLED., then JOYPAD1 NAVIGATION MODE., and Start GUI KEYBOARD DISABLED.
# Input goes to the program's window only (host-gui.ps1).
param([ValidateSet('137','138','139')][string]$Release = '139', [string]$Out = 'C:\Users\john\work\zsnes-test\host-gui')
$ErrorActionPreference = 'Stop'
$gui = "$PSScriptRoot/host-gui.ps1"
$common = @{ Release = $Release; Out = $Out; Tag = 'joypad'; Ini = @('DirectX=0') }
# About is at 25,20 (MISC OPTIONS button 142..223, 34..45), the options window at 30,30.
& $gui @common -NoReminder -Steps @('wait:800', '208,8', '206,82', 'wait:300', 'shot:about', '180,39', 'wait:400',
    'move:250,215', 'shot:options-default', '119,155', '119,181', 'move:250,215', 'shot:options-mouse',
    '208,8', '206,62', 'wait:800') | Out-Null
$cfg = Get-Content (Join-Path $Out "joypad-$Release\zsnesw.cfg")
foreach ($line in 'Joypad1Mode = 2', 'Joypad1NavigationNoKeyboard = 0', 'Joypad1MouseNoKeyboard = 0') {
    if ($cfg -notcontains $line) { throw "zsnesw.cfg does not have '$line'" }
}
'PASS Misc Options saved Joypad1Mode = 2, Joypad1MouseNoKeyboard = 0'
# GUI Opns (10,20): Use Joypad1 at 22,96. Mouse mode then owns the pointer, so Select (disabled)
# gives it back before Save CFG.
& $gui @common -Keep -Steps @('wait:800', '208,8', '206,32', 'wait:400', '25,99', 'wait:300', 'key:161', 'wait:300',
    '208,8', '206,62', 'wait:800') | Out-Null
& $gui @common -Keep -Steps @('wait:1500', 'key:161', 'shot:restart-select1', 'key:161', 'shot:restart-select2',
    'key:13', 'shot:restart-start') | Out-Null
Get-ChildItem (Join-Path $Out "joypad-$Release-*.png") | ForEach-Object { $_.FullName }
