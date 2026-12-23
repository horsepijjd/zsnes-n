<#
Builds ZSNES-N 1.37N / 1.38N / 1.39N for Win32s 1.25a (Windows 3.1 / WfW 3.11), WinOS/2, Windows NT 3.1
and Windows 95 with Visual C++ 6.0. No DirectX: GDI (optional WinG) video, waveOut sound, key messages,
winmm joysticks, Winsock 1.1, one thread. Output: build/win32s/<release>/ZSNES<nn>W.EXE.

  .\win32s\build.ps1 -Release 139            # also: 137, 138
  .\win32s\build.ps1 -Release 139 -Incremental   # keep the third-party libraries and objects of the last run
  .\win32s\build.ps1 -All                    # 137, 138 and 139

Needs VC6 (C:\MSVC600), NASM, CMake and Python 3 (139 only: wolfSSL and the CA bundle),
the zlib and wolfSSL submodules, and ..\vc6-win32s-runtime (or VC6W32S_RUNTIME).
#>
param(
    [ValidateSet("137","138","139")][string]$Release = "139",
    [switch]$All,
    [switch]$Incremental,
    [string]$Assembler = "nasm",
    [string]$Python = "python",
    [string]$CMake = "cmake",
    [string]$VC6Root = 'C:\MSVC600',
    [string]$DirectXSdk = "${env:ProgramFiles(x86)}\Microsoft SDKs\Windows\v7.1A",
    [string]$OutputDirectory,
    [string]$Runtime = $(if ($env:VC6W32S_RUNTIME) { $env:VC6W32S_RUNTIME } else { "$PSScriptRoot/../../vc6-win32s-runtime" })
)
$ErrorActionPreference = "Stop"
if ($All) {
    foreach ($r in '137','138','139') {
        & $PSCommandPath -Release $r -Incremental:$Incremental -Assembler $Assembler -Python $Python -CMake $CMake -VC6Root $VC6Root -OutputDirectory $OutputDirectory -Runtime $Runtime
        if ($LASTEXITCODE) { throw "release $r failed" }
    }
    return
}
$root = (Resolve-Path "$PSScriptRoot/..").Path
$here = (Resolve-Path $PSScriptRoot).Path
$src = Join-Path $root 'zsnes-1.36/src'
if (!(Test-Path -LiteralPath "$Runtime/src/w32srt.cpp")) { throw "vc6-win32s-runtime not found at ${Runtime}: clone it next to this repository or set VC6W32S_RUNTIME." }
$rt = (Resolve-Path -LiteralPath $Runtime).Path
$out = if ($OutputDirectory) { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory) } else { Join-Path $root "build/win32s/$Release" }
$obj = Join-Path $out 'obj'
if (!$Incremental -and (Test-Path -LiteralPath $obj)) { Remove-Item -LiteralPath $obj -Recurse -Force }
New-Item -ItemType Directory -Force -Path $obj | Out-Null
$zlib = (Resolve-Path -LiteralPath (Join-Path $root 'third_party/zlib')).Path
if (!(Test-Path -LiteralPath "$zlib/zlib.h")) { throw 'Initialize zlib with git submodule update --init third_party/zlib.' }

function Invoke-Checked($program, [string[]]$arguments) {
    $ErrorActionPreference = 'Continue'
    & $program @arguments 2>&1 | ForEach-Object { "$_" } | Where-Object { $_ -notmatch '^\s*$' -and $_ -notmatch '^[\w\.\\/-]+\.(c|cpp)$' -and $_ -notmatch ': warning: ' -and $_ -notmatch 'warning C4(761|244|018|101|996|305|309|090|133)' } | Write-Host
    if ($LASTEXITCODE -ne 0) { throw "$program failed ($LASTEXITCODE)" }
}
# Rebuilds $target from $source with $compile unless -Incremental finds it newer than the source and the headers.
function Needs([string]$target, [string]$source) {
    if (!$Incremental -or !(Test-Path -LiteralPath $target)) { return $true }
    (Get-Item -LiteralPath $target).LastWriteTimeUtc -lt (Get-Item -LiteralPath $source).LastWriteTimeUtc
}

