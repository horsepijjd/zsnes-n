# WinOS/2 (OS/2 Warp 4.52) test: fresh disk copy, transfer disk from -Folder, boot, switch to the restored
# WIN-OS/2 full-screen session and run -Command from Program Manager. QMP port 4492. Screenshots to <work>\os2\shots.
param([string]$Folder = 'C:\Users\john\work\zsnes-test\os2\xf', [string]$Command = 'd:\zw\zsnes37w.exe d:\zw\ztest.sfc',
      [string]$Wav = 'C:\Users\john\work\zsnes-test\os2\snd.wav', [switch]$Prompt, [string]$Vm = 'C:\Users\john\work\vm\os2')
$o = 'C:\Users\john\work\zsnes-test\os2'
. "$PSScriptRoot/zvm.ps1"
$env:QMP_PORT = '4492'
Q-Quit; Start-Sleep 3
# Only this test's QEMU (QMP port 4492) is stopped.
Get-Process qemu-system-i386-os2 -ErrorAction SilentlyContinue | ? { $_.CommandLine -match '127\.0\.0\.1:4492' } | Stop-Process -Force
Start-Sleep 2
Copy-Item "$Vm\disk.img" "$o\disk.img" -Force
& "$Vm\mkxfer.ps1" -Folder $Folder -Out "$o\xfer.img" | Out-Null
if ($LASTEXITCODE -or ((Get-Date) - (Get-Item "$o\xfer.img").LastWriteTime).TotalSeconds -gt 60) { throw 'transfer image not rebuilt' }
$a = @('-L', 'C:\Users\john\tools\qemu\share', '-cpu', 'pentium', '-m', '128',
    '-drive', "file=$o\disk.img,format=raw,if=ide,index=0", '-drive', "file=$o\xfer.img,format=raw,if=ide,index=1",
    '-boot', 'c', '-vga', 'std', '-rtc', 'base=localtime', '-nic', 'none',
    '-netdev', 'user,id=n0', '-device', 'pcnet,netdev=n0',
    '-audiodev', "wav,id=snd0,path=$Wav", '-device', 'sb16,audiodev=snd0', '-display', 'none')
$env:PATH = "C:\Users\john\tools\qemu;$env:PATH"
$p = Start-Process "$Vm\qemu\qemu-system-i386-os2.exe" -ArgumentList ($a + @('-qmp', 'tcp:127.0.0.1:4492,server,nowait')) -WindowStyle Hidden -PassThru
for ($i = 0; $i -lt 60; $i++) { Start-Sleep 5; Q-Shot "$o\shots\boot.png"; if ((Test-Path "$o\shots\boot.png") -and (Get-Item "$o\shots\boot.png").Length -gt 150000) { break } }
Start-Sleep 25
if ($Prompt) {
    # The boot restores an OS/2 window with the focus: a Windows program typed there starts in WinOS/2.
    Q-Type "$Command{ret}" 150
    return
}
# Window List, then the WIN-OS/2 Full Screen entry (the boot restores that session).
Q-Type '{ctrl-esc}'; Start-Sleep 3
Q-Shot "$o\shots\list.png"
# The active OS/2 window is selected; the restored WIN-OS/2 Full Screen session is the entry above it.
Q-Type '{up}{ret}'; Start-Sleep 15
Q-Shot "$o\shots\winos2-0.png"
# The session sometimes restores FreeCell (green table); close it so Program Manager has the focus.
Add-Type -AssemblyName System.Drawing
$img = [Drawing.Bitmap]::FromFile("$o\shots\winos2-0.png"); $px = $img.GetPixel(300, 300); $img.Dispose()
if ($px.G -gt 100 -and $px.R -lt 50 -and $px.B -lt 50) { Q-Type '{alt-f4}'; Start-Sleep 4 }
Q-Shot "$o\shots\winos2.png"
Q-Type '{alt-f}'; Start-Sleep 1; Q-Type 'r'; Start-Sleep 2; Q-Type "$Command{ret}" 150
