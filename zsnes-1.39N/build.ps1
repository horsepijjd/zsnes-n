param([string]$Assembler = 'nasm', [string]$OutputPath, [switch]$Benchmark, [switch]$CryptoTest,
    [string]$Clang = 'clang.exe', [string]$Python = 'python', [switch]$VC6, [string]$CMake = 'cmake')
& "$PSScriptRoot/../zsnes-1.37N/build.ps1" -Assembler $Assembler -Clang $Clang -Python $Python -Release 139 -OutputPath $OutputPath -Benchmark:$Benchmark -CryptoTest:$CryptoTest -VC6:$VC6 -CMake $CMake
