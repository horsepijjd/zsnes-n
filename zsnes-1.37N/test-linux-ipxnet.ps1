# IPX netplay between the DOS client in DOSBox-X and the Linux client in WSL, through the DOSBox
# IPX tunnel: DOSBox-X runs IPXNET STARTSERVER and the DOS client (/I), the Linux client joins the
# same IPXNET server (ZSNES_IPXNET, linux/lnxnet.c) because the WSL kernel has no IPX. Both IPX
# windows are captured once the clients should have found each other.
param([string]$DosExe = "$PSScriptRoot/../build/dos/zs138cw.exe",
      [string]$LinuxExe = "$PSScriptRoot/../zsnes-1.38N/zsnes138n-linux",
      [string]$ScreenshotDir = "$PSScriptRoot/../screenshots/ipxnet",
      [string]$DosBoxExe, [int]$Port = 2130, [string]$HostAddress, [int]$Seconds = 25,
      # LinuxPair: two Linux clients through the DOSBox-X IPXNET server, no DOS client.
      [ValidateSet('DosLinux','LinuxPair')][string]$Mode = 'DosLinux')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/dosbox-common.ps1"
New-Item -Type Directory -Force $ScreenshotDir | Out-Null
$ScreenshotDir = (Resolve-Path $ScreenshotDir).Path
if (!$HostAddress) {
    # WSL2 in NAT mode reaches Windows at its default gateway.
    $HostAddress = (wsl.exe --exec sh -c "ip route show default | cut -d' ' -f3").Trim()
}
$dir = Join-Path $env:TEMP ('zsnes-ipxnet-' + [guid]::NewGuid())
New-Item -Type Directory $dir | Out-Null
Copy-Item $DosExe (Join-Path $dir 'ZSNESN.EXE')
Set-Content -Encoding ASCII (Join-Path $dir 'zsnes.cfg') @('SaveDirectory = C:\')
# LinuxPair: the DOS GUI only keeps DOSBox-X, and so its IPXNET server, running.
$commands = if ($Mode -eq 'LinuxPair') { @("IPXNET STARTSERVER $Port", 'ZSNESN.EXE') } else { @("IPXNET STARTSERVER $Port", 'AUTOTYPE -w 8 -p 1 z', 'ZSNESN.EXE /ICNN DOSSIDE C:\') }
$config = New-DosBoxConfig $dir $commands -Extra @('[ipx]', 'ipx=true')
$box = Start-DosBox (Find-DosBox $DosBoxExe) $config
$linux = $null
try {
    Copy-Item $config (Join-Path $ScreenshotDir 'ipxnet-dosbox.conf')
    foreach ($t in 1..10) { Start-Sleep 1; if ($box.HasExited) { "DOSBox-X exited after $t s with $($box.ExitCode)"; break } }
    $wslExe = (wsl.exe --exec wslpath -a ((Resolve-Path $LinuxExe).Path)).Trim()
    $wslShots = (wsl.exe --exec wslpath -a $ScreenshotDir).Trim()
    $wslAck = (wsl.exe --exec wslpath -a ((Resolve-Path "$PSScriptRoot/tests/gui-acknowledged.dat").Path)).Trim()
    $script = @"
set -e
work=`$(mktemp -d)
mkdir -p "`$work/.zsnes"
cp '$wslAck' "`$work/.zsnes/zguicfgl.dat"
cd "`$work"
export HOME="`$work" SDL_AUDIODRIVER=dummy ZSNES_NET_TRACE=1 ZSNES_IPXNET='${HostAddress}:$Port' ZSNES_SANTA=off ZSNES_APRIL_FOOLS=off
second=''
if [ '$Mode' = LinuxPair ]; then second="'$wslExe' /ICNN LINUXTWO '\`$work' &"; fi
xvfb-run -a -s '-screen 0 640x480x24' sh -c "$second '$wslExe' /ICNN LINUXSIDE '\`$work' & sleep $Seconds; import -window root '$wslShots/ipxnet-linux-$Mode.png'; kill %1 %2 2>/dev/null" 2>&1 | grep -i 'net:' || true
"@
    $scriptFile = Join-Path $dir 'linux.sh'
    [IO.File]::WriteAllText($scriptFile, $script.Replace("`r", ''))
    $wslScript = (wsl.exe --exec wslpath -a $scriptFile).Trim()
    $linux = Start-Process wsl.exe -ArgumentList @('--exec', 'sh', $wslScript) -PassThru -NoNewWindow -RedirectStandardOutput (Join-Path $dir 'linux.txt')
    foreach ($step in 1..4) {
        Start-Sleep -Seconds ([Math]::Max(1, [int](($Seconds - 3) / 4)))
        if ($box.HasExited) { 'DOSBox-X exited'; break }
        Save-WindowImage $box (Join-Path $ScreenshotDir "ipxnet-dos-$step.png")
    }
    $linux.WaitForExit(60000) | Out-Null
    Get-Content (Join-Path $dir 'linux.txt') -ErrorAction SilentlyContinue
} finally {
    if (!$box.HasExited) { $box.Kill() }
    Copy-Item (Join-Path $dir 'DOSBOX.LOG') (Join-Path $ScreenshotDir 'ipxnet-dosbox.log') -ErrorAction SilentlyContinue
    if ($linux -and !$linux.HasExited) { $linux.Kill() }
    Start-Sleep 1
    Remove-Item -Recurse -Force $dir -ErrorAction SilentlyContinue
}
