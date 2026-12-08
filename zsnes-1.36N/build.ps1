# Run from an x86 MSVC developer shell. All intermediates go in Temp.
param(
    [string]$ZlibInclude,
    [string]$Zlib,
    [string]$Assembler = "nasm",
    [string]$OutputPath = "$PSScriptRoot/zsnes136n.exe"
)
$ErrorActionPreference = "Stop"
# Without -Zlib and -ZlibInclude, build x86 zlib from the pinned third_party/zlib submodule.
if (!$ZlibInclude -xor !$Zlib) { throw 'Pass both -ZlibInclude and -Zlib, or neither.' }
$builtZlib = !$Zlib
if ($builtZlib) {
    $ZlibInclude = Join-Path $PSScriptRoot '../third_party/zlib'
    if (!(Test-Path -LiteralPath "$ZlibInclude/zlib.h")) { throw 'Initialize the zlib submodule with git submodule update --init third_party/zlib.' }
}
$include = (Resolve-Path -LiteralPath $ZlibInclude).Path
. "$PSScriptRoot/../third_party/build-zlib.ps1"
$exe = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath)
$src = (Resolve-Path "$PSScriptRoot/../zsnes-1.36/src").Path
$obj = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("zsnes136n-" + [guid]::NewGuid()))
function Invoke-Checked($program, [string[]]$arguments) {
    & $program @arguments
    if ($LASTEXITCODE -ne 0) { throw "$program failed ($LASTEXITCODE)" }
}
Push-Location $src
try {
    if ($builtZlib) {
        $z = Build-Zlib $include $obj.FullName
    } else { $z = (Resolve-Path -LiteralPath $Zlib).Path }
    $objects = @()
    foreach ($entry in ((Get-Content -Raw link.win32) -split '\s+' -like '*.obj')) {
        $stem = $entry.Substring(0, $entry.Length - 4)
        $target = Join-Path $obj.FullName ($entry -replace '[\\/]', '_')
        if (Test-Path "$stem.asm") {
            Invoke-Checked $Assembler @('-I./','-f','win32','-D__WIN32__','-DZSNES_136N','-o',$target,"$stem.asm")
        } else {
            $source = if (Test-Path "$stem.cpp") { "$stem.cpp" } else { "$stem.c" }
            Invoke-Checked cl @('/nologo','/c','/O2','/MT','/D__WIN32__','/DZSNES_136N',"/I$include","/Fo$target",$source)
        }
        $objects += $target
    }
    $replay = Join-Path $obj.FullName 'netreplay.obj'
    Invoke-Checked cl @('/nologo','/c','/O2','/MT',"/Fo$replay",'win/netreplay.c')
    $objects += $replay
    $sa1 = Join-Path $obj.FullName 'sa1dma.obj'
    Invoke-Checked cl @('/nologo','/c','/O2','/MT',"/Fo$sa1",'chips/sa1dma.c')
    $objects += $sa1
    if ([IO.Path]::GetExtension($z) -eq '.dll') {
        # Generate the x86 cdecl import library from the DLL's actual exports.
        $dll = [IO.Path]::GetFileName($z)
        $def = Join-Path $obj.FullName 'zlib.def'
        $exports = & dumpbin /nologo /exports $z | ForEach-Object {
            if ($_ -match '^\s*\d+\s+[\dA-F]+\s+[\dA-F]+\s+(\w+)\s*$') { $matches[1] }
        }
        if ($exports -notcontains 'gzopen') { throw "Expected x86 zlib exports in $z" }
        @("LIBRARY $dll","EXPORTS") + $exports | Set-Content -Encoding ascii $def
        $lib = Join-Path $obj.FullName 'zlib.lib'
        Invoke-Checked lib @('/nologo',"/def:$def",'/machine:x86',"/out:$lib")
    } else { $lib = $z }

    $res = Join-Path $obj.FullName 'zsnes.res'
    Invoke-Checked rc @('/nologo','/i','win','/fo',$res,'win/zsnes.rc')
    Invoke-Checked link (@('/nologo',"/out:$exe",'/machine:x86','/subsystem:windows','/section:.text,erw','/safeseh:no','/dynamicbase:no','/nxcompat:no') + $objects + @($res,$lib,'wsock32.lib','user32.lib','gdi32.lib','shell32.lib','winmm.lib','ddraw.lib','dxguid.lib','dsound.lib','dinput8.lib','legacy_stdio_definitions.lib'))
    if ($dll) {
        $destination = Join-Path (Split-Path $exe -Parent) $dll
        if ($z -ne $destination) { Copy-Item -LiteralPath $z -Destination $destination }
    }
    Write-Output $exe
} finally {
    Pop-Location
    # The directory was allocated exclusively for this invocation.
    $resolved = (Resolve-Path -LiteralPath $obj.FullName).Path
    if ((Split-Path $resolved -Parent) -eq (Resolve-Path $env:TEMP).Path -and
        (Split-Path $resolved -Leaf) -match '^zsnes136n-[0-9a-f-]{36}$') {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
