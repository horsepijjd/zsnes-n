# Register the emulator for zsnes:// game links for the current Windows account.
param([string]$ClientExe = "$PSScriptRoot\zsnes138n.exe")
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path -LiteralPath $ClientExe).Path
$key = 'HKCU:\Software\Classes\zsnes'
$command = '"' + $exe + '" "%1"'
if (Test-Path -LiteralPath $key) {
    $current = Get-Item -LiteralPath "$key\shell\open\command" -ErrorAction SilentlyContinue
    if (!$current -or $current.GetValue('') -ne $command) {
        throw "An existing zsnes:// handler is registered. Review $key before changing it."
    }
}
New-Item -Path "$key\shell\open\command" -Force | Out-Null
Set-Item -LiteralPath $key -Value 'URL:ZSNES netplay'
New-ItemProperty -LiteralPath $key -Name 'URL Protocol' -Value '' -Force | Out-Null
Set-Item -LiteralPath "$key\shell\open\command" -Value $command
"Registered zsnes:// with $exe"
