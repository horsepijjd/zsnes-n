# Helpers for the ZSNES-N Win32s tests (own disk copies, own transfer images, QMP ports 4481-4483).
#   . C:\Users\john\work\zsnes-test\zvm.ps1
#   Start-ZVm nt31|w95|wfw [-Wav path] [-Fresh]      boots; sets $env:QMP_PORT for Q-Type / Q-Shot
#   Stop-ZVm nt31|w95|wfw
#   New-ZXfer <os>                                    rebuilds <os>\xfer.img from zsnes-test\xfer
#   Read-ZXfer <os> [pattern]                         copies files out of the (stopped) VM's transfer image
# Work folder: disk copies, transfer images and outputs (ZSNES_TEST_DIR or C:\Users\john\work\zsnes-test).
$script:ZT = if ($env:ZSNES_TEST_DIR) { $env:ZSNES_TEST_DIR } else { 'C:\Users\john\work\zsnes-test' }
$script:ZPython = if ($env:ZSNES_TEST_PYTHON) { $env:ZSNES_TEST_PYTHON } else { 'python' }
$script:ZPort = @{ nt31 = 4481; w95 = 4482; wfw = 4483 }
$script:ZBase = @{ nt31 = 'C:\Users\john\work\vm\nt31\base.img'; w95 = 'C:\Users\john\work\vm\win95\base.img'; wfw = 'C:\Users\john\work\vm\wfw311\base.img' }
. C:\Users\john\work\vm\qm.ps1

function Use-ZVm([string]$os) { $env:QMP_PORT = [string]$script:ZPort[$os]; $script:QPort = $script:ZPort[$os] }

function New-ZXfer([string]$os, [string]$Source = "$script:ZT\xfer") {
    New-Item -ItemType Directory -Force "$script:ZT\$os" | Out-Null
    # A raw FAT16 disk built from the folder: the guest can write to it, and Read-ZXfer reads it back.
    & C:\Users\john\tools\qemu\qemu-img.exe convert -f vvfat "fat:16:$Source" -O raw "$script:ZT\$os\xfer.img"
    if ($LASTEXITCODE) { throw 'qemu-img failed' }
}

function Start-ZVm([string]$os, [string]$Wav = '', [switch]$Fresh, [switch]$Display, [switch]$NoXferRebuild, [string]$Source = "$script:ZT\xfer", [string[]]$Extra = @(), [string]$Net = '') {
    New-Item -ItemType Directory -Force "$script:ZT\$os" | Out-Null
    $disk = "$script:ZT\$os\disk.img"
    if ($Fresh -or !(Test-Path $disk)) { Copy-Item $script:ZBase[$os] $disk -Force }
    if (!$NoXferRebuild) { New-ZXfer $os $Source }
    $xfer = "$script:ZT\$os\xfer.img"
    $port = $script:ZPort[$os]
    Use-ZVm $os
    $audio = if ($Wav) { "wav,id=snd0,path=$Wav" } else { 'none,id=snd0' }
    $disp = if ($Display) { 'gtk' } else { 'none' }
    switch ($os) {
        'nt31' { $a = @('-name', 'zsnes-nt31', '-m', '64', '-cpu', 'pentium', '-M', 'pc,acpi=off',
            '-drive', "file=$disk,format=raw,if=ide,index=0", '-drive', "file=$xfer,format=raw,if=ide,index=2",
            '-netdev', 'user,id=n0', '-device', 'ne2k_isa,netdev=n0,iobase=0x300,irq=3',
            '-audiodev', $audio, '-device', 'sb16,audiodev=snd0', '-vga', 'std', '-display', $disp) }
        'w95' { $a = @('-name', 'zsnes-w95', '-cpu', 'pentium', '-m', '64', '-icount', 'shift=4',
            '-drive', "file=$disk,format=raw,if=none,id=hd0", '-device', 'ide-hd,drive=hd0,bus=ide.0,unit=0,cyls=812,heads=16,secs=63,bios-chs-trans=none',
            '-drive', "file=$xfer,format=raw,if=none,id=xf", '-device', 'ide-hd,drive=xf,bus=ide.1,unit=0',
            '-netdev', 'user,id=n0', '-device', 'ne2k_isa,netdev=n0,iobase=0x300,irq=10',
            '-audiodev', $audio, '-device', 'sb16,audiodev=snd0', '-vga', 'std', '-boot', 'c', '-display', $disp) }
        'wfw' { $a = @('-name', 'zsnes-wfw', '-cpu', '486', '-m', '32',
            '-drive', "file=$disk,format=raw,if=none,id=hd0", '-device', 'ide-hd,drive=hd0,cyls=812,heads=16,secs=63,bios-chs-trans=none',
            '-boot', 'c', '-vga', 'std', '-netdev', 'user,id=n0', '-device', 'ne2k_isa,netdev=n0,iobase=0x300,irq=10',
            '-audiodev', $audio, '-device', 'sb16,audiodev=snd0',
            '-drive', "file=$xfer,format=raw,if=none,id=xf", '-device', 'ide-hd,drive=xf', '-display', $disp) }
    }
    if ($Net) { $a = @($a | ForEach-Object { if ($_ -eq 'user,id=n0') { $Net } else { $_ } }) }
    Q-Start ($a + $Extra)
}

