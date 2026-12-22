# WinOS/2 (OS/2 Warp 4.52) test: fresh disk copy, transfer disk from -Folder, boot, switch to the restored
# WIN-OS/2 full-screen session and run -Command from Program Manager. QMP port 4492. Screenshots to <work>\os2\shots.
param([string]$Folder = 'C:\Users\john\work\zsnes-test\os2\xf', [string]$Command = 'd:\zw\zsnes37w.exe d:\zw\ztest.sfc',
      [string]$Wav = 'C:\Users\john\work\zsnes-test\os2\snd.wav', [string]$Vm = 'C:\Users\john\work\vm\os2')
$o = 'C:\Users\john\work\zsnes-test\os2'
. "$PSScriptRoot/zvm.ps1"
$env:QMP_PORT = '4492'
Q-Quit; Start-Sleep 3
Copy-Item "$Vm\disk.img" "$o\disk.img" -Force
& "$Vm\mkxfer.ps1" -Folder $Folder -Out "$o\xfer.img" | Out-Null
$a = @('-L', 'C:\Users\john\tools\qemu\share', '-cpu', 'pentium', '-m', '128',
    '-drive', "file=$o\disk.img,format=raw,if=ide,index=0", '-drive', "file=$o\xfer.img,format=raw,if=ide,index=1",
    '-boot', 'c', '-vga', 'std', '-rtc', 'base=localtime', '-nic', 'none',
    '-netdev', 'user,id=n0', '-device', 'pcnet,netdev=n0',
    '-audiodev', "wav,id=snd0,path=$Wav", '-device', 'sb16,audiodev=snd0', '-display', 'none')
$env:PATH = "C:\Users\john\tools\qemu;$env:PATH"
$p = Start-Process "$Vm\qemu\qemu-system-i386-os2.exe" -ArgumentList ($a + @('-qmp', 'tcp:127.0.0.1:4492,server,nowait')) -WindowStyle Hidden -PassThru
for ($i = 0; $i -lt 60; $i++) { Start-Sleep 5; Q-Shot "$o\shots\boot.png"; if ((Test-Path "$o\shots\boot.png") -and (Get-Item "$o\shots\boot.png").Length -gt 150000) { break } }
Start-Sleep 25
# Window List, then the WIN-OS/2 Full Screen entry (the boot restores that session).
Q-Type '{ctrl-esc}'; Start-Sleep 3
Q-Shot "$o\shots\list.png"
Q-Type '{end}'; Start-Sleep 1
for ($k = 0; $k -lt 12; $k++) { Q-Type '{up}'; Start-Sleep 1 }   # top
Q-Type '{down}{down}{down}{down}{down}{down}{down}{ret}'; Start-Sleep 12
Q-Shot "$o\shots\winos2.png"
Q-Type '{alt-f}'; Start-Sleep 1; Q-Type 'r'; Start-Sleep 2; Q-Type "$Command{ret}" 150
