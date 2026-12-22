# Cross-build ZSNES-N for DOS with a Windows-hosted DJGPP toolchain.
param(
    [string]$Djgpp = 'C:\djgpp',
    [string]$Make = 'make',
    [string]$CMake = 'cmake',
    [string]$Python = 'python',
    [switch]$OfflineCA,
    [switch]$Benchmark,
    [switch]$CryptoTest,
    [string]$Assembler = 'nasm',
    [ValidateSet('137','138','139')][string]$Release = '137',
    [string]$OutputPath,
    [string]$Watt32 = "$PSScriptRoot/../watt32",
    [string]$LegacyObjects = "$PSScriptRoot/../zsnes-1.36/src/obj",
    # Stubs that carry their own DPMI host. Each found stub adds a variant
    # named zs<release>cw.exe (CWSDPMI) or zs<release>pm.exe (PMODE/DJ).
    [string]$CwsdStub = "$PSScriptRoot/../DOS_TESTING_STUFF/cwsdpmi/bin/CWSDSTUB.EXE",
    [string]$PmodStub = "$PSScriptRoot/../DOS_TESTING_STUFF/pmodedj/BIN/PMODSTUB.EXE"
)
$ErrorActionPreference = 'Stop'
if ($Benchmark -and $Release -ne '139') { throw 'The crypto benchmark requires release 139.' }
if ($CryptoTest -and $Release -ne '139') { throw 'The crypto test suite requires release 139.' }
if (!$OutputPath) { $OutputPath = "$PSScriptRoot/../zsnes-1.$($Release.Substring(1))N/zs${Release}dos.exe" }
$OutputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath)
$stubs = @(@{Stub=$CwsdStub; Suffix='cw'}, @{Stub=$PmodStub; Suffix='pm'})
foreach ($variant in $stubs) {
    if ($variant.Stub -and (Test-Path -LiteralPath $variant.Stub -PathType Leaf)) {
        $variant.Stub = (Resolve-Path -LiteralPath $variant.Stub).Path
    } else {
        $variant.Stub = $null
    }
}
$objects = foreach ($name in 'dosbuff.o', 'ipx.o', 'zipx.o') {
    $path = Join-Path $LegacyObjects $name
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Missing $path. Pass -LegacyObjects pointing to src/obj in the original ZSNES 1.36 source archive."
    }
    (Resolve-Path -LiteralPath $path).Path
}
if (!(Test-Path -LiteralPath $Watt32 -PathType Container)) {
    throw 'Pass -Watt32 pointing to an extracted Watt-32 source tree.'
}
$Djgpp = (Resolve-Path -LiteralPath $Djgpp).Path
$makeExe = (Get-Command $Make -CommandType Application).Source
$asmExe = (Get-Command $Assembler -CommandType Application).Source
$prefix = 'i586-pc-msdosdjgpp'
$compiler = Join-Path $Djgpp "bin/$prefix-gcc.exe"
if (!(Test-Path -LiteralPath $compiler)) { throw "Missing DJGPP compiler at $compiler" }
# Internet netplay links Watt-32. Build the library on first use.
$wattRoot = (Resolve-Path -LiteralPath $Watt32).Path
if (!(Test-Path -LiteralPath (Join-Path $wattRoot 'lib/libwatt.a'))) {
    & "$PSScriptRoot/build-watt32.ps1" -Djgpp $Djgpp -Make $makeExe -Watt32 $wattRoot | Out-Null
}
$src = (Resolve-Path "$PSScriptRoot/../zsnes-1.36/src").Path
$deps = (Resolve-Path "$PSScriptRoot/../third_party").Path
if (!(Test-Path -LiteralPath "$deps/zlib/zlib.h")) { throw 'Initialize zlib 1.4 with git submodule update --init third_party/zlib.' }
$burn = (Resolve-Path "$PSScriptRoot/../zsnes_1_51/src/effects/burn.c").Path
$build = New-Item -Type Directory (Join-Path $env:TEMP ('zsnes-dos-' + [guid]::NewGuid()))
$oldPath = $env:Path
$oldPrefix = $env:GCC_EXEC_PREFIX
$oldDjdir = $env:DJDIR
function Invoke-CryptoTool($program, [string[]]$arguments) {
    & $program @arguments
    if ($LASTEXITCODE) { throw "$program failed ($LASTEXITCODE)" }
}
Push-Location $build.FullName
try {
    Copy-Item -LiteralPath $src -Destination src -Recurse
    Set-Location src
    Copy-Item -LiteralPath $burn -Destination burn137.c
    Get-ChildItem -File -Recurse -Filter *.o | Remove-Item
    New-Item -ItemType Directory -Force obj | Out-Null
    Copy-Item -LiteralPath $objects -Destination obj
    $env:DJDIR = Join-Path $Djgpp $prefix
    $env:GCC_EXEC_PREFIX = (Join-Path $Djgpp 'lib/gcc/').Replace('\','/')
    $env:Path = "$(Split-Path $asmExe);$Djgpp/bin;$env:DJDIR/bin;$oldPath"
    # Windows PowerShell treats redirected compiler warnings as error records.
    $ErrorActionPreference = 'Continue'
    $cryptoOptions = @()
    if ($Release -eq '139') {
        $wolf = "$deps/wolfssl"
        $curl = "$deps/curl"
        if (!(Test-Path -LiteralPath "$wolf/CMakeLists.txt") -or
            (!$OfflineCA -and !(Test-Path -LiteralPath "$curl/CMakeLists.txt"))) {
            throw 'Initialize both third_party/wolfssl and third_party/curl for ZSNES 1.39N DOS.'
        }
        $stage = Join-Path $build.FullName 'tls'
        $wolfBuild = Join-Path $build.FullName 'wolfssl'
        $curlBuild = Join-Path $build.FullName 'curl'
        $wattInclude = $wattRoot.Replace('\','/') + '/inc'
        $wolfHeader = $deps.Replace('\','/') + '/dos-wolfssl.h'
        $crossBin = $Djgpp.Replace('\','/') + "/bin/$prefix"
        $common = @('-G','MinGW Makefiles',"-DCMAKE_MAKE_PROGRAM=$($makeExe.Replace('\','/'))",'-DCMAKE_SYSTEM_NAME=DOS',
            '-DDOS=ON','-DCMAKE_SYSTEM_PROCESSOR=i586',"-DCMAKE_C_COMPILER=$crossBin-gcc.exe",
            "-DCMAKE_ASM_COMPILER=$crossBin-gcc.exe","-DCMAKE_AR=$crossBin-ar.exe",
            "-DCMAKE_RANLIB=$crossBin-ranlib.exe",'-DCMAKE_BUILD_TYPE=Release')
        $seed = '-DNO_WRITEV -DCUSTOM_RAND_GENERATE_SEED=DOSNetRandomSeed'
        Invoke-CryptoTool $CMake ($common + @('-S',$wolf,'-B',$wolfBuild,'-C',"$deps/build-wolfssl.cmake",
            "-DCMAKE_INSTALL_PREFIX=$stage","-DCMAKE_C_FLAGS=-I$wattInclude -include $wolfHeader -march=i486 -Wno-error=stringop-overread $seed -DSendData=wolfSSL_InternalSendData",
            '-DWOLFSSL_SYS_CA_CERTS=no','-DWOLFSSL_SINGLE_THREADED=yes','-DWOLFSSL_SESSION_TICKET=yes'))
        Invoke-CryptoTool $CMake @('--build',$wolfBuild,'--parallel','4')
        Invoke-CryptoTool $CMake @('--install',$wolfBuild)
        $wolfLibrary = Get-ChildItem -LiteralPath "$stage/lib" -File |
            Where-Object { $_.Name -in 'libwolfssl.a','wolfssl.lib' } | Select-Object -First 1
        if (!$wolfLibrary) { throw 'The DOS wolfSSL static archive is missing.' }
        $wolfArchive = "../tls/lib/$($wolfLibrary.Name)"
        $caArgs = @('-B',"$PSScriptRoot/../zsnes-1.39N/mkca.py","$($build.FullName)/rootca.h")
        if ($OfflineCA) {
            Invoke-CryptoTool $Python ($caArgs + '--offline')
            $cryptoOptions = @("CRYPTO_CFLAGS=-I../tls/include -I.. -include $wolfHeader -DZSNES_OFFLINE_CA $seed",
                "CRYPTO_LIBS=$wolfArchive")
        } else {
            $curlDisabled = 'ALTSVC','COOKIES','DICT','DOH','FILE','FTP','GOPHER','HSTS','HTTP_AUTH',
                'IMAP','IPFS','LDAP','LDAPS','MIME','MQTT','POP3','RTSP','SMTP','TELNET','TFTP','WEBSOCKETS' |
                ForEach-Object { "-DCURL_DISABLE_$_=ON" }
            Invoke-CryptoTool $CMake ($common + @('-S',$curl,'-B',$curlBuild,"-DWATT_ROOT=$($wattRoot.Replace('\','/'))",
                "-DCMAKE_PREFIX_PATH=$stage","-DWOLFSSL_INCLUDE_DIR=$stage/include","-DWOLFSSL_LIBRARY=$($wolfLibrary.FullName.Replace('\','/'))",
                '-DCMAKE_C_FLAGS=-march=i486','-DHAVE_POLL=OFF',
                '-DHAVE_FCNTL=OFF','-DHAVE_FCNTL_O_NONBLOCK=OFF','-DHAVE_IOCTL_FIONBIO=ON',
                '-DCURL_USE_WOLFSSL=ON','-DCURL_USE_OPENSSL=OFF','-DBUILD_SHARED_LIBS=OFF','-DBUILD_STATIC_LIBS=ON',
                '-DBUILD_CURL_EXE=OFF','-DBUILD_TESTING=OFF','-DCURL_DISABLE_INSTALL=ON','-DHAVE_STRUCT_SOCKADDR_STORAGE=ON',
                '-DCURL_DISABLE_SOCKETPAIR=ON','-DENABLE_UNIX_SOCKETS=OFF',
                '-DENABLE_THREADED_RESOLVER=OFF','-DCURL_USE_LIBPSL=OFF','-DCURL_USE_LIBSSH2=OFF',
                '-DCURL_USE_LIBSSH=OFF','-DCURL_ZLIB=OFF','-DCURL_BROTLI=OFF','-DCURL_ZSTD=OFF','-DUSE_NGHTTP2=OFF') + $curlDisabled)
            Invoke-CryptoTool $CMake @('--build',$curlBuild,'--parallel','4','--target','libcurl_static')
            $curlLibrary = Get-ChildItem -LiteralPath "$curlBuild/lib" -File |
                Where-Object { $_.Name -match '^(lib)?curl.*\.(a|lib)$' } | Select-Object -First 1
            if (!$curlLibrary) { throw 'The DOS libcurl static archive is missing.' }
            Invoke-CryptoTool $Python $caArgs
            $cryptoOptions = @("CRYPTO_CFLAGS=-I../tls/include -I`"$curl/include`" -I.. -include $wolfHeader -DCURL_STATICLIB $seed",
                "CRYPTO_LIBS=`"$($curlLibrary.FullName.Replace('\','/'))`" $wolfArchive")
        }
    }
    New-Item -ItemType Directory ../zlib | Out-Null
    Copy-Item -Path "$deps/zlib/*.c","$deps/zlib/*.h","$deps/zlib-sources.mk" -Destination ../zlib
    # Watt-32 has its own inflate symbols. Prefix the emulator's zlib symbols.
    & $makeExe -j4 -C ../zlib -f "$deps/zlib.mk" "CC=$prefix-gcc" "AR=$prefix-ar" 'CFLAGS=-O2 -march=i486' ZLIB_CPPFLAGS=-DZ_PREFIX
    if ($LASTEXITCODE) { throw "DOS zlib build failed ($LASTEXITCODE)" }
    # PCI sound card drivers (MPXPLAY through SBEMU) for SoundDevice=1.
    $sbemu = "$deps/sbemu"
    if (!(Test-Path -LiteralPath "$sbemu/mpxplay/au_cards/au_cards.c")) {
        throw 'Initialize the PCI sound drivers with git submodule update --init third_party/sbemu.'
    }
    foreach ($dir in 'au_cards','ctxfi','emu10k1','trident','als4000','oxygen','maestro3','fixed') {
        New-Item -ItemType Directory -Force "../aucard/$dir" | Out-Null
    }
    # See third_party/sbemu.mk: the ICH driver needs all 32 buffer descriptors.
    $ich = [IO.File]::ReadAllText("$sbemu/mpxplay/au_cards/sc_ich.c")
    $fixed = $ich.Replace('#define ICH_DMABUF_PERIODS   8 ', '#define ICH_DMABUF_PERIODS  32 ')
    # The AC97 clock check times about 45 ms of playback with the 55 ms BIOS
    # tick and applies a wrong correction. VSBHDA 1.8 removed it for this reason.
    $fixed = $fixed.Replace('if((card->device_type==DEVICE_INTEL) && !card->ac97_clock_detected)', 'if(0)')
    if ($fixed -eq $ich -or $fixed.Contains('!card->ac97_clock_detected)')) {
        throw 'The SBEMU ICH driver no longer matches the fixes in build-dos.ps1.'
    }
    [IO.File]::WriteAllText((Join-Path (Resolve-Path ../aucard/fixed) 'sc_ich.c'), $fixed)
    & $makeExe -j4 -C ../aucard -f "$deps/sbemu.mk" "SBEMU_DIR=$($sbemu.Replace('\','/'))" "CC=$prefix-gcc" "AR=$prefix-ar" 'CFLAGS=-Os -march=i486'
    if ($LASTEXITCODE) { throw "DOS sound card driver build failed ($LASTEXITCODE)" }
    $targets = @('zsnes.exe')
    if ($Benchmark) {
        Copy-Item -LiteralPath "$PSScriptRoot/../zsnes-1.39N/netbench.c" -Destination netbench.c
        $targets += 'netbench.exe'
    }
    if ($CryptoTest) {
        Copy-Item -LiteralPath "$PSScriptRoot/../zsnes-1.39N/dostest.c" -Destination dostest.c
        $targets += 'dostest.exe'
    }
    & $makeExe -j4 -f makefile.dos "RELEASE=$Release" "CC=$prefix-gcc" "ASM=$(Split-Path $asmExe -Leaf)" BURN_SOURCE=burn137.c "WATT32=$($wattRoot.Replace('\','/'))" ZLIB_DIR=../zlib "SBEMU_DIR=$($sbemu.Replace('\','/'))" AUCARD_DIR=../aucard @cryptoOptions @targets
    $code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($code) { throw "DOS build failed ($code)" }
    & (Join-Path $Djgpp "bin/$prefix-objdump.exe") -f zsnes.exe
    if ($LASTEXITCODE) { throw 'Could not inspect the linked DOS executable' }
    New-Item -ItemType Directory -Force (Split-Path $OutputPath -Parent) | Out-Null
    Copy-Item -LiteralPath zsnes.exe -Destination $OutputPath -Force
    if ($Benchmark) {
        Copy-Item -LiteralPath netbench.exe -Destination (Join-Path (Split-Path $OutputPath -Parent) 'netbench.exe') -Force
    }
    if ($CryptoTest) {
        Copy-Item -LiteralPath dostest.exe -Destination (Join-Path (Split-Path $OutputPath -Parent) 'dostest.exe') -Force
    }
    # Bind the COFF image to each stub so no separate DPMI host is needed.
    $stubs = @($stubs | Where-Object { $_.Stub })
    if (!$stubs.Count) { return }
    & (Join-Path $Djgpp "$prefix/bin/exe2coff.exe") zsnes.exe
    if ($LASTEXITCODE -or !(Test-Path -LiteralPath zsnes)) { throw 'exe2coff failed' }
    $coff = [IO.File]::ReadAllBytes((Resolve-Path zsnes).Path)
    foreach ($variant in $stubs) {
        $stub = [IO.File]::ReadAllBytes($variant.Stub)
        $target = Join-Path (Split-Path $OutputPath -Parent) "zs$Release$($variant.Suffix).exe"
        $out = [IO.File]::Create($target)
        try { $out.Write($stub,0,$stub.Length); $out.Write($coff,0,$coff.Length) } finally { $out.Dispose() }
        Get-Item -LiteralPath $target
    }
} finally {
    Pop-Location
    $env:Path = $oldPath
    $env:GCC_EXEC_PREFIX = $oldPrefix
    $env:DJDIR = $oldDjdir
    $path = (Resolve-Path -LiteralPath $build.FullName).Path
    if ((Split-Path $path -Parent) -eq (Resolve-Path $env:TEMP).Path -and
        (Split-Path $path -Leaf) -match '^zsnes-dos-[0-9a-f-]{36}$') {
        Remove-Item -LiteralPath $path -Recurse -Force
    }
}
