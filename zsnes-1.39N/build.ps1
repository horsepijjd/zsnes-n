param([string]$Assembler = 'nasm', [string]$OutputPath, [switch]$Benchmark, [switch]$CryptoTest,
    [string]$Clang = 'clang.exe', [string]$Python = 'python')
& "$PSScriptRoot/../zsnes-1.37N/build.ps1" -Assembler $Assembler -Clang $Clang -Python $Python -Release 139 -OutputPath $OutputPath -Benchmark:$Benchmark -CryptoTest:$CryptoTest
