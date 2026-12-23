# Runs a Win32s build on this computer with ZTEST.SFC in its own directory, takes PrintWindow
# screenshots and returns the trace. -Ini adds lines to the [Win32s] section (DirectX=0 forces
# the WinG/GDI front end), -Cfg writes zsnesw.cfg lines (NoDirectX = 1).
param([ValidateSet('137','138','139')][string]$Release = '137', [string]$Out = 'C:\Users\john\work\zsnes-test\host-run',
      [string[]]$Ini = @(), [string[]]$Cfg = @(), [int]$Seconds = 8, [string]$Tag = 'run', [switch]$Gui)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$short = $Release.Substring(1)
$exe = (Resolve-Path "$root/build/win32s/$Release/ZSNES${short}W.EXE").Path
$dir = Join-Path $Out "$Tag-$Release"
if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
New-Item -ItemType Directory -Force $dir | Out-Null
Copy-Item $exe $dir
Copy-Item 'C:\Users\john\work\zsnes-test\ZTEST.SFC' $dir
$name = Split-Path -Leaf $exe
Set-Content -Encoding Ascii (Join-Path $dir ([IO.Path]::ChangeExtension($name, '.INI'))) (@('[Win32s]', 'Trace=1') + $Ini)
if ($Cfg) { Set-Content -Encoding Ascii (Join-Path $dir 'zsnesw.cfg') $Cfg }
$arguments = if ($Gui) { '' } else { 'ZTEST.SFC' }
$p = Start-Process (Join-Path $dir $name) -ArgumentList $arguments -WorkingDirectory $dir -PassThru
try {
    Start-Sleep $Seconds
    & C:\Users\john\work\shot.ps1 -ProcessId $p.Id -Out (Join-Path $Out "$Tag-$Release.png") | Out-Null
} finally {
    if (!$p.HasExited) { $p.Kill(); $p.WaitForExit() }
}
Get-Content (Join-Path $dir '*.LOG') -ErrorAction SilentlyContinue | Where-Object { $_ -match 'front end|video:|sound:|WinG|initwinvideo' } | Select-Object -First 8
