# Cross-build ZSNES 1.37N or 1.38N for DOS with a Windows-hosted DJGPP toolchain.
param(
    [string]$Djgpp = 'C:\djgpp',
    [string]$Make = 'make',
    [string]$Assembler = 'nasm',
    [ValidateSet('137','138')][string]$Release = '137',
    [string]$OutputPath,
    [string]$Watt32 = "$PSScriptRoot/../watt32",
    [string]$LegacyObjects = "$PSScriptRoot/../zsnes-1.36/src/obj",
    # Stubs that carry their own DPMI host. Each found stub adds a variant
    # named zs<release>cw.exe (CWSDPMI) or zs<release>pm.exe (PMODE/DJ).
    [string]$CwsdStub = "$PSScriptRoot/../DOS_TESTING_STUFF/cwsdpmi/bin/CWSDSTUB.EXE",
    [string]$PmodStub = "$PSScriptRoot/../DOS_TESTING_STUFF/pmodedj/BIN/PMODSTUB.EXE"
)
$ErrorActionPreference = 'Stop'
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
    New-Item -ItemType Directory ../zlib | Out-Null
    Copy-Item -Path "$deps/zlib/*.c","$deps/zlib/*.h","$deps/zlib-sources.mk" -Destination ../zlib
    # Watt-32 has its own inflate symbols. Prefix the emulator's zlib symbols.
    & $makeExe -j4 -C ../zlib -f "$deps/zlib.mk" "CC=$prefix-gcc" "AR=$prefix-ar" 'CFLAGS=-O2 -march=i486' ZLIB_CPPFLAGS=-DZ_PREFIX
    if ($LASTEXITCODE) { throw "DOS zlib build failed ($LASTEXITCODE)" }
    & $makeExe -j4 -f makefile.dos "RELEASE=$Release" "CC=$prefix-gcc" "ASM=$(Split-Path $asmExe -Leaf)" BURN_SOURCE=burn137.c "WATT32=$($wattRoot.Replace('\','/'))" ZLIB_DIR=../zlib zsnes.exe
    $code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($code) { throw "DOS build failed ($code)" }
    & (Join-Path $Djgpp "bin/$prefix-objdump.exe") -f zsnes.exe
    if ($LASTEXITCODE) { throw 'Could not inspect the linked DOS executable' }
    New-Item -ItemType Directory -Force (Split-Path $OutputPath -Parent) | Out-Null
    Copy-Item -LiteralPath zsnes.exe -Destination $OutputPath -Force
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
