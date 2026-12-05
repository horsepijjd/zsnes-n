# Mouse input for DOSBox-X GUI tests. Dot-source after dosbox-common.ps1.
# DOSBox-X reads the real host mouse, so this moves the cursor and clicks.
# It refuses to click unless the DOSBox-X window holds the foreground, so the
# input cannot reach another application. Leave the desktop alone while it runs.
if (!('DosBoxMouse' -as [type])) {
    Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class DosBoxMouse {
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint x, uint y, uint d, UIntPtr e);
    [DllImport("user32.dll")] public static extern void keybd_event(byte k, byte s, uint f, UIntPtr e);
    [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint c, uint t);
    public static void Key(byte vk) {
        byte scan = (byte)MapVirtualKey(vk, 0);
        keybd_event(vk, scan, 0, UIntPtr.Zero);
        System.Threading.Thread.Sleep(120);
        keybd_event(vk, scan, 2, UIntPtr.Zero);
        System.Threading.Thread.Sleep(220);
    }
    public static bool Focus(IntPtr h) {
        // Windows lets the process that sent the last input set the foreground.
        // A bare Alt press and release satisfies that without typing anything.
        keybd_event(0x12, 0, 0, UIntPtr.Zero);
        keybd_event(0x12, 0, 2, UIntPtr.Zero);
        ShowWindow(h, 9);
        SetForegroundWindow(h);
        System.Threading.Thread.Sleep(300);
        return GetForegroundWindow() == h;
    }
}
'@
}

# Clicks client pixel (X, Y) of the DOSBox-X window.
function Invoke-WindowClick([Diagnostics.Process]$Process, [int]$X, [int]$Y) {
    $Process.Refresh()
    $handle = $Process.MainWindowHandle
    if ($handle -eq [IntPtr]::Zero) { throw 'DOSBox-X has no window' }
    if (![DosBoxMouse]::Focus($handle)) { throw 'DOSBox-X is not in the foreground. Not clicking.' }
    $point = New-Object DosBoxMouse+POINT
    $point.X = $X
    $point.Y = $Y
    [void][DosBoxMouse]::ClientToScreen($handle, [ref]$point)
    # Approach in steps so relative mouse drivers see the motion.
    for ($i = 4; $i -ge 0; $i--) {
        [void][DosBoxMouse]::SetCursorPos($point.X - 3*$i, $point.Y - 3*$i)
        Start-Sleep -Milliseconds 80
    }
    if ([DosBoxMouse]::GetForegroundWindow() -ne $handle) { throw 'DOSBox-X lost the foreground. Not clicking.' }
    [DosBoxMouse]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 150
    [DosBoxMouse]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 400
}

# Finds the tip of the ZSNES GUI pointer in a window capture.
function Find-GuestPointer([Diagnostics.Process]$Process) {
    Add-Type -AssemblyName System.Drawing
    $file = Join-Path $env:TEMP ('pointer-' + $Process.Id + '.png')
    Save-WindowImage $Process $file
    $image = [Drawing.Bitmap]::FromFile($file)
    try {
        for ($y = 0; $y -lt $image.Height; $y++) {
            for ($x = 0; $x -lt $image.Width; $x++) {
                $c = $image.GetPixel($x, $y)
                if ($c.R -eq 255 -and $c.G -eq 48 -and $c.B -eq 24) { return @($x, $y) }
            }
        }
    } finally { $image.Dispose(); Remove-Item -LiteralPath $file }
    throw 'The ZSNES pointer is not visible'
}

function Move-HostPointer([IntPtr]$Handle, [int]$X, [int]$Y) {
    $point = New-Object DosBoxMouse+POINT
    $point.X = $X
    $point.Y = $Y
    [void][DosBoxMouse]::ClientToScreen($Handle, [ref]$point)
    for ($i = 4; $i -ge 0; $i--) {
        [void][DosBoxMouse]::SetCursorPos($point.X - 3*$i, $point.Y - 3*$i)
        Start-Sleep -Milliseconds 80
    }
    Start-Sleep -Milliseconds 700
}

# ZSNES scales the DOS mouse range, so host and guest positions differ.
# Measures the linear map at two points and returns a click function that
# takes coordinates in the captured 640x480 image.
function New-GuestClicker([Diagnostics.Process]$Process) {
    $Process.Refresh()
    $handle = $Process.MainWindowHandle
    if (![DosBoxMouse]::Focus($handle)) { throw 'DOSBox-X is not in the foreground' }
    Move-HostPointer $handle 200 200
    $a = Find-GuestPointer $Process
    Move-HostPointer $handle 450 380
    $b = Find-GuestPointer $Process
    $sx = ($b[0] - $a[0]) / 250.0
    $sy = ($b[1] - $a[1]) / 180.0
    # GetNewClosure drops the caller's functions, so carry them along.
    $map = @{ Handle = $handle; Process = $Process; Ax = $a[0]; Ay = $a[1]; Sx = $sx; Sy = $sy
              Move = ${function:Move-HostPointer}; Find = ${function:Find-GuestPointer} }
    return {
        param([int]$GuestX, [int]$GuestY)
        if (![DosBoxMouse]::Focus($map.Handle)) { throw 'DOSBox-X is not in the foreground. Not clicking.' }
        # The DOS mouse driver accelerates, so correct the position until the
        # ZSNES pointer sits on the target.
        $hostX = [double](200 + ($GuestX - $map.Ax) / $map.Sx)
        $hostY = [double](200 + ($GuestY - $map.Ay) / $map.Sy)
        for ($try = 0; $try -lt 8; $try++) {
            & $map.Move $map.Handle ([int]$hostX) ([int]$hostY)
            $at = & $map.Find $map.Process
            $dx = $GuestX - $at[0]
            $dy = $GuestY - $at[1]
            if ([Math]::Abs($dx) -le 2 -and [Math]::Abs($dy) -le 2) { break }
            $hostX += $dx / $map.Sx
            $hostY += $dy / $map.Sy
        }
        if ([Math]::Abs($dx) -gt 4 -or [Math]::Abs($dy) -gt 4) { throw "Pointer stopped at $($at -join ','), not $GuestX,$GuestY" }
        if ([DosBoxMouse]::GetForegroundWindow() -ne $map.Handle) { throw 'DOSBox-X lost the foreground. Not clicking.' }
        [DosBoxMouse]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
        [DosBoxMouse]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 500
    }.GetNewClosure()
}

# Types digits, dots, Enter ("`n") and Backspace ("`b") into DOSBox-X.
# Real key events cancel a running AUTOTYPE, so use this after any click.
function Send-GuestText([Diagnostics.Process]$Process, [string]$Text) {
    $Process.Refresh()
    $handle = $Process.MainWindowHandle
    foreach ($code in [Text.Encoding]::ASCII.GetBytes($Text)) {
        if ([DosBoxMouse]::GetForegroundWindow() -ne $handle -and ![DosBoxMouse]::Focus($handle)) {
            throw 'DOSBox-X is not in the foreground. Not typing.'
        }
        if ($code -eq 46) { $vk = 0xBE } elseif ($code -eq 10) { $vk = 0x0D } elseif ($code -eq 8) { $vk = 0x08 }
        elseif ($code -ge 48 -and $code -le 57) { $vk = $code }
        else { throw "Cannot type character $code" }
        [DosBoxMouse]::Key([byte]$vk)
    }
}
