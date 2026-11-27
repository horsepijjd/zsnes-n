# Cross-build the 1.37N DOS executable with a Windows-hosted DJGPP toolchain.
param(
    [string]$Djgpp = 'C:\djgpp',
    [string]$Make = 'make',
    [string]$Assembler = 'nasm',
    [ValidateSet('137','138')][string]$Release = '137',
    [string]$OutputPath
)
$ErrorActionPreference = 'Stop'
if ($OutputPath) { $OutputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath) }
$makeExe = (Get-Command $Make -CommandType Application).Source
$asmExe = (Get-Command $Assembler -CommandType Application).Source
$prefix = 'i586-pc-msdosdjgpp'
$compiler = Join-Path $Djgpp "bin/$prefix-gcc.exe"
if (!(Test-Path -LiteralPath $compiler)) { throw "Missing DJGPP compiler at $compiler" }
$src = (Resolve-Path "$PSScriptRoot/../zsnes-1.36/src").Path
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
    # The three original DOS library objects are supplied only as binaries.
    Get-ChildItem -File -Recurse -Filter *.o | Where-Object DirectoryName -ne (Resolve-Path obj).Path | Remove-Item
    $env:DJDIR = Join-Path $Djgpp $prefix
    $env:GCC_EXEC_PREFIX = (Join-Path $Djgpp 'lib/gcc/').Replace('\','/')
    $env:Path = "$(Split-Path $asmExe);$Djgpp/bin;$env:DJDIR/bin;$oldPath"
    # Windows PowerShell treats redirected compiler warnings as error records.
    $ErrorActionPreference = 'Continue'
    & $makeExe -j4 -f makefile.dos "RELEASE=$Release" "CC=$prefix-gcc" "ASM=$(Split-Path $asmExe -Leaf)" BURN_SOURCE=burn137.c
    $code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($code) { throw "DOS build failed ($code)" }
    & (Join-Path $Djgpp "bin/$prefix-objdump.exe") -f zsnes.exe
    if ($LASTEXITCODE) { throw 'Could not inspect the linked DOS executable' }
    if (!$OutputPath) { $OutputPath = "$PSScriptRoot/../zsnes-1.$($Release.Substring(1))N/zs${Release}dos.exe" }
    Copy-Item -LiteralPath zsnes.exe -Destination $OutputPath -Force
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