$vc = Join-Path $VC6Root 'VC98'
$savedPath = $env:Path; $savedInclude = $env:INCLUDE; $savedLib = $env:LIB
$env:Path = "$vc\Bin;$VC6Root\Common\MSDev98\Bin;$env:Path"
$vc6inc = Join-Path $root 'zsnes-1.37N/vc6'
$env:INCLUDE = "$here;$rt\src;$vc6inc;$vc\Include"
$env:LIB = "$vc\Lib"
$arch = '/G5'
# DirectX 8 headers and dinput8.lib (the c_dfDI* data formats) from the Windows SDK, as zsnes-1.37N/build.ps1 -VC6
# uses them. The DLLs are loaded at run time (winlink.cpp, w32sdisp.cpp): nothing is imported from them.
$dxInclude = Join-Path $obj 'directx'
New-Item -ItemType Directory -Force -Path $dxInclude | Out-Null
foreach ($dxName in 'ddraw.h','dsound.h','dinput.h') { Copy-Item -LiteralPath (Join-Path $DirectXSdk "Include/$dxName") -Destination $dxInclude -Force }
$env:LIB = "$env:LIB;$DirectXSdk\Lib"
Push-Location $src
try {
    $defs = @('/D__WIN32__', '/DZSNES_136N', '/DZSNES_137N', '/DZSNES_W32S')
    $asmDefs = @('-D__WIN32__', '-DZSNES_136N', '-DZSNES_137N', '-DZSNES_W32S')
    if ($Release -in '138','139') { $defs += '/DZSNES_138N'; $asmDefs += '-DZSNES_138N' }
    if ($Release -eq '139') { $defs += '/DZSNES_139N'; $asmDefs += '-DZSNES_139N' }
    $cflags = @('/nologo', '/c', '/O2', '/ML', $arch, '/W2', "/FI$here\w32senv.h") + $defs

    # zlib
    $zlibLib = Join-Path $obj 'zlib.lib'
    if (Needs $zlibLib "$zlib/zlib.h") {
        $zo = foreach ($name in ((Get-Content -Raw "$root/third_party/zlib-sources.mk") -split '=',2)[1].Trim() -split '\s+') {
            $t = Join-Path $obj ('zlib_' + [IO.Path]::GetFileNameWithoutExtension($name) + '.obj')
            Invoke-Checked cl @('/nologo','/c','/O2','/ML',$arch,'/D_CRT_SECURE_NO_WARNINGS',"/I$zlib","/Fo$t","$zlib/$name")
            $t
        }
        Invoke-Checked lib (@('/nologo','/machine:x86',"/out:$zlibLib") + $zo)
    }

    $objects = @()
    $libs = @()
    if ($Release -eq '139') {
        $deps = Join-Path $root 'third_party'
        $wolf = (Resolve-Path "$deps/wolfssl").Path
        if (!(Test-Path -LiteralPath "$wolf/CMakeLists.txt")) { throw 'Initialize the wolfSSL submodule.' }
        $wolfBuild = Join-Path $obj 'wolfssl'
        $wolfLib = Join-Path $wolfBuild 'wolfssl.lib'
        $wolfOverride = Join-Path $wolfBuild 'vc6'
        if (!(Test-Path -LiteralPath $wolfLib)) {
            . "$PSScriptRoot/wolfssl.ps1"
            Build-Win32sWolfSSL $wolf $wolfBuild $deps
        }
        Invoke-Checked $Python @('-B',"$root/zsnes-1.39N/mkca.py","$obj/rootca.h",'--offline')
        $aesFlags = @("/FI$vc6inc\crypto139.h", "/I$wolfOverride")
        $w = @("/I$wolfBuild", "/I$wolf")
        Invoke-Checked cl ($aesFlags + $cflags + $w + @("/Fo$obj\netcrypt.obj", 'win/netcrypt.c'))
        Invoke-Checked cl ($aesFlags + $cflags + $w + @('/DZSNES_OFFLINE_CA', "/I$obj", "/Fo$obj\netca.obj", 'dos/netca.c'))
        Invoke-Checked cl ($aesFlags + $cflags + $w + @("/Fo$obj\winrng.obj", 'win/winrng.c'))
        # wolfEntropy is wolfSSL code: same optimization level as the library.
        Invoke-Checked cl ($aesFlags + @('/nologo','/c','/Od','/ML',$arch,'/DHAVE_ENTROPY_MEMUSE') + $w + @("/FI$wolfBuild/wolfssl/options.h", "/FI$deps/win-entropy.h", "/Fo$obj\entropy.obj", "$wolf/wolfcrypt/src/wolfentropy.c"))
        Invoke-Checked cl ($cflags + @("/Fo$obj\w32sws.obj", "$here/w32sws.c"))
        $objects += @("$obj\netcrypt.obj", "$obj\netca.obj", "$obj\winrng.obj", "$obj\entropy.obj", "$obj\w32sws.obj")
        $libs += $wolfLib
    }

    foreach ($entry in ((Get-Content -Raw link.win32) -split '\s+' -like '*.obj')) {
        if ($entry -in @('zip\unzip.obj', 'zip\zzip.obj')) { continue }
        $stem = $entry.Substring(0, $entry.Length - 4)
        $target = Join-Path $obj ($entry -replace '[\\/]', '_')
        if ($entry -eq 'win\winlink.obj') {
            # Two front ends and the dispatcher that picks one at start-up (w32sdisp.cpp): the regular
            # Windows build's winlink.cpp, unchanged, for DirectX, and w32slink.cpp for everything else.
            Invoke-Checked cl ($cflags + @("/FI$here\w32snames.h", "/I$here", "/I$src/win", "/Fo$target", "$here/w32slink.cpp"))
            $dxTarget = Join-Path $obj 'win_winlink_dx.obj'
            Invoke-Checked cl ($cflags + @("/FI$here\dxnames.h", "/I$here", "/I$dxInclude", "/I$src/win", "/Fo$dxTarget", 'win/winlink.cpp'))
            $dispatch = Join-Path $obj 'w32sdisp.obj'
            Invoke-Checked cl ($cflags + @("/I$dxInclude", "/Fo$dispatch", "$here/w32sdisp.cpp"))
            $objects += @($dxTarget, $dispatch)
        } elseif ($entry -eq 'dos\modemrtn.obj') {
            # Modem and null modem through the Win32 communications API (w32snet.c).
            Invoke-Checked $Assembler ($asmDefs + @('-I./','-f','win32','-o',$target,"$here/w32smodm.asm"))
        } elseif ($entry -eq 'win\zipxw.obj') {
            # IPX through Winsock (AF_IPX), behind the DOS port's IPX interface.
            Invoke-Checked cl ($cflags + @("/I$rt\src", "/Fo$target", "$here/w32snet.c"))
        } elseif (Test-Path "$stem.asm") {
            $o = $asmDefs
            if ($Release -eq '139' -and $stem -match 'newg162$') { $o += '-O1' }
            Invoke-Checked $Assembler ($o + @('-w-orphan-labels','-I./','-f','win32','-o',$target,"$stem.asm"))
        } else {
            $source = if (Test-Path "$stem.cpp") { "$stem.cpp" } else { "$stem.c" }
            Invoke-Checked cl ($cflags + @("/I$zlib","/Fo$target",$source))
        }
        $objects += $target
    }
    $extra = @(@('pub138', 'win/pub138.c', $false), @('netcart', 'win/netcart.c', $true), @('netdir', 'win/netdir.c', $true))
    if ($Release -in '138','139') {
        foreach ($e in $extra) {
            $t = Join-Path $obj "$($e[0]).obj"
            $f = if ($e[0] -eq 'pub138') { @('/nologo','/c','/O2','/ML',$arch,'/DZSNES_W32S') } else { $cflags }
            Invoke-Checked cl ($f + @("/Fo$t", $e[1]))
            $objects += $t
        }
    }
    foreach ($e in @(@('netrepl', 'win/netrepl.c', $true), @('rel137', 'win/rel137.c', $false), @('nopts', 'nopts.c', $true), @('sa1dma', 'chips/sa1dma.c', $false), @('burn', "$src/../../zsnes_1_51/src/effects/burn.c", $false))) {
        $t = Join-Path $obj "$($e[0]).obj"
        $f = if ($e[2]) { $cflags } else { @('/nologo','/c','/O2','/ML',$arch,"/FI$here\w32senv.h") }
        Invoke-Checked cl ($f + @("/Fo$t", $e[1]))
        $objects += $t
    }
    foreach ($name in 'romarch','romfile') {
        $t = Join-Path $obj "$name.obj"
        Invoke-Checked cl ($cflags + @("/I$zlib","/Fo$t","zip/$name.c"))
        $objects += $t
    }

    # Missing system functions: the runtime's list plus this program's.
    $shims = Join-Path $obj 'shims.obj'
    & "$rt/tools/make-shims.ps1" -Spec "$here/imports.txt" -Output $shims | Out-Null
    $w32srt = Join-Path $obj 'w32srt.obj'
    Invoke-Checked cl @('/nologo','/c','/O2','/ML','/GX','/W3','/DWIN32','/D_WINDOWS','/DNDEBUG',"/Fo$w32srt","$rt/src/w32srt.cpp")

    $res = Join-Path $obj 'zsnes.res'
    Invoke-Checked rc @('/i','win','/fo',$res,'win/zsnes.rc')
    $name = "ZSNES${Release}W".Replace('ZSNES137W','ZSNES37W').Replace('ZSNES138W','ZSNES38W').Replace('ZSNES139W','ZSNES39W')
    $exe = Join-Path $out "$name.EXE"
    $map = Join-Path $out "$name.MAP"
    $rsp = Join-Path $obj 'link.rsp'
    @('/nologo', "/out:$exe", '/machine:i386', '/section:.text,erw', '/subsystem:windows', '/fixed:no', '/opt:nowin98', '/entry:W32sEntry', "/map:$map") + $objects + @($res, $zlibLib, $shims, $w32srt) + $libs +
        @('dinput8.lib', 'wsock32.lib', 'user32.lib', 'gdi32.lib', 'shell32.lib', 'winmm.lib', 'kernel32.lib', 'advapi32.lib') | Set-Content -Encoding Ascii -LiteralPath $rsp
    Invoke-Checked link @("@$rsp")
    # Measured with [Win32s] Trace=1 on Windows: at most 13 KB of stack (game, GUI, netplay with
    # TLS/DTLS handshakes). Commit 128 KB of the 1 MB reserve (Win32s under WinOS/2 does not grow it).
    & "$rt/tools/set-pe-version.ps1" -Path $exe -StackCommit 131072
    & "$rt/tools/check-imports.ps1" -Path $exe
    Write-Output $exe
} finally {
    $env:Path = $savedPath; $env:INCLUDE = $savedInclude; $env:LIB = $savedLib
    Pop-Location
}
