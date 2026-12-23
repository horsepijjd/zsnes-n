# Null-modem netplay between the DOS client in DOSBox-X and the Linux client in WSL. DOSBox-X's
# COM2 (the client's default port) is a nullmodem server on TCP; on Linux, tests/pty-tcp.py gives
# that connection a pseudo terminal, which the Linux client opens through ZSNES_SERIAL_DEVICE
# (termios, linux/lnxnet.c). Both clients start from the command line: DOS on controller 1
# (/MD), Linux on controller 2 (/ME). Both screens are captured once they should be connected.
param([string]$DosExe = "$PSScriptRoot/../build/dos/zs138cw.exe",
      [string]$LinuxExe = "$PSScriptRoot/../zsnes-1.38N/zsnes138n-linux",
      [string]$ScreenshotDir = "$PSScriptRoot/../screenshots/nullmodem",
      [string]$DosBoxExe, [int]$Port = 2300, [string]$HostAddress, [int]$Seconds = 30)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/dosbox-common.ps1"
New-Item -Type Directory -Force $ScreenshotDir | Out-Null
$ScreenshotDir = (Resolve-Path $ScreenshotDir).Path
if (!$HostAddress) {
    # WSL2 in NAT mode reaches Windows at its default gateway.
    $HostAddress = (wsl.exe --exec sh -c "ip route show default | cut -d' ' -f3").Trim()
}
$dir = Join-Path $env:TEMP ('zsnes-nullmodem-' + [guid]::NewGuid())
New-Item -Type Directory $dir | Out-Null
Copy-Item $DosExe (Join-Path $dir 'ZSNESN.EXE')
Set-Content -Encoding ASCII (Join-Path $dir 'zsnes.cfg') @('SaveDirectory = C:\')
$config = New-DosBoxConfig $dir @('AUTOTYPE -w 8 -p 1 z', 'ZSNESN.EXE /MDNN DOSSIDE C:\') -Extra @('[serial]', "serial2=nullmodem port:$Port transparent:1 nonlocal:1")
$box = Start-DosBox (Find-DosBox $DosBoxExe) $config
$linux = $null
try {
    Start-Sleep -Seconds 4
    $wsl = { param($p) (wsl.exe --exec wslpath -a $p).Trim() }
    $wslExe = & $wsl ((Resolve-Path $LinuxExe).Path)
    $wslShots = & $wsl $ScreenshotDir
    $wslAck = & $wsl ((Resolve-Path "$PSScriptRoot/tests/gui-acknowledged.dat").Path)
    $wslBridge = & $wsl ((Resolve-Path "$PSScriptRoot/tests/pty-tcp.py").Path)
    $script = @"
work=`$(mktemp -d)
mkdir -p "`$work/.zsnes"
cp '$wslAck' "`$work/.zsnes/zguicfgl.dat"
cd "`$work"
python3 '$wslBridge' '$HostAddress' $Port "`$work/pty" 2> "`$work/bridge.txt" &
bridge=`$!
for i in `$(seq 40); do [ -s "`$work/pty" ] && break; sleep 0.5; done
export HOME="`$work" SDL_AUDIODRIVER=dummy ZSNES_NET_TRACE=1 ZSNES_SERIAL_DEVICE=`$(cat "`$work/pty") ZSNES_SANTA=off ZSNES_APRIL_FOOLS=off
echo "serial device `$ZSNES_SERIAL_DEVICE"
xvfb-run -a -s '-screen 0 640x480x24' sh -c "'$wslExe' /MENN LINUXSIDE '\`$work' & sleep $Seconds; import -window root '$wslShots/nullmodem-linux.png'; kill %1" 2>&1 | grep -i 'net:' || true
kill `$bridge 2>/dev/null
sort -u "`$work/bridge.txt"
"@
    $scriptFile = Join-Path $dir 'linux.sh'
    [IO.File]::WriteAllText($scriptFile, $script.Replace("`r", ''))
    $linux = Start-Process wsl.exe -ArgumentList @('--exec', 'sh', (& $wsl $scriptFile)) -PassThru -NoNewWindow -RedirectStandardOutput (Join-Path $dir 'linux.txt')
    foreach ($step in 1..4) {
        Start-Sleep -Seconds ([Math]::Max(1, [int]($Seconds / 4)))
        if ($box.HasExited) { 'DOSBox-X exited'; break }
        Save-WindowImage $box (Join-Path $ScreenshotDir "nullmodem-dos-$step.png")
    }
    $linux.WaitForExit(60000) | Out-Null
    Get-Content (Join-Path $dir 'linux.txt') -ErrorAction SilentlyContinue
} finally {
    if (!$box.HasExited) { $box.Kill() }
    if ($linux -and !$linux.HasExited) { $linux.Kill() }
    Start-Sleep 1
    Remove-Item -Recurse -Force $dir -ErrorAction SilentlyContinue
}
