# Exercise the actual Config > Video dialog on the Windows desktop.
param([string]$ClientExe = "$PSScriptRoot/zsnes137n.exe", [string]$Capture, [switch]$Check138Sound)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
if (!('GuiVideoTest' -as [type])) {
    Add-Type @'
using System;
using System.Runtime.InteropServices;
using System.Threading;
public class GuiVideoTest {
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int left,top,right,bottom; }
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr window,out Rect rect);
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int index);
    public static bool Size(IntPtr window,int w,int h) {
        Rect rect;
        return GetClientRect(window,out rect) && rect.right==w && rect.bottom==h;
    }
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr hwnd);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr hwnd, IntPtr dc);
    [DllImport("gdi32.dll")] static extern uint GetPixel(IntPtr dc,int x,int y);
    [DllImport("gdi32.dll")] static extern bool BitBlt(IntPtr dst,int x,int y,int w,int h,IntPtr src,int sx,int sy,int rop);
    public static uint Pixel(IntPtr window,int x,int y) {
        IntPtr dc=GetDC(window);
        try { return GetPixel(dc,x,y); } finally { ReleaseDC(window,dc); }
    }
    public static void ParkMouse(IntPtr window) {
        SendMessage(window,0x8089,IntPtr.Zero,(IntPtr)(80*65536+65));
        Thread.Sleep(150);
    }
    public static void Click(IntPtr window, int x, int y) {
        IntPtr pt = (IntPtr)(y*65536+x);
        SendMessage(window,0x8089,IntPtr.Zero,pt);
        Thread.Sleep(150);
        SendMessage(window,0x8089,(IntPtr)1,pt);
        Thread.Sleep(150);
        SendMessage(window,0x8089,IntPtr.Zero,pt);
        Thread.Sleep(200);
    }
    public static System.Drawing.Bitmap Capture(IntPtr window) {
        var bitmap = new System.Drawing.Bitmap(512,448);
        IntPtr src = GetDC(window);
        try {
            using (var g = System.Drawing.Graphics.FromImage(bitmap)) {
                IntPtr dc = g.GetHdc();
                try {
                    if (!BitBlt(dc,0,0,512,448,src,0,0,0xcc0020)) throw new Exception("Could not read GUI pixels");
                } finally { g.ReleaseHdc(dc); }
            }
        } finally { ReleaseDC(window,src); }
        return bitmap;
    }
}
'@ -ReferencedAssemblies System.Drawing
}
function Wait-Client($process, [int]$width, [int]$height) {
    $deadline=(Get-Date).AddSeconds(12)
    do {
        $process.Refresh()
        if ($process.HasExited -or (Get-Date) -gt $deadline) { throw "Expected a ${width}x${height} emulator window" }
        if ([GuiVideoTest]::Size($process.MainWindowHandle,$width,$height)) { return $process.MainWindowHandle }
        Start-Sleep -Milliseconds 100
    } while ($true)
}
function Open-GuiOptions($window) {
    [GuiVideoTest]::Click($window,208,8)
    [GuiVideoTest]::Click($window,206,31)
}
function Open-About($window) {
    [GuiVideoTest]::Click($window,208,8)
    [GuiVideoTest]::Click($window,206,82)
}
# The holiday choices are in Misc > About > MISC OPTIONS (window at 30,30).
function Open-NOptions($window) {
    Open-About $window
    [GuiVideoTest]::Click($window,175,39)
}
function Assert-HolidayRadios($window, [int]$scale, [int]$santa, [int]$april) {
    [GuiVideoTest]::ParkMouse($window)
    $columns=@(157,175,192)
    foreach ($row in 0,1) {
        $selected=@($santa,$april)[$row]
        $colors=@($columns | ForEach-Object {
            [GuiVideoTest]::Pixel($window,($_*$scale),((58+12*$row)*$scale))
        })
        $empty=$colors[($selected+1)%3]
        if ($empty -ne $colors[($selected+2)%3] -or $colors[$selected] -le $empty -or $colors[$selected] -eq [uint32]::MaxValue) {
            throw "Unexpected Misc Options radio selection in row $row, expected column $selected, got $colors"
        }
    }
}
$dir = New-Item -Type Directory (Join-Path $env:TEMP ("zsnes-gui-video-" + [guid]::NewGuid()))
try {
    Copy-Item -LiteralPath $ClientExe -Destination (Join-Path $dir 'client.exe')
    Copy-Item -LiteralPath "$PSScriptRoot/../zsnes-1.36N/zguicfgw.dat" -Destination $dir.FullName
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = Join-Path $dir 'client.exe'
    $start.Arguments = '-v 3'
    $start.WorkingDirectory = $dir.FullName
    $start.UseShellExecute = $false
    $start.WindowStyle = 'Hidden'
    $start.EnvironmentVariables['ZSNES_TEST_GUI_MOUSE'] = '1'
    $start.EnvironmentVariables['ZSNES_APRIL_FOOLS'] = 'off'
    $p = [Diagnostics.Process]::Start($start)
    try {
        $window = Wait-Client $p 512 448
        Start-Sleep -Milliseconds 750
        [GuiVideoTest]::Click($window,70,8)
        [GuiVideoTest]::Click($window,75,112)
        $bmp = [GuiVideoTest]::Capture($window)
        try {
            if ($Capture) { $bmp.Save($Capture,[Drawing.Imaging.ImageFormat]::Png) }
            # The video-mode list uses bright green text near the top of the dialog.
            $green = 0
            for ($y=50;$y -lt 200;$y+=2) {
                for ($x=60;$x -lt 400;$x+=2) {
                    $pixel=$bmp.GetPixel($x,$y)
                    if ($pixel.G -gt 180 -and $pixel.R -lt 20 -and $pixel.B -lt 20) { $green++ }
                }
            }
            if ($green -lt 100) { throw "Could not identify the Video Config mode list ($green green pixels)" }
            foreach ($y in 446,447) {
                $black = 0
                for ($x=0;$x -lt 512;$x++) {
                    if (($bmp.GetPixel($x,$y).ToArgb() -band 0xffffff) -eq 0) { $black++ }
                }
                if ($black) { throw "Video Config row $y contains $black black pixels" }
            }
            'Video Config passed in 512x448 DR WIN. Both bottom rows were colored across all 512 pixels.'
        } finally { $bmp.Dispose() }
        Open-GuiOptions $window
        [GuiVideoTest]::ParkMouse($window)
        $options=[GuiVideoTest]::Capture($window)
        try {
            if ($Capture) { $options.Save([IO.Path]::ChangeExtension($Capture,'options.png'),[Drawing.Imaging.ImageFormat]::Png) }
            # Compare the identical EFFECT suffix of FIRE EFFECT and SMOKE EFFECT.
            $colors=@{}
            for ($y=0;$y -lt 8;$y++) {
                for ($x=0;$x -lt 36;$x++) {
                    $fire=$options.GetPixel((177+$x)*2,(97+$y)*2).ToArgb()
                    $smoke=$options.GetPixel((183+$x)*2,(107+$y)*2).ToArgb()
                    if ($fire -ne $smoke) { throw "Fire Effect rendering differs from Smoke Effect at $x,$y" }
                    $colors[$fire]=1
                }
            }
            if ($colors.Count -lt 3) { throw 'Fire Effect is missing text or shadow' }
        } finally { $options.Dispose() }
        if ($Check138Sound) { [GuiVideoTest]::Click($window,138,86) }
        Open-NOptions $window
        [GuiVideoTest]::ParkMouse($window)
        $about=[GuiVideoTest]::Capture($window)
        try {
            if ($Capture) { $about.Save([IO.Path]::ChangeExtension($Capture,'about.png'),[Drawing.Imaging.ImageFormat]::Png) }
            foreach ($label in @(@(142,44,4),@(168,44,2),@(182,44,3),@(121,56,5),@(85,68,11))) {
                $pairs=0
                for ($y=$label[1];$y -lt $label[1]+7;$y++) {
                    for ($x=$label[0];$x -lt $label[0]+6*$label[2];$x++) {
                        $fg=$about.GetPixel($x*2,$y*2)
                        $sh=$about.GetPixel(($x+1)*2,($y+1)*2)
                        if ($fg.R -eq 0 -and $fg.B -eq 0 -and $fg.G -gt 170 -and
                            $sh.R -eq 0 -and $sh.B -eq 0 -and $sh.G -in (90..110)) { $pairs++ }
                    }
                }
                if ($pairs -lt $label[2]) { throw "Missing green text or shadow at $label" }
            }
        } finally { $about.Dispose() }
        Assert-HolidayRadios $window 2 0 0
        # Select out of order and click a selected option again.
        $columns=@(157,175,192)
        $april=0
        foreach ($pair in @(@(2,1),@(2,1),@(1,2),@(0,0),@(2,1))) {
            $santa=$pair[0]
            $p.Refresh()
            $oldTitle=$p.MainWindowTitle
            [GuiVideoTest]::Click($window,$columns[$santa],58)
            Assert-HolidayRadios $window 2 $santa $april
            $p.Refresh()
            if ($p.MainWindowTitle -ne $oldTitle) { throw 'Santa selection changed the April Fools setting' }
            $april=$pair[1]
            [GuiVideoTest]::Click($window,$columns[$april],70)
            Assert-HolidayRadios $window 2 $santa $april
            $p.Refresh()
            if (($p.MainWindowTitle -match 'April Fools') -ne ($april -eq 1)) { throw "April Fools setting $april was not applied" }
            [GuiVideoTest]::Click($window,208,8)
            [GuiVideoTest]::Click($window,206,62) # Misc > Save CFG
            if ($Check138Sound) {
                $audioConfig=Get-Content (Join-Path $dir 'zsnesw.cfg')
                foreach ($line in 'Sound = 1','Stereo = 1','SoundRate = 3') {
                    if ($line -notin $audioConfig) { throw "Missing default audio setting $line" }
                }
            }
            $settings=[IO.File]::ReadAllBytes((Join-Path $dir 'zguicfgw.dat'))
            if ($Check138Sound -and $settings[13197] -ne 1) {throw "OLD NETPLAY UI checkbox did not persist"}
            if ($settings.Length -notin 13197,13454,13455 -or $settings[13195] -ne $santa -or $settings[13196] -ne $april) {
                throw "Expected saved holiday settings $santa,$april, got $($settings[-2]),$($settings[-1])"
            }
            Open-NOptions $window
        }
    } finally { if (!$p.HasExited) { $p.Kill(); $p.WaitForExit() } }
    Set-Content (Join-Path $dir 'zsnesw.cfg') 'VideoModeWin = 33' -Encoding Ascii
    $start.Arguments=''
    $p=[Diagnostics.Process]::Start($start)
    try {
        $window = Wait-Client $p 768 672
        Start-Sleep -Milliseconds 500
        Open-NOptions $window
        Assert-HolidayRadios $window 3 2 1
        'Santa and April Fools radio selections are independent, exclusive, and restored after restart.'
        [GuiVideoTest]::Click($window,70,8)
        [GuiVideoTest]::Click($window,75,112)
        [GuiVideoTest]::Click($window,82,58) # 4X INTEGER WIN
        [GuiVideoTest]::Click($window,195,85) # Set
        [GuiVideoTest]::Click($window,128,122) # Acknowledge pre-change dialog
        [void](Wait-Client $p 1024 896)
        [GuiVideoTest]::Click($window,128,122) # Keep the new mode
        [GuiVideoTest]::Click($window,238,5)
        [void](Wait-Client $p ([GuiVideoTest]::GetSystemMetrics(0)) ([GuiVideoTest]::GetSystemMetrics(1)))
        [GuiVideoTest]::Click($window,238,5)
        [void](Wait-Client $p 1024 896)
        [GuiVideoTest]::Click($window,208,8)
        [GuiVideoTest]::Click($window,206,62)
        if (!(Select-String (Join-Path $dir 'zsnesw.cfg') -Pattern '^VideoModeWin = 34$' -Quiet)) {
            throw 'GUI mode selection did not persist'
        }
        'Loaded 3x from configuration, selected 4x in Video Config, toggled desktop fullscreen and saved 4x.'
    } finally { if (!$p.HasExited) { $p.Kill(); $p.WaitForExit() } }
} finally {
    $path=(Resolve-Path -LiteralPath $dir.FullName).Path
    if ((Split-Path $path -Parent) -eq (Resolve-Path $env:TEMP).Path -and (Split-Path $path -Leaf) -match '^zsnes-gui-video-[0-9a-f-]{36}$') {
        Remove-Item -LiteralPath $path -Recurse -Force
    }
}
