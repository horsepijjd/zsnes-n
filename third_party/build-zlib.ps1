function Build-Zlib([string]$Source, [string]$OutputDir, [string[]]$CompilerFlags) {
    $sources = ((Get-Content -Raw "$PSScriptRoot/zlib-sources.mk") -split '=',2)[1].Trim() -split '\s+'
    $objects = foreach ($name in $sources) {
        $target = Join-Path $OutputDir ('zlib_' + [IO.Path]::GetFileNameWithoutExtension($name) + '.obj')
        Invoke-Checked cl (@('/nologo','/c','/O2','/MT','/D_CRT_SECURE_NO_WARNINGS') + $CompilerFlags + @("/I$Source","/Fo$target","$Source/$name")) | Out-Host
        $target
    }
    $library = Join-Path $OutputDir 'zlib.lib'
    Invoke-Checked lib (@('/nologo','/machine:x86',"/out:$library") + $objects) | Out-Host
    $library
}
