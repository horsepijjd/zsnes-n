# Drags the ZSNES-N window on the host desktop with real mouse input (SendInput) to check that the
# cursor follows and the program stays responsive. The window has no caption: ZSNES moves it while
# the right button is held in the GUI. Every event first checks that ZSNES owns the foreground window;
# the buttons are released at the end. Uses C:\Users\john\work\joy-lock.txt so that no other agent
# injects input at the same time.
param([string]$Exe = "$PSScriptRoot/../../build/win32s/139/ZSNES39W.EXE", [string]$Rom = 'C:\Users\john\work\zsnes-test\ZTEST.SFC',
      [int]$Drags = 20, [string]$Out = 'C:\Users\john\work\zsnes-test\drag', [ValidateSet('Right','LeftGui')][string]$Kind = 'Right')
$ErrorActionPreference = 'Stop'
Add-Type @"
using System; using System.Runtime.InteropServices;
public class DragTest {
  [StructLayout(LayoutKind.Sequential)] struct MOUSEINPUT { public int dx, dy; public uint data, flags, time; public IntPtr extra; }
  [StructLayout(LayoutKind.Sequential)] struct INPUT { public uint type; public MOUSEINPUT mi; }
  [DllImport("user32.dll")] static extern uint SendInput(uint n, INPUT[] i, int size);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
  [DllImport("user32.dll")] public static extern bool IsHungAppWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeout(IntPtr h, uint m, IntPtr w, IntPtr l, uint f, uint t, out IntPtr r);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool AttachThreadInput(uint a, uint b, bool f);
  [DllImport("kernel32.dll")] public static extern uint GetCurrentThreadId();
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, System.Text.StringBuilder s, int n);
  public static string FgTitle() { var s = new System.Text.StringBuilder(256); GetWindowText(GetForegroundWindow(), s, 256); return s.ToString(); }
  public static void Focus(IntPtr h) { uint pid; uint me = GetCurrentThreadId(); uint fg = GetWindowThreadProcessId(GetForegroundWindow(), out pid);
    if (fg != me) AttachThreadInput(me, fg, true); BringWindowToTop(h); SetForegroundWindow(h); if (fg != me) AttachThreadInput(me, fg, false); }
  public struct RECT { public int Left, Top, Right, Bottom; }
  public struct POINT { public int X, Y; }
  public static void Button(uint flags) { INPUT[] i = new INPUT[1]; i[0].type = 0; i[0].mi.flags = flags; SendInput(1, i, Marshal.SizeOf(typeof(INPUT))); }
  public static void Move(int dx, int dy) { INPUT[] i = new INPUT[1]; i[0].type = 0; i[0].mi.dx = dx; i[0].mi.dy = dy; i[0].mi.flags = 1; SendInput(1, i, Marshal.SizeOf(typeof(INPUT))); }
  public static bool Responsive(IntPtr h) { IntPtr r; return SendMessageTimeout(h, 0, IntPtr.Zero, IntPtr.Zero, 2, 2000, out r) != IntPtr.Zero; }
}
"@
$lock = 'C:\Users\john\work\joy-lock.txt'
while (Test-Path $lock) { Write-Host "waiting for $lock"; Start-Sleep 5 }
Set-Content $lock "zsnes-n-win32s drag test $(Get-Date)"
New-Item -ItemType Directory -Force $Out | Out-Null
$dir = Join-Path $Out 'run'; New-Item -ItemType Directory -Force $dir | Out-Null
Copy-Item $Exe $dir -Force; Copy-Item $Rom (Join-Path $dir 'ZTEST.SFC') -Force
$name = Split-Path -Leaf $Exe
Set-Content -Encoding Ascii (Join-Path $dir ([IO.Path]::ChangeExtension($name, '.INI'))) "[Win32s]`r`nTrace=1"
$p = Start-Process (Join-Path $dir $name) -ArgumentList 'ZTEST.SFC' -WorkingDirectory $dir -PassThru
$results = @()
$down = $false
try {
    Start-Sleep 5; $p.Refresh(); $h = $p.MainWindowHandle
    if ($h -eq [IntPtr]::Zero) { throw 'no window' }
    for ($try = 0; $try -lt 5 -and [DragTest]::GetForegroundWindow() -ne $h; $try++) { [DragTest]::Focus($h); Start-Sleep -Milliseconds 500 }
    Start-Sleep 1
    function Check { if ([DragTest]::GetForegroundWindow() -ne $h) { throw "ZSNES lost the foreground to '$([DragTest]::FgTitle())': stopping the input" } }
    $r = New-Object DragTest+RECT; [DragTest]::GetWindowRect($h, [ref]$r) | Out-Null
    # Enter the GUI (Escape through a message: no keyboard injection needed).
    Add-Type -Namespace W -Name M -MemberDefinition '[DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);'
    [W.M]::PostMessage($h, 0x100, [IntPtr]27, [IntPtr]0x00010001) | Out-Null; Start-Sleep -Milliseconds 150; [W.M]::PostMessage($h, 0x101, [IntPtr]27, [IntPtr]([int64]0xC0010001)) | Out-Null
    Start-Sleep 3
    & C:\Users\john\work\shot.ps1 -ProcessId $p.Id -Out (Join-Path $Out 'gui-reminder.png') | Out-Null
    # Dismiss the one-time reminder (it waits for Z and ignores the mouse).
    [W.M]::PostMessage($h, 0x100, [IntPtr]0x5A, [IntPtr]0x002C0001) | Out-Null; Start-Sleep -Milliseconds 150; [W.M]::PostMessage($h, 0x101, [IntPtr]0x5A, [IntPtr]([int64]0xC02C0001)) | Out-Null
    Start-Sleep 2
    & C:\Users\john\work\shot.ps1 -ProcessId $p.Id -Out (Join-Path $Out 'gui.png') | Out-Null
    for ($d = 0; $d -lt $Drags; $d++) {
        Check
        [DragTest]::GetWindowRect($h, [ref]$r) | Out-Null
        $before = $r
        # Grab a point inside the client area (the GUI's empty lower part).
        [DragTest]::SetCursorPos($r.Left + 200, $r.Bottom - 60) | Out-Null; Start-Sleep -Milliseconds 100
        $c0 = New-Object DragTest+POINT; [DragTest]::GetCursorPos([ref]$c0) | Out-Null
        Check; [DragTest]::Button($(if ($Kind -eq 'Right') { 0x0008 } else { 0x0002 })); $down = $true
        Start-Sleep -Milliseconds 150
        $dx = @(150, -150, 0, 120, -120)[$d % 5]; $dy = @(0, 0, 100, -60, 60)[$d % 5]
        for ($s = 0; $s -lt 20; $s++) { Check; [DragTest]::Move([int]($dx / 20), [int]($dy / 20)); Start-Sleep -Milliseconds 20 }
        Start-Sleep -Milliseconds 200
        $c1 = New-Object DragTest+POINT; [DragTest]::GetCursorPos([ref]$c1) | Out-Null
        Check; [DragTest]::Button($(if ($Kind -eq 'Right') { 0x0010 } else { 0x0004 })); $down = $false
        Start-Sleep -Milliseconds 400
        [DragTest]::GetWindowRect($h, [ref]$r) | Out-Null
        $ok = [DragTest]::Responsive($h)
        $line = "drag {0}: cursor moved ({1},{2}), window moved ({3},{4}), responsive {5}" -f $d, ($c1.X - $c0.X), ($c1.Y - $c0.Y), ($r.Left - $before.Left), ($r.Top - $before.Top), $ok
        $results += $line; Write-Host $line
        if (!$ok) { break }
    }
    Start-Sleep 2
    & C:\Users\john\work\shot.ps1 -ProcessId $p.Id -Out (Join-Path $Out 'after.png') | Out-Null
    "responsive after the drags: $([DragTest]::Responsive($h)); hung: $([DragTest]::IsHungAppWindow($h)); process alive: $(!$p.HasExited)"
} finally {
    if ($down) { [DragTest]::Button(0x0010); [DragTest]::Button(0x0004) }
    Remove-Item $lock -ErrorAction SilentlyContinue
    if (!$p.HasExited) { $p.Kill() }
    $results | Set-Content (Join-Path $Out "results-$Kind.txt")
}
