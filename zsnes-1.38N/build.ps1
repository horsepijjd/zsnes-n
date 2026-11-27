param([string]$Assembler = 'nasm', [switch]$VC6, [string]$OutputPath)
& "$PSScriptRoot/../zsnes-1.37N/build.ps1" -Assembler $Assembler -Release 138 -VC6:$VC6 -OutputPath $OutputPath
