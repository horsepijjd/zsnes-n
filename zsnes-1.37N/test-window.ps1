# Read pixels from the presented Windows client area using GDI.
param([int[]]$Modes = @(0,2,4,5), [switch]$Overscan, [switch]$Interpolation, [switch]$Integer,
      [ValidateSet('None','2xSaI','SuperEagle','Super2xSaI')][string]$Filter = 'None',
      [string]$ClientExe = "$PSScriptRoot/zsnes137n.exe")
$ErrorActionPreference = 'Stop'
if (!('WindowPixels' -as [type])) {
    Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class WindowPixels {
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int left, top, right, bottom; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hwnd, out Rect r);
    [DllImport("user32.dll")] public static extern bool MoveWindow(IntPtr hwnd, int x, int y, int w, int h, bool repaint);
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr hwnd);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr hwnd, IntPtr dc);
    [DllImport("gdi32.dll")] static extern uint GetPixel(IntPtr dc, int x, int y);
    [StructLayout(LayoutKind.Sequential)] struct Point { public int x,y; }
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr w, ref Point p);
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int index);
    public static uint[] Samples(IntPtr w, int x, int y, int dx, int dy, int length) {
        uint[] result = new uint[length];
        IntPtr dc = GetDC(w);
        try { for (int i=0;i<length;i++) result[i] = GetPixel(dc,x+i*dx,y+i*dy); }
        finally { ReleaseDC(w,dc); }
        return result;
    }
    public static string CheckInteger(IntPtr w,int width,int height,int rows,uint[] horizontal,uint[] vertical) {
        int k=Math.Max(1,Math.Min(width/256,height/rows)), repeat=k%2==0?k/2:k;
        int left=(width-256*k)/2, top=(height-rows*k)/2;
        Point origin=new Point();
        ClientToScreen(w,ref origin);
        int screenW=GetSystemMetrics(0), screenH=GetSystemMetrics(1);
        // Compare the horizontal and vertical center lines with the original
        // renderer. Include centered borders and skip areas beyond this monitor.
        int cx=left+(horizontal.Length/2)*repeat, cy=top+(vertical.Length/2)*repeat;
        // Larger-than-monitor windows may be constrained to the work area.
        // Shift the cross by whole tiles to keep its ROM pattern phase.
        int period=16*k;
        while (origin.x+cx>=screenW) cx-=period;
        while (origin.x+cx<0) cx+=period;
        while (origin.y+cy>=screenH) cy-=period;
        while (origin.y+cy<0) cy+=period;
        IntPtr dc=GetDC(w);
        try {
            for (int axis=0;axis<2;axis++) {
                int samples=0;
                for (int i=0;i<(axis==0?width:height);i++) {
                    int x=axis==0?i:cx,y=axis==0?cy:i;
                    if (origin.x+x<0 || origin.y+y<0 || origin.x+x>=screenW || origin.y+y>=screenH) continue;
                    uint want=0;
                    if (x>=left && x<left+256*k && y>=top && y<top+rows*k)
                        want=axis==0?horizontal[(x-left)/repeat]:vertical[(y-top)/repeat];
                    uint got=GetPixel(dc,x,y);
                    if (got!=want) return String.Format("({0},{1}) got {2:X}, expected {3:X} at {4}x. axis {5}, window origin ({6},{7}), cross ({8},{9}), visible desktop {10}x{11}",x,y,got,want,k,axis,origin.x,origin.y,cx,cy,screenW,screenH);
                    samples++;
                }
                if (samples<32) return String.Format("Insufficient visible pixels at origin ({0},{1}), cross ({2},{3})",origin.x,origin.y,cx,cy);
            }
        } finally { ReleaseDC(w,dc); }
        return null;
    }
    public static uint[] Column(IntPtr hwnd, int height, int x) {
        IntPtr dc = GetDC(hwnd);
        try {
            uint[] result = new uint[height];
            for (int y=0; y<height; y++) result[y] = GetPixel(dc,x,y);
            return result;
        } finally { ReleaseDC(hwnd,dc); }
    }
}
'@
}
$dir = New-Item -Type Directory (Join-Path $env:TEMP ("zsnes-window-" + [guid]::NewGuid()))
$exe = (Get-Item -LiteralPath $ClientExe).FullName
$rows = if ($Overscan) { 239 } else { 224 }
try {
    # Mode 0 with one repeating 8x8 tile. Palette entries 1 and 2 give
    # distinct nonblack bands, so cropping or blanking the last row is visible.
    $rom = New-Object byte[] 32768
    for ($i=0;$i -lt 512;$i++) { $rom[$i]=0xea }
    $code = New-Object 'Collections.Generic.List[byte]'
    function Write-Reg([int]$reg,[int]$value) {
        $code.AddRange([byte[]]@(0xa9,$value,0x8d,($reg -band 255),($reg -shr 8)))
    }
    Write-Reg 0x2100 128
    Write-Reg 0x2105 $(if ($Integer) { 5 } else { 0 })
    Write-Reg 0x2107 4
    Write-Reg 0x210b 0
    Write-Reg 0x2115 128
    Write-Reg 0x2116 0
    Write-Reg 0x2117 0
    if ($Integer) {
        # Mode 5 BG1 uses adjacent 4bpp tiles for genuine 512-dot lines.
        foreach ($tile in 0..1) {
            foreach ($line in 0..7) {
                $bits=if ($line % 2) { 85 } else { 170 }
                Write-Reg 0x2118 $bits
                Write-Reg 0x2119 (255-$bits)
            }
            foreach ($line in 0..7) { Write-Reg 0x2118 0; Write-Reg 0x2119 0 }
        }
        Write-Reg 0x212d 1
    } else {
        foreach ($i in 0..7) {
            if (($i % 2) -eq 0) { Write-Reg 0x2118 255; Write-Reg 0x2119 0 }
            else { Write-Reg 0x2118 0; Write-Reg 0x2119 255 }
        }
    }
    Write-Reg 0x2121 0
    foreach ($byte in @(224,3,31,0,0,124)) { Write-Reg 0x2122 $byte }
    Write-Reg 0x212c 1
    if ($Overscan) { Write-Reg 0x2133 4 }
    Write-Reg 0x2100 15
    $code.AddRange([byte[]]@(0x80,0xfe))
    $code.ToArray().CopyTo($rom,0)
    [Text.Encoding]::ASCII.GetBytes('WINDOW EDGE TEST     ').CopyTo($rom,0x7fc0)
    $rom[0x7fd5]=32; $rom[0x7fd7]=5; $rom[0x7fd9]=1
    $rom[0x7fdc]=255; $rom[0x7fdd]=255; $rom[0x7ffd]=128
    [IO.File]::WriteAllBytes((Join-Path $dir 'edge.sfc'),$rom)
    Copy-Item -LiteralPath $exe -Destination (Join-Path $dir 'client.exe')
    $reference=@{}
    if ($Integer) {
        if (!$PSBoundParameters.ContainsKey('Modes')) { $Modes=33..44 }
        if (@($Modes | Where-Object { $_ -lt 33 -or $_ -gt 44 }).Count) { throw 'Integer mode IDs are 33 through 44' }
        $Modes=@(0,3)+$Modes
    }
    foreach ($mode in $Modes) {
        if ($Filter -ne 'None') {
            # Legacy GUI settings store En2xSaI 2241 bytes after GUIRAdd.
            $gui=[IO.File]::ReadAllBytes((Resolve-Path "$PSScriptRoot/../zsnes-1.36N/zguicfgw.dat").Path)
            $gui[2241]=@('None','2xSaI','SuperEagle','Super2xSaI').IndexOf($Filter)
            [IO.File]::WriteAllBytes((Join-Path $dir 'zguicfgw.dat'),$gui)
        }
        Set-Content -Encoding ASCII (Join-Path $dir 'zsnesw.cfg') @("VideoModeWin = $mode", 'Scanlines = 0',"Interpolation = $([int]$Interpolation.IsPresent)")
        $arguments = if ($Integer -and $mode -in 40..43) { 'edge.sfc' } else { "-v $mode edge.sfc" }
        $process = Start-Process (Join-Path $dir 'client.exe') -ArgumentList $arguments -WorkingDirectory $dir.FullName -WindowStyle Hidden -PassThru
        try {
            $sizes=if ($Integer -and ($mode -lt 33 -or $mode -eq 44)) { @(0) } else { @(0,1,2) }
            foreach ($size in $sizes) {
                $width=@(0,431,733)[$size]
                $height=@(0,319,557)[$size]
                $centeredForReadback = $false
                $deadline = (Get-Date).AddSeconds(12)
                do {
                    $process.Refresh()
                    if ($process.HasExited) { throw "Video mode $mode exited with $($process.ExitCode)" }
                    $hwnd=$process.MainWindowHandle
                    $r=New-Object WindowPixels+Rect
                    if ($hwnd -ne [IntPtr]::Zero -and [WindowPixels]::GetClientRect($hwnd,[ref]$r) -and $r.bottom -gt 0) {
                        if ($size -and ($r.right -ne $width -or $r.bottom -ne $height)) {
                            [void][WindowPixels]::MoveWindow($hwnd,32,32,$width,$height,$true)
                        } elseif ($Integer) {
                            if ($mode -lt 33) {
                                $factor=if ($mode -eq 0) {1} else {2}
                                if ($r.right -eq 256*$factor -and $r.bottom -eq $rows*$factor) {
                                    $h=[WindowPixels]::Samples($hwnd,0,[int][math]::Floor($r.bottom/2),1,0,$r.right)
                                    $v=[WindowPixels]::Samples($hwnd,[int]($r.right/2),0,0,1,$r.bottom)
                                    $colors=@($h+$v | Sort-Object -Unique)
                                    if ($colors.Count -eq 2 -and 248 -in $colors -and 16252928 -in $colors) {
                                        if ($factor -eq 2 -and $h[128] -eq $h[129]) { throw 'Fixture did not produce distinct adjacent hi-res dots' }
                                        $reference[$factor]=@($h,$v)
                                        break
                                    }
                                }
                            } else {
                                $expectedW=$width
                                $expectedH=$height
                                if (!$size) {
                                    if ($mode -le 39) { $expectedW=256*($mode-30); $expectedH=$rows*($mode-30) }
                                    elseif ($mode -le 43) { $expectedW=@(1280,1920,2560,3840)[$mode-40]; $expectedH=@(720,1080,1440,2160)[$mode-40] }
                                    else { $expectedW=[WindowPixels]::GetSystemMetrics(0); $expectedH=[WindowPixels]::GetSystemMetrics(1) }
                                }
                                if ($r.right -eq $expectedW -and $r.bottom -eq $expectedH) {
                                    # Bring the center of an oversized preset onto this monitor for GDI readback.
                                    if (!$size -and !$centeredForReadback -and ($expectedW -gt [WindowPixels]::GetSystemMetrics(0) -or $expectedH -gt [WindowPixels]::GetSystemMetrics(1))) {
                                        $x=[Math]::Min(0,[int](([WindowPixels]::GetSystemMetrics(0)-$expectedW)/2))
                                        $y=[Math]::Min(0,[int](([WindowPixels]::GetSystemMetrics(1)-$expectedH)/2))
                                        [void][WindowPixels]::MoveWindow($hwnd,$x,$y,$expectedW,$expectedH,$true)
                                        $centeredForReadback=$true
                                    }
                                    $k=[int][Math]::Floor([Math]::Min([double]$r.right/256,[double]$r.bottom/$rows))
                                    $base=if ($k % 2) {1} else {2}
                                    $errorPixel=[WindowPixels]::CheckInteger($hwnd,$r.right,$r.bottom,$rows,$reference[$base][0],$reference[$base][1])
                                    if (!$errorPixel) { break }
                                }
                            }
                        } else {
                            $column=[WindowPixels]::Column($hwnd,$r.bottom,[int]($r.right/2))
                            $colors=@($column | Sort-Object -Unique)
                            # Both bands must span the entire client area. Read several
                            # complete frames to allow DirectDraw to present after a resize.
                            $red=@($colors | Where-Object { ($_ -band 255) -ge 224 -and ($_ -band 0xffff00) -eq 0 })
                            $blue=@($colors | Where-Object { ($_ -band 0xff0000) -ge 0xe00000 -and ($_ -band 0xffff) -eq 0 })
                            $runs = 1
                            for ($y=1;$y -lt $column.Length;$y++) {
                                if ($column[$y] -ne $column[$y-1]) { $runs++ }
                            }
                            $lastColors = if ($rows % 2) { $blue } else { $red }
                            $edgesMatch = $column[0] -in $blue -and $column[-1] -in $lastColors
                            if ($Interpolation -or $Filter -ne 'None') {
                                # Interpolation blends neighboring stripes. Every visible row
                                # must still contain red or blue, including the final row.
                                $blank=@($colors | Where-Object { ($_ -band 0xff00ff) -eq 0 -or $_ -gt 0xffffff })
                                if ($edgesMatch -and !$blank.Count -and $runs -ge $rows) { break }
                            } elseif ($edgesMatch -and $red.Count -and $blue.Count -and $colors.Count -eq 2 -and $runs -eq $rows) { break }
                        }
                    }
                    if ((Get-Date) -gt $deadline) {
                        if ($Integer) { throw "Integer test mode $mode at $($r.right)x$($r.bottom), pattern $colors, $errorPixel" }
                        if ($column) {
                            $counts=$column | Group-Object | ForEach-Object { "$($_.Name)=$($_.Count)" }
                            $black=for ($line=0;$line -lt $column.Length;$line++) { if ($column[$line] -eq 0) { $line } }
                            if ($column.Length -eq $rows) {
                                $same=for ($line=1;$line -lt $rows;$line++) { if ($column[$line] -eq $column[$line-1]) { $line } }
                                Write-Output ("Repeated native rows at " + ($same -join ', '))
                            }
                            Write-Output ("Pixel counts {0}. Black rows {1}" -f ($counts -join ', '),(($black | Select-Object -First 20) -join ', '))
                        }
                        throw "Mode $mode client $($r.right)x$($r.bottom), size test $size, visible stripes=$runs, colors=$colors, last sampled color=$(if ($column) { $column[-1] })"
                    }
                    Start-Sleep -Milliseconds 100
                } while ($true)
                if ($Integer) { "Mode $mode verified at $($r.right)x$($r.bottom) with $rows lines."; continue }
                "Mode $mode presented $rows SNES lines in a $($r.right)x$($r.bottom) window, including both edges."
            }
        } finally { if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() } }
    }
} finally {
    $resolved=(Resolve-Path -LiteralPath $dir.FullName).Path
    if ((Split-Path $resolved -Parent) -eq (Resolve-Path $env:TEMP).Path -and
        (Split-Path $resolved -Leaf) -match '^zsnes-window-[0-9a-f-]{36}$') {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
