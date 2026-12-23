# Starts a Win32s build in the GUI on this computer with the GUI test mouse (ZSNES_TEST_GUI_MOUSE,
# message 0x8089: wParam = left button, lParam = y * 65536 + x in GUI pixels) and runs -Steps:
# "x,y" clicks there, "move:x,y" moves the pointer there, "key:<vk>" sends a key, "shot:<name>" takes a PrintWindow screenshot,
# "wait:<ms>" waits. The trace and zsnesw.cfg are copied to -Out.
param([ValidateSet('137','138','139')][string]$Release = '139', [string]$Out = 'C:\Users\john\work\zsnes-test\host-gui',
      [string[]]$Steps = @(), [string[]]$Ini = @(), [string[]]$Cfg = @(), [string]$Tag = 'gui', [switch]$Keep,
      [switch]$NoReminder, [string]$Exe)
# -Exe runs another Windows client (the windows-x86-modern MSVC build, for example) instead of build\win32s.
# -NoReminder starts with the release's zguicfgw.dat, so the one-time reminder (press Z) is not shown.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$short = $Release.Substring(1)
$exe = if ($Exe) { (Resolve-Path $Exe).Path } else { (Resolve-Path "$root/build/win32s/$Release/ZSNES${short}W.EXE").Path }
$dir = Join-Path $Out "$Tag-$Release"
if (!$Keep -and (Test-Path $dir)) { Remove-Item -Recurse -Force $dir }
New-Item -ItemType Directory -Force $dir | Out-Null
Copy-Item $exe $dir -Force
$name = Split-Path -Leaf $exe
Set-Content -Encoding Ascii (Join-Path $dir ([IO.Path]::ChangeExtension($name, '.INI'))) (@('[Win32s]', 'Trace=1') + $Ini + @('[Environment]', 'ZSNES_TEST_GUI_MOUSE=1'))
if ($Cfg) { Set-Content -Encoding Ascii (Join-Path $dir 'zsnesw.cfg') $Cfg }
if ($NoReminder) { Copy-Item "$root/zsnes-1.$($short)N/zguicfgw.dat" $dir -Force -ErrorAction SilentlyContinue
                   if (!(Test-Path "$dir/zguicfgw.dat")) { Copy-Item "$root/zsnes-1.38N/zguicfgw.dat" $dir -Force } }
Add-Type @"
using System; using System.Runtime.InteropServices;
public class ZG { [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
[DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l); }
"@
# The MSVC build reads the test mouse switch from its environment, the Win32s build from the INI file.
$env:ZSNES_TEST_GUI_MOUSE = '1'
$p = Start-Process (Join-Path $dir $name) -WorkingDirectory $dir -PassThru
Remove-Item Env:ZSNES_TEST_GUI_MOUSE
try {
    Start-Sleep 4
    $p.Refresh()
    $h = $p.MainWindowHandle
    foreach ($step in $Steps) {
        if ($step -match '^shot:(.+)$') {
            & C:\Users\john\work\shot.ps1 -ProcessId $p.Id -Out (Join-Path $Out "$Tag-$Release-$($Matches[1]).png") | Out-Null
        } elseif ($step -match '^wait:(\d+)$') {
            Start-Sleep -Milliseconds ([int]$Matches[1])
        } elseif ($step -match '^key:(\d+)$') {
            [ZG]::PostMessage($h, 0x100, [IntPtr][int]$Matches[1], [IntPtr]0) | Out-Null; Start-Sleep -Milliseconds 200
            [ZG]::PostMessage($h, 0x101, [IntPtr][int]$Matches[1], [IntPtr]0) | Out-Null; Start-Sleep -Milliseconds 400
        } elseif ($step -match '^move:(\d+),(\d+)$') {
            $pt = [IntPtr]([int]$Matches[2] * 65536 + [int]$Matches[1])
            [ZG]::SendMessage($h, 0x8089, [IntPtr]0, $pt) | Out-Null; Start-Sleep -Milliseconds 400
        } elseif ($step -match '^(\d+),(\d+)$') {
            $pt = [IntPtr]([int]$Matches[2] * 65536 + [int]$Matches[1])
            [ZG]::SendMessage($h, 0x8089, [IntPtr]0, $pt) | Out-Null; Start-Sleep -Milliseconds 250
            [ZG]::SendMessage($h, 0x8089, [IntPtr]1, $pt) | Out-Null; Start-Sleep -Milliseconds 250
            [ZG]::SendMessage($h, 0x8089, [IntPtr]0, $pt) | Out-Null; Start-Sleep -Milliseconds 500
        }
    }
} finally {
    if (!$p.HasExited) { $p.CloseMainWindow() | Out-Null; Start-Sleep 2 }
    if (!$p.HasExited) { $p.Kill(); $p.WaitForExit() }
}
Get-Content (Join-Path $dir '*.LOG') -ErrorAction SilentlyContinue | Where-Object { $_ -match 'front end' } | Select-Object -First 3
