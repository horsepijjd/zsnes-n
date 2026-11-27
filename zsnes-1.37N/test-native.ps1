# Run in an x86 MSVC developer shell.
param([string]$Python = "python")
$ErrorActionPreference = 'Stop'
$src = (Resolve-Path "$PSScriptRoot/../zsnes-1.36/src").Path
$burn = (Resolve-Path "$PSScriptRoot/../zsnes_1_51/src/effects/burn.c").Path
$testDir = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("zsnes137-tests-" + [guid]::NewGuid()))
Push-Location $testDir.FullName
try {
    & cl /nologo /O2 /MT /Fecore.exe "$PSScriptRoot/tests/core.c" "$src/win/release137.c" "$src/chips/sa1dma.c" "$src/water.c" "$src/smoke.c" "$src/fixsin.c" $burn
    if ($LASTEXITCODE) { throw "Native test compilation failed" }
    & ./core.exe
    if ($LASTEXITCODE) { throw "Core regression failed" }
    & $Python "$PSScriptRoot/test-archives.py"
    if ($LASTEXITCODE) { throw "Archive regression failed" }
} finally {
    Pop-Location
    $resolved = (Resolve-Path -LiteralPath $testDir.FullName).Path
    if ((Split-Path $resolved -Parent) -eq (Resolve-Path $env:TEMP).Path -and
        (Split-Path $resolved -Leaf) -match '^zsnes137-tests-[0-9a-f-]{36}$') {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
