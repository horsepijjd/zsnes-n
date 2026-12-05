# Shared helpers for running DOS clients under DOSBox-X. Dot-source this file.
# DOSBox-X needs the slirp NE2000 backend, which the MinGW builds include.
$script:DosTools = Join-Path $PSScriptRoot '../DOS_TESTING_STUFF'

function Find-DosBox([string]$Path) {
    if ($Path) { return (Get-Item -LiteralPath $Path -ErrorAction Stop).FullName }
    $portable = Join-Path $script:DosTools 'dosbox-x-mingw64/mingw-build/mingw/dosbox-x.exe'
    if (Test-Path -LiteralPath $portable -PathType Leaf) { return (Get-Item -LiteralPath $portable).FullName }
    throw 'DOSBox-X with slirp networking was not found. Pass -DosBoxExe with a MinGW DOSBox-X build.'
}

# Writes a DOSBox-X configuration that mounts $Directory as C:, loads the
# NE2000 packet driver and Watt-32 configuration, and runs $Commands.
# The guest reaches the host's loopback interface at 10.0.2.2. -Extra adds
# configuration sections, such as [ipx] or [serial], before [autoexec].
function New-DosBoxConfig([string]$Directory, [string[]]$Commands, [hashtable]$Environment = @{},
                          [string]$Mac = 'AC:DE:48:88:99:AB', [switch]$Network,
                          [string[]]$Extra = @(), [string]$PacketDriver) {
    if ($Network) {
        if (!$PacketDriver) { $PacketDriver = Join-Path $script:DosTools 'NE2000.COM' }
        if (!(Test-Path -LiteralPath $PacketDriver -PathType Leaf)) {
            throw 'Pass -PacketDriver pointing to the DOS NE2000 packet driver (NE2000.COM).'
        }
        Copy-Item -LiteralPath $PacketDriver -Destination (Join-Path $Directory 'NE2000.COM')
        Set-Content -Encoding ASCII -LiteralPath (Join-Path $Directory 'WATTCP.CFG') -Value @(
            'my_ip = 10.0.2.15', 'netmask = 255.255.255.0', 'gateway = 10.0.2.2', 'nameserver = 10.0.2.3')
    }
    $lines = @('[sdl]','autolock=false','priority=normal,normal','output=surface','[dosbox]','memsize=64','[cpu]',"core=$(if ($env:ZSNES_DOSBOX_CORE) {$env:ZSNES_DOSBOX_CORE} else {'dynamic'})",'cputype=pentium_mmx','cycles=max',
               '[render]','aspect=false')
    $lines += $Extra
    $lines += @('[ne2000]',"ne2000=$(if ($Network) {'true'} else {'false'})",'nicbase=300','nicirq=3',
               "macaddr=$Mac",'backend=slirp','[log]',"logfile=$(Join-Path $Directory 'DOSBOX.LOG')")
    # ZSNES_DOSBOX_LOG=1 adds CPU, BIOS and DOS call logging for crash analysis.
    if ($env:ZSNES_DOSBOX_LOG) { $lines += @('cpu=true','bios=true','exec=true','dosmisc=true','misc=true') }
    $lines += @('[autoexec]',
               "mount c `"$Directory`"",'c:')
    if ($Network) { $lines += @('NE2000 0x60 3 0x300 > NE2000.TXT','set WATTCP.CFG=C:\') }
    foreach ($name in $Environment.Keys) { $lines += "set $name=$($Environment[$name])" }
    $lines += $Commands
    # Set ZSNES_DOSBOX_KEEP=1 to leave the DOS prompt open after a crash.
    if (!$env:ZSNES_DOSBOX_KEEP) { $lines += 'exit' }
    $config = Join-Path $Directory 'DOSBOX.CONF'
    Set-Content -Encoding ASCII -LiteralPath $config -Value $lines
    return $config
}

function Start-DosBox([string]$DosBox, [string]$Config) {
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = $DosBox
    $start.Arguments = "-conf `"$Config`" -nopromptfolder -fastlaunch" + $(if ($env:ZSNES_DOSBOX_KEEP) {''} else {' -exit'})
    $start.WorkingDirectory = Split-Path $Config -Parent
    $start.UseShellExecute = $false
    # MinGW builds echo their log to stdout. DOSBOX.LOG keeps a copy.
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $process = [Diagnostics.Process]::Start($start)
    $process.BeginOutputReadLine()
    $process.BeginErrorReadLine()
    return $process
}

# Captures the DOSBox-X window. Used for screenshots and pixel checks.
function Save-WindowImage([Diagnostics.Process]$Process, [string]$Path) {
    if (!('DosBoxWindow' -as [type])) {
        Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System; using System.Drawing; using System.Runtime.InteropServices;
public static class DosBoxWindow {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref Point p);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    public static Bitmap Capture(IntPtr h) {
        // PW_CLIENTONLY | PW_RENDERFULLCONTENT works for covered windows.
        RECT r; GetClientRect(h, out r);
        Bitmap b = new Bitmap(Math.Max(1, r.Right), Math.Max(1, r.Bottom));
        using (Graphics g = Graphics.FromImage(b)) { IntPtr dc = g.GetHdc(); PrintWindow(h, dc, 3); g.ReleaseHdc(dc); }
        return b;
    }
}
'@
    }
    $Process.Refresh()
    if ($Process.MainWindowHandle -eq [IntPtr]::Zero) { throw 'DOSBox-X has no window to capture' }
    $image = [DosBoxWindow]::Capture($Process.MainWindowHandle)
    try { $image.Save($Path, [Drawing.Imaging.ImageFormat]::Png) } finally { $image.Dispose() }
}
