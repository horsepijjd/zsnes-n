# Helpers for the ZSNES-N Win32s tests (own disk copies, own transfer images, QMP ports 4481-4483).
#   . C:\Users\john\work\zsnes-test\zvm.ps1
#   Start-ZVm nt31|w95|wfw [-Wav path] [-Fresh]      boots; sets $env:QMP_PORT for Q-Type / Q-Shot
#   Stop-ZVm nt31|w95|wfw
#   New-ZXfer <os>                                    rebuilds <os>\xfer.img from zsnes-test\xfer
#   Read-ZXfer <os> [pattern]                         copies files out of the (stopped) VM's transfer image
# Work folder: disk copies, transfer images and outputs (ZSNES_TEST_DIR or C:\Users\john\work\zsnes-test).
$script:ZT = if ($env:ZSNES_TEST_DIR) { $env:ZSNES_TEST_DIR } else { 'C:\Users\john\work\zsnes-test' }
$script:ZPython = if ($env:ZSNES_TEST_PYTHON) { $env:ZSNES_TEST_PYTHON } else { 'python' }
$script:ZPort = @{ nt31 = 4481; w95 = 4482; wfw = 4483; os2 = 4492 }
$script:ZBase = @{ nt31 = 'C:\Users\john\work\vm\nt31\base.img'; w95 = 'C:\Users\john\work\vm\win95\base.img'; wfw = 'C:\Users\john\work\vm\wfw311\base.img'; os2 = 'C:\Users\john\work\vm\os2\disk.img' }
. C:\Users\john\work\vm\qm.ps1

function Use-ZVm([string]$os) { $env:QMP_PORT = [string]$script:ZPort[$os]; $script:QPort = $script:ZPort[$os] }

function New-ZXfer([string]$os, [string]$Source = "$script:ZT\xfer") {
    New-Item -ItemType Directory -Force "$script:ZT\$os" | Out-Null
    # A raw FAT16 disk built from the folder: the guest can write to it, and Read-ZXfer reads it back.
    if ($os -eq 'os2') {
        # OS/2 assigns the drive letter D: only with the LVM DLAT sector the VM's mkxfer.ps1 writes.
        & C:\Users\john\work\vm\os2\mkxfer.ps1 -Folder $Source -Out "$script:ZT\$os\xfer.img" | Out-Null
        return
    }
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
        'os2' { $a = @('-name', 'zsnes-os2', '-L', 'C:\Users\john\tools\qemu\share', '-cpu', 'pentium', '-m', '128',
            '-drive', "file=$disk,format=raw,if=ide,index=0", '-drive', "file=$xfer,format=raw,if=ide,index=1",
            '-boot', 'c', '-vga', 'std', '-rtc', 'base=localtime', '-nic', 'none', '-netdev', 'user,id=n0', '-device', 'pcnet,netdev=n0',
            '-audiodev', $audio, '-device', 'sb16,audiodev=snd0', '-display', $disp) }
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
    elseif ($os -eq 'os2') {
        # The boot leaves an OS/2 window with the focus; a Windows program typed there starts in a WinOS/2
        # session. The first keys after the boot can be lost, so clear the line first.
        Q-Type 'cls{ret}' 150; Start-Sleep 3
        Q-Type "$command{ret}" 150
        # If the WinOS/2 session restored at boot holds the sound device, OS/2 asks in a text-mode box
        # (720x400 screen): Ignore, so the program starts without sound.
        Start-Sleep 20
        $shot = Join-Path $env:TEMP 'zvm-os2.png'; Q-Shot $shot
        Add-Type -AssemblyName System.Drawing
        $img = [Drawing.Image]::FromFile($shot); $w = $img.Width; $img.Dispose()
        if ($w -eq 720) { Q-Type '{down}{ret}'; Start-Sleep 10 }
    }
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
    # OS/2 Warp 4.52 needs the VM's patched QEMU (stock 11.2 hangs at boot), with the stock DLLs on PATH.
    $q = if ($qargs -contains 'zsnes-os2') { $env:PATH = "C:\Users\john\tools\qemu;$env:PATH"; 'C:\Users\john\work\vm\os2\qemu\qemu-system-i386-os2.exe' } else { 'C:\Users\john\tools\qemu\qemu-system-i386.exe' }
    $p = Start-Process $q -ArgumentList ($qargs + @('-qmp', "tcp:127.0.0.1:$($env:QMP_PORT),server,nowait")) -WindowStyle Hidden -RedirectStandardError "$env:TEMP\qemu-err-$($env:QMP_PORT).txt" -PassThru
    Start-Sleep 2
    if ($p.HasExited) { Get-Content "$env:TEMP\qemu-err-$($env:QMP_PORT).txt"; throw 'qemu exited' }
}
function Q-Quit { try { Qmp 'quit' | Out-Null } catch {} }

# Waits until the guest shows a graphics screen of at least 640x480 (Windows is past its text-mode and
# 320x400 logo stages), then $Settle more seconds for the shell and the network to come up. A fixed
# sleep was too short for Windows 95 when the host is busy. Returns the seconds waited.
function Wait-ZDesktop([string]$os, [int]$Max = 600, [int]$Settle = 30) {
    Use-ZVm $os
    Add-Type -AssemblyName System.Drawing
    $shot = Join-Path $env:TEMP "zvm-wait-$os.png"
    $sw = [Diagnostics.Stopwatch]::StartNew(); $seen = 0
    while ($sw.Elapsed.TotalSeconds -lt $Max) {
        Start-Sleep 5
        try {
            Q-Shot $shot
            $img = [Drawing.Image]::FromFile($shot); $w = $img.Width; $h = $img.Height; $img.Dispose()
            # Three graphics screens in a row, 10 s apart: WfW shows one early and returns to text mode.
            if ($w -ge 640 -and $h -ge 480) { if (++$seen -ge 3) { Start-Sleep $Settle; return [int]$sw.Elapsed.TotalSeconds }; Start-Sleep 5 } else { $seen = 0 }
        } catch {}
    }
    throw "$os did not reach a 640x480 desktop in $Max s"
}
