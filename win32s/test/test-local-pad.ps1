# Runs zsnes-1.36N/test-three-player.ps1 with pad 2 played by a Win32s-build client on this computer,
# started through the guest hooks with its settings in the INI file ([Environment] section, as in
# the guest tests) and the trace on. With -SecureNetplay All|Data both clients use encryption
# (the server's certificate is checked against -CA). The client's trace (stack use, timing) is
# copied to -Out.
param([ValidateSet('137','138','139')][string]$Release = '139', [ValidateSet('TCP','UDP')][string]$Transport = 'TCP',
      [string]$SecureNetplay, [string]$Certificate = 'C:\Users\john\work\zsnes-test\certs\cert.pem',
      [string]$Key = 'C:\Users\john\work\zsnes-test\certs\key.pem', [string]$CA = 'C:\Users\john\work\zsnes-test\certs\ca.pem',
      [int]$Port = 17901, [string]$Out = 'C:\Users\john\work\zsnes-test\local-pad')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$short = $Release.Substring(1)
$exe = (Resolve-Path "$root/build/win32s/$Release/ZSNES${short}W.EXE").Path
New-Item -ItemType Directory -Force $Out | Out-Null
$global:ZL = @{ Exe = $exe; Out = $Out; Mode = $SecureNetplay; CA = $CA; Proc = $null; Dir = $null }
$start = {
    param($pad, $protocol, $environment, $dir, $saveDir)
    $g = $global:ZL
    $d = Join-Path $dir 'W32S'
    New-Item -ItemType Directory -Force $d | Out-Null
    $name = Split-Path -Leaf $g.Exe
    Copy-Item $g.Exe $d
    Copy-Item (Join-Path $dir 'sync.sfc') $d
    Copy-Item (Join-Path $dir 'input.bin') $d
    Set-Content -Encoding Ascii (Join-Path $d 'ZSNESW.CFG') "SaveDirectory = $saveDir"
    if ($g.Mode) {
        $mode = if ($g.Mode -eq 'All') { 1 } else { 2 }
        Set-Content -Encoding Ascii (Join-Path $d 'ZNET.CFG') ("ZNET1 $mode 1 0 1" + (' 0' * 9) + ' 0 0 1')
        Copy-Item $g.CA (Join-Path $d 'CACERT.PEM')
    }
    $environment['ZSNES_NETPLAY_TEST_INPUT'] = Join-Path $d 'input.bin'
    Set-Content -Encoding Ascii (Join-Path $d ([IO.Path]::ChangeExtension($name, '.INI'))) (@('[Win32s]', 'Trace=1', '[Environment]') + @($environment.Keys | ForEach-Object { "$_=$($environment[$_])" }))
    $g.Dir = $d
    $g.Proc = Start-Process (Join-Path $d $name) -ArgumentList "/${protocol}CCN2 P$($pad+1) `"$d`" 127.0.0.1" -WorkingDirectory $d -PassThru
    # test-three-player.ps1 stops its children before it removes the directories.
    Set-Variable -Name children -Scope 1 -Value (@(Get-Variable -Name children -Scope 1 -ValueOnly) + $g.Proc)
}
$poll = { param($pad, $saveDir) $g = $global:ZL; if ($g.Dir) { Copy-Item (Join-Path $g.Dir '*.LOG') $g.Out -Force -ErrorAction SilentlyContinue } }
$a = @{ ServerExe = "$root/../zlinker-rs/target/release/zlinker-private.exe"; ClientExe = $exe; Players = 2; Transport = $Transport; Port = $Port
        GuestPads = @(1); GuestStart = $start; GuestPoll = $poll; GuestTimeout = 60 }
if ($SecureNetplay) { $a.SecureNetplay = $SecureNetplay; $a.NetplayCertificate = $Certificate; $a.NetplayPrivateKey = $Key; $a.NetplayCA = $CA }
$started = Get-Date
try {
    & "$root/zsnes-1.36N/test-three-player.ps1" @a
} finally {
    $g = $global:ZL
    if ($g.Proc -and !$g.Proc.HasExited) { $g.Proc.Kill(); $g.Proc.WaitForExit() }
    # test-three-player.ps1 did not always stop its server and host client here; stop what this run
    # started (children of this PowerShell process).
    Get-CimInstance Win32_Process -Filter "Name like 'zlinker%' or Name like 'zsnes%'" |
        Where-Object { $_.ParentProcessId -eq $PID -and $_.CreationDate -ge $started } |
        ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }

    Get-Content (Join-Path $Out '*.LOG') -ErrorAction SilentlyContinue | Where-Object { $_ -match 'stack:|crypto|environment' } | Select-Object -Last 6
}
