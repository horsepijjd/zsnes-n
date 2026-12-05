# Build watt32/lib/libwatt.a with the Windows-hosted DJGPP cross compiler.
# This performs the DJGPP steps of watt32/src/configur.bat directly and
# writes cflags.h itself, because the generated rule assumes a POSIX shell.
# GCC 10 and later need -fcommon for the tentative definitions in Watt-32's headers.
param(
    [string]$Djgpp = 'C:\djgpp',
    [string]$Make = 'make',
    [string]$Watt32 = "$PSScriptRoot/../watt32"
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $Watt32).Path
$makeExe = (Get-Command $Make -CommandType Application).Source
$prefix = 'i586-pc-msdosdjgpp'
if (!(Test-Path -LiteralPath (Join-Path $Djgpp "bin/$prefix-gcc.exe"))) { throw "Missing DJGPP compiler in $Djgpp" }
$util = Join-Path $root 'util/win32'
$oldPath, $oldPrefix, $oldDjdir, $oldRoot = $env:Path, $env:GCC_EXEC_PREFIX, $env:DJDIR, $env:WATT_ROOT
Push-Location (Join-Path $root 'src')
try {
    function Invoke-Checked($program, [string[]]$arguments) {
        & $program @arguments
        if ($LASTEXITCODE) { throw "$program failed ($LASTEXITCODE)" }
    }
    $env:WATT_ROOT = $root
    New-Item -ItemType Directory -Force build/djgpp | Out-Null
    Invoke-Checked (Join-Path $util mkmake.exe) @('-o','djgpp.mak','-d','build\djgpp','makefile.all','DJGPP','FLAT')
    $sources = (Get-ChildItem *.c, *.h).Name
    $dependencies = & (Join-Path $util mkdep.exe) '-s.o' '-p$(OBJDIR)/' @sources
    if ($LASTEXITCODE) { throw 'mkdep failed' }
    @($dependencies) + 'neterr.c: build/djgpp/syserr.c' | Set-Content -Encoding ascii build/djgpp/watt32.dep
    $syserr = & (Join-Path $util dj_err.exe) -s
    if ($LASTEXITCODE) { throw 'dj_err -s failed' }
    $syserr | Set-Content -Encoding ascii build/djgpp/syserr.c
    $errnos = & (Join-Path $util dj_err.exe) -e
    if ($LASTEXITCODE) { throw 'dj_err -e failed' }
    $errnos | Set-Content -Encoding ascii ../inc/sys/djgpp.err
    $cflags = 'build/djgpp/cflags.h'
    @('const char *w32_cflags = "-O2 -g -I. -I../inc -W -Wall -Wno-strict-aliasing -DWATT32_BUILD -fcommon";',
      "const char *w32_cc     = `"$prefix-gcc`";") | Set-Content -Encoding ascii $cflags
    # Newer than djgpp.mak, so make keeps this copy.
    (Get-Item $cflags).LastWriteTime = (Get-Date).AddMinutes(1)
    $env:DJDIR = Join-Path $Djgpp $prefix
    $env:GCC_EXEC_PREFIX = (Join-Path $Djgpp 'lib/gcc/').Replace('\','/')
    $env:Path = "$Djgpp/bin;$oldPath"
    $ErrorActionPreference = 'Continue'
    & $makeExe -j4 -f djgpp.mak "DJ_PREFIX=$($Djgpp.Replace('\','/'))/bin/$prefix-" 'CFLAGS=-O2 -g -I. -I../inc -W -Wall -Wno-strict-aliasing -DWATT32_BUILD -fcommon' 'W32_BIN2C_=../util/win32/bin2c.exe' 'W32_NASM_=../util/win32/nasm.exe'
    $code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($code) { throw "Watt-32 build failed ($code)" }
    Get-Item -LiteralPath (Join-Path $root 'lib/libwatt.a')
} finally {
    Pop-Location
    $env:Path, $env:GCC_EXEC_PREFIX, $env:DJDIR, $env:WATT_ROOT = $oldPath, $oldPrefix, $oldDjdir, $oldRoot
}
