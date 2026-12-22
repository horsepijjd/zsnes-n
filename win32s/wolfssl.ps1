# Builds the pinned wolfSSL with VC6 for the Win32s build: the options of zsnes-1.39N's VC6 build, but with the
# single-threaded static C runtime (/ML, like the rest of the program) and without WS2_32.
# Dot-sourced by build.ps1, which provides Invoke-Checked and $CMake.
function Build-Win32sWolfSSL([string]$Source, [string]$Build, [string]$Deps) {
    $settings = $Deps.Replace('\','/') + '/vc6-wolfssl.h'
    Invoke-Checked $CMake @('-C',"$Deps/build-wolfssl.cmake",'-S',$Source,'-B',$Build,'-G','NMake Makefiles',
        '-DCMAKE_SYSTEM_NAME=Windows','-DCMAKE_SYSTEM_PROCESSOR=x86','-DCMAKE_BUILD_TYPE=Release',
        # The VC6 optimizer miscompiles ML-KEM, so build without optimization. The policy keeps CMake from
        # adding its own runtime switch: /ML comes from the flags.
        '-DCMAKE_C_FLAGS_RELEASE=/Od /ML /DNDEBUG',
        "-DCMAKE_PROJECT_INCLUDE=$Deps/wolf-i386.cmake",
        '-DCMAKE_POLICY_DEFAULT_CMP0091=OLD',
        '-DWOLFSSL_SYS_CA_CERTS=no',"-DCMAKE_C_FLAGS=/G5 /FI$settings /DSendData=wolfSSL_InternalSendData /DCUSTOM_RAND_GENERATE_SEED=WinNetRandomSeed") | Out-Null
    function Convert-LongLong([string]$text) {
        $text = $text -replace '\bunsigned long long\b','unsigned __int64' -replace '\blong long\b','__int64'
        $text -replace '\b(0[xX][0-9a-fA-F]+|\d+)[uU][lL][lL]\b','$1ui64' -replace '\b(0[xX][0-9a-fA-F]+|\d+)[lL][lL]\b','$1i64'
    }
    $override = Join-Path $Build 'vc6'
    $root = (Resolve-Path -LiteralPath $Source).Path
    $sources = @(Get-ChildItem -LiteralPath "$root\wolfssl" -Recurse -Filter *.h) + @(Get-ChildItem -LiteralPath "$root\src" -Filter *.c)
    foreach ($file in $sources) {
        $text = [IO.File]::ReadAllText($file.FullName)
        $converted = Convert-LongLong $text
        if ($converted -ne $text) {
            $target = Join-Path $override $file.FullName.Substring($root.Length + 1)
            New-Item -ItemType Directory -Path (Split-Path $target) -Force | Out-Null
            [IO.File]::WriteAllText($target, $converted)
        }
    }
    $aes = Join-Path $Build 'aes-i386.c'
    if (!(Test-Path -LiteralPath $aes)) { throw 'The adapted wolfSSL AES source is missing.' }
    [IO.File]::WriteAllText($aes, (Convert-LongLong ([IO.File]::ReadAllText($aes))))
    $flags = Join-Path $Build 'CMakeFiles/wolfssl.dir/flags.make'
    $text = [IO.File]::ReadAllText($flags)
    if ($text -notmatch '(?m)^C_FLAGS = -Wall ' -or $text -notmatch '(?m)^C_INCLUDES = ') {
        throw 'The wolfSSL CMake flags changed. Review the VC6 adaptation.'
    }
    $text = $text -replace '(?m)^C_FLAGS = -Wall ','C_FLAGS = ' -replace '(?m) -MD\s*$',' ' -replace '(?m)^C_INCLUDES = ',"C_INCLUDES = -I$override "
    [IO.File]::WriteAllText($flags, $text)
    Invoke-Checked $CMake @('--build',$Build,'--target','wolfssl')
}