function Stop-ZVm([string]$os) { Use-ZVm $os; Q-Quit; Start-Sleep 2 }

function Read-ZXfer([string]$os, [string]$Pattern = '*.LOG', [string]$Dir = 'ZW', [string]$To = "$script:ZT\$os\out") {
    & $script:ZPython "$PSScriptRoot\fat16get.py" "$script:ZT\$os\xfer.img" $Dir $Pattern $To
}

# File > Run in Program Manager / NT 3.1 (alt-f r) and the Windows 95 Start menu.
function Invoke-ZRun([string]$os, [string]$command) {
    Use-ZVm $os
    if ($os -eq 'w95') { Q-Type '{ctrl-esc}'; Start-Sleep 2; Q-Type 'r'; Start-Sleep 3; Q-Type "$command{ret}" }
    else { Q-Type '{alt-f}'; Start-Sleep 1; Q-Type 'r'; Start-Sleep 2; Q-Type "$command{ret}" }
}




# qm.ps1 keeps the QMP port in a script variable. The netplay hooks run from other scripts' scopes,
# so these versions read the port from QMP_PORT (set by Use-ZVm) on every call.
function Qmp([string]$cmd) {
    $c = New-Object Net.Sockets.TcpClient('127.0.0.1', [int]$env:QMP_PORT)
    $s = $c.GetStream(); $r = New-Object IO.StreamReader($s); $w = New-Object IO.StreamWriter($s); $w.AutoFlush = $true
    $null = $r.ReadLine()
    $w.WriteLine('{"execute":"qmp_capabilities"}'); $null = $r.ReadLine()
    $esc = $cmd.Replace('\', '\\').Replace('"', '\"')
    $w.WriteLine('{"execute":"human-monitor-command","arguments":{"command-line":"' + $esc + '"}}')
    $resp = $r.ReadLine()
    $c.Close()
    $resp
}
function Q-Start([string[]]$qargs) {
    $p = Start-Process 'C:\Users\john\tools\qemu\qemu-system-i386.exe' -ArgumentList ($qargs + @('-qmp', "tcp:127.0.0.1:$($env:QMP_PORT),server,nowait")) -WindowStyle Hidden -RedirectStandardError "$env:TEMP\qemu-err-$($env:QMP_PORT).txt" -PassThru
    Start-Sleep 2
    if ($p.HasExited) { Get-Content "$env:TEMP\qemu-err-$($env:QMP_PORT).txt"; throw 'qemu exited' }
}
function Q-Quit { try { Qmp 'quit' | Out-Null } catch {} }
