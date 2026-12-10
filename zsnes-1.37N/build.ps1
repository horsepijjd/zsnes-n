# Run from an x86 MSVC developer shell. All intermediates go in Temp.
param(
    [string]$Assembler = "nasm",
    [ValidateSet("137","138","139")][string]$Release = "137",
    [switch]$VC6,
    [switch]$Benchmark,
    [switch]$CryptoTest,
    [string]$VC6Root = 'C:\MSVC600',
    [string]$DirectXSdk = "${env:ProgramFiles(x86)}\Microsoft SDKs\Windows\v7.1A",
    [string]$OutputPath,
    [string]$Clang = "clang.exe",
    [string]$Python = "python"
)
$ErrorActionPreference = "Stop"
if ($Benchmark -and $Release -ne '139') { throw 'The crypto benchmark requires release 139.' }
if ($CryptoTest -and $Release -ne '139') { throw 'The crypto test requires release 139.' }
if ($OutputPath) { $OutputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath) }
$src = (Resolve-Path "$PSScriptRoot/../zsnes-1.36/src").Path
$zlib = Join-Path $PSScriptRoot '../third_party/zlib'
if (!(Test-Path -LiteralPath "$zlib/zlib.h")) { throw 'Initialize zlib 1.4 with git submodule update --init third_party/zlib.' }
$zlib = (Resolve-Path -LiteralPath $zlib).Path
. "$PSScriptRoot/../third_party/build-zlib.ps1"
$obj = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("zsnes137n-" + [guid]::NewGuid()))
function Invoke-Checked($program, [string[]]$arguments) {
    # NASM and the compilers can emit warnings to stderr and still succeed.
    $ErrorActionPreference = 'Continue'
    & $program @arguments
    if ($LASTEXITCODE -ne 0) { throw "$program failed ($LASTEXITCODE)" }
}
$savedPath=$env:Path
$savedInclude=$env:INCLUDE
$savedLib=$env:LIB
Push-Location $src
try {
    $linkFlags=@('/subsystem:windows,5.01','/safeseh:no','/dynamicbase:no','/nxcompat:no')
    $runtimeLibs=@('legacy_stdio_definitions.lib')
    $arch=@('/arch:IA32')
    if ($VC6 -and $Release -eq '139') { throw 'ZSNES 1.39N requires a current MSVC toolchain for wolfSSL.' }
    if ($VC6) {
        $vc=Join-Path $VC6Root 'VC98'
        $ide=Join-Path $VC6Root 'Common/MSDev98/Bin'
        $dx=New-Item -ItemType Directory (Join-Path $obj.FullName 'directx')
        foreach ($name in 'ddraw.h','dsound.h','dinput.h') {
            Copy-Item -LiteralPath (Join-Path $DirectXSdk "Include/$name") -Destination $dx.FullName
        }
        $env:Path="$vc\Bin;$ide;$env:Path"
        $env:INCLUDE="$PSScriptRoot\vc6;$($dx.FullName);$vc\Include"
        $env:LIB="$vc\Lib;$DirectXSdk\Lib"
        $arch=@('/G5')
        $linkFlags=@('/subsystem:windows,4.00')
        $runtimeLibs=@()
    }
    $zlibLibrary = Build-Zlib $zlib $obj.FullName $arch
    $objects = @()
    $asmRelease = @()
    $cRelease = @()
    if ($Release -in '138','139') { $asmRelease += "-DZSNES_138N"; $cRelease += "/DZSNES_138N" }
    if ($Release -eq '139') {
        $deps = (Resolve-Path "$PSScriptRoot/../third_party").Path
        $wolf = "$deps/wolfssl"
        $curl = "$deps/curl"
        if (!(Test-Path -LiteralPath "$wolf/CMakeLists.txt") -or !(Test-Path -LiteralPath "$curl/CMakeLists.txt")) {
            throw 'Initialize the wolfSSL and curl submodules.'
        }
        $wolfBuild = Join-Path $obj.FullName 'wolfssl'
        $curlBuild = Join-Path $obj.FullName 'curl'
        $aesObject = Join-Path $obj.FullName 'aesni.obj'
        $aesFlags = @('/DWOLFSSL_AESNI')
        & "$deps/build-aes.ps1" -WolfSSL $wolf -Output $aesObject -Clang $Clang
        Invoke-Checked cmake @('-C',"$deps/build-wolfssl.cmake",'-S',$wolf,'-B',$wolfBuild,'-G','NMake Makefiles',
            '-DCMAKE_SYSTEM_NAME=Windows','-DCMAKE_SYSTEM_PROCESSOR=x86','-DCMAKE_BUILD_TYPE=Release',
            "-DCMAKE_PROJECT_INCLUDE=$deps/wolf-i386.cmake",
            '-DCMAKE_POLICY_DEFAULT_CMP0091=NEW','-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded',
            '-DWOLFSSL_SYS_CA_CERTS=no',"-DCMAKE_C_FLAGS=/arch:IA32 /DSendData=wolfSSL_InternalSendData /DCUSTOM_RAND_GENERATE_SEED=WinNetRandomSeed $($aesFlags -join ' ')")
        Invoke-Checked cmake @('--build',$wolfBuild,'--target','wolfssl')
        Invoke-Checked cmake @('-C',"$deps/build-curl.cmake",'-S',$curl,'-B',$curlBuild,'-G','NMake Makefiles',
            '-DCMAKE_BUILD_TYPE=Release',"-DCMAKE_PROJECT_INCLUDE=$deps/curl-win.cmake",
            '-DCMAKE_POLICY_DEFAULT_CMP0091=NEW','-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded',
            '-DCMAKE_C_FLAGS=/arch:IA32','-DENABLE_THREADED_RESOLVER=OFF',"-DWOLFSSL_OPTIONS_DIR=$wolfBuild",
            "-DWOLFSSL_INCLUDE_DIR=$wolf","-DWOLFSSL_LIBRARY=$wolfBuild/wolfssl.lib")
        Invoke-Checked cmake @('--build',$curlBuild,'--target','libcurl_static')
        Invoke-Checked $Python @('-B',"$PSScriptRoot/../zsnes-1.39N/mkca.py","$($obj.FullName)/rootca.h",'--offline')
        $asmRelease += '-DZSNES_139N'
        $cRelease += '/DZSNES_139N'
        $crypto = Join-Path $obj.FullName 'netcrypt.obj'
        Invoke-Checked cl ($aesFlags + @('/nologo','/c','/O2','/MT',$arch,"/I$wolfBuild","/I$wolf","/Fo$crypto",'win/netcrypt.c'))
        $netCA = Join-Path $obj.FullName 'netca.obj'
        Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,'/DCURL_STATICLIB',"/I$wolfBuild","/I$wolf",
            "/I$curl/include","/I$($obj.FullName)","/Fo$netCA",'dos/netca.c')
        $winRng = Join-Path $obj.FullName 'winrng.obj'
        $entropy = Join-Path $obj.FullName 'entropy.obj'
        Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,"/I$wolfBuild","/I$wolf","/Fo$winRng",'win/winrng.c')
        # Build this source separately so wolfSSL initializes it only when needed.
        Invoke-Checked cl ($aesFlags + @('/nologo','/c','/O2','/MT',$arch,'/DHAVE_ENTROPY_MEMUSE',
            "/I$wolfBuild","/I$wolf","/FI$wolfBuild/wolfssl/options.h","/FI$deps/win-entropy.h",
            "/Fo$entropy","$wolf/wolfcrypt/src/wolfentropy.c"))
        $objects += @($crypto,$netCA,$winRng,$entropy)
        $runtimeLibs += @("$curlBuild/lib/libcurl.lib","$wolfBuild/wolfssl.lib",$aesObject,'ws2_32.lib','advapi32.lib')
    }
    foreach ($entry in ((Get-Content -Raw link.win32) -split '\s+' -like '*.obj')) {
        if ($entry -in @('zip\unzip.obj', 'zip\zzip.obj')) { continue }
        $stem = $entry.Substring(0, $entry.Length - 4)
        $target = Join-Path $obj.FullName ($entry -replace '[\\/]', '_')
        if (Test-Path "$stem.asm") {
            $asmOptions = $asmRelease
            if ($Release -eq '139' -and $Assembler -match 'nasm(?:\.exe)?$' -and $stem -match 'newg162$') {
                $asmOptions += '-O1'
            }
            Invoke-Checked $Assembler ($asmOptions + @('-I./','-f','win32','-D__WIN32__','-DZSNES_136N','-DZSNES_137N','-o',$target,"$stem.asm"))
        } else {
            $source = if (Test-Path "$stem.cpp") { "$stem.cpp" } else { "$stem.c" }
            Invoke-Checked cl ($cRelease + @('/nologo','/c','/O2','/MT',$arch,'/D__WIN32__','/DZSNES_136N','/DZSNES_137N',"/I$zlib","/Fo$target",$source))
        }
        $objects += $target
    }
    if ($Release -in '138','139') {
        $public = Join-Path $obj.FullName 'pub138.obj'
        Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,"/Fo$public",'win/pub138.c')
        $objects += $public
        foreach ($name in @('netcart','netdir')) {
            $target = Join-Path $obj.FullName "$name.obj"
            Invoke-Checked cl ($cRelease + @('/nologo','/c','/O2','/MT',$arch,"/Fo$target","win/$name.c"))
            $objects += $target
        }
    }
    $replay = Join-Path $obj.FullName 'netrepl.obj'
    Invoke-Checked cl ($cRelease + @('/nologo','/c','/O2','/MT',$arch,"/Fo$replay",'win/netrepl.c'))
    $objects += $replay
    $support = Join-Path $obj.FullName 'rel137.obj'
    Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,"/Fo$support",'win/rel137.c')
    $objects += $support
    $sa1 = Join-Path $obj.FullName 'sa1dma.obj'
    Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,"/Fo$sa1",'chips/sa1dma.c')
    $objects += $sa1
    $burn = Join-Path $obj.FullName 'burn.obj'
    Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,"/Fo$burn","$src/../../zsnes_1_51/src/effects/burn.c")
    $objects += $burn
    foreach ($name in @('romarch', 'romfile')) {
        $target = Join-Path $obj.FullName "$name.obj"
        Invoke-Checked cl ($cRelease + @('/nologo','/c','/O2','/MT',$arch,"/I$zlib","/Fo$target","zip/$name.c"))
        $objects += $target
    }
    $res = Join-Path $obj.FullName 'zsnes.res'
    Invoke-Checked rc @('/i','win','/fo',$res,'win/zsnes.rc')
    $exe = Join-Path $obj.FullName 'zsnes137n.exe'
    Invoke-Checked link (@('/nologo',"/out:$exe",'/machine:x86','/section:.text,erw') + $linkFlags + $objects + @($res,$zlibLibrary,'wsock32.lib','user32.lib','gdi32.lib','shell32.lib','winmm.lib','ddraw.lib','dxguid.lib','dsound.lib','dinput8.lib') + $runtimeLibs)
    $destination = Join-Path $PSScriptRoot "../zsnes-1.$($Release.Substring(1))N/zsnes${Release}n.exe"
    if ($VC6) { $destination=Join-Path (Split-Path $destination -Parent) "zsnes${Release}n-vc6.exe" }
    if ($OutputPath) { $destination = $OutputPath }
    Copy-Item -LiteralPath $exe -Destination $destination -Force
    if ($Benchmark) {
        $benchmarkObject = Join-Path $obj.FullName 'netbench.obj'
        $benchmarkSource = (Resolve-Path "$PSScriptRoot/../zsnes-1.39N/netbench.c").Path
        Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,"/I$src","/Fo$benchmarkObject",$benchmarkSource)
        $benchmarkCrypto = Join-Path $obj.FullName 'netcrypt-benchmark.obj'
        Invoke-Checked cl ($aesFlags + @('/nologo','/c','/O2','/MT',$arch,'/DWinNetLoadRoots=NetBenchLoadWindowsRoots',
            "/I$wolfBuild","/I$wolf","/Fo$benchmarkCrypto",'win/netcrypt.c'))
        $binary = Join-Path $obj.FullName 'crypto-bench-host.exe'
        Invoke-Checked link (@('/nologo','/machine:x86','/subsystem:console',"/out:$binary",$benchmarkObject,$benchmarkCrypto,$netCA,$winRng,$entropy) + $runtimeLibs)
        Copy-Item -LiteralPath $binary -Destination (Join-Path (Split-Path $destination) 'crypto-bench-host.exe') -Force
    }
    if ($CryptoTest) {
        $aesTest = Join-Path $obj.FullName 'aestest.obj'
        $aesBinary = Join-Path $obj.FullName 'aestest.exe'
        Invoke-Checked cl ($aesFlags + @('/nologo','/c','/O2','/MT',$arch,"/I$wolfBuild","/I$wolf",
            "/Fo$aesTest","$PSScriptRoot/../zsnes-1.39N/aestest.c"))
        Invoke-Checked link (@('/nologo','/machine:x86','/subsystem:console',"/out:$aesBinary",$aesTest,$winRng,$entropy) + $runtimeLibs)
        Invoke-Checked $aesBinary @()
        Invoke-Checked $aesBinary @('--software')
        $testObject = Join-Path $obj.FullName 'winrtst.obj'
        $testSource = "$PSScriptRoot/../zsnes-1.39N/winrtst.c"
        Invoke-Checked cl ($aesFlags + @('/nologo','/c','/O2','/MT',$arch,"/I$src","/I$wolfBuild","/I$wolf",
            "/Fo$testObject",$testSource))
        $testBinary = Join-Path $obj.FullName 'winrtst.exe'
        Invoke-Checked link (@('/nologo','/machine:x86','/subsystem:console',"/out:$testBinary",$testObject,$entropy) + $runtimeLibs)
        Copy-Item -LiteralPath $testBinary -Destination (Join-Path (Split-Path $destination) 'winrtst.exe') -Force
    }
    Write-Output $destination
} finally {
    $env:Path=$savedPath
    $env:INCLUDE=$savedInclude
    $env:LIB=$savedLib
    Pop-Location
    # The directory was allocated exclusively for this invocation.
    $resolved = (Resolve-Path -LiteralPath $obj.FullName).Path
    if ((Split-Path $resolved -Parent) -eq (Resolve-Path $env:TEMP).Path -and
        (Split-Path $resolved -Leaf) -match '^zsnes137n-[0-9a-f-]{36}$') {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
