# Run from an x86 MSVC developer shell. All intermediates go in Temp.
param(
    [string]$Assembler = "nasm",
    [ValidateSet("137","138")][string]$Release = "137",
    [switch]$VC6,
    [string]$VC6Root = 'C:\MSVC600',
    [string]$DirectXSdk = "${env:ProgramFiles(x86)}\Microsoft SDKs\Windows\v7.1A",
    [string]$OutputPath
)
$ErrorActionPreference = "Stop"
if ($OutputPath) { $OutputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath) }
$src = (Resolve-Path "$PSScriptRoot/../zsnes-1.36/src").Path
$zlib = Join-Path $PSScriptRoot '../third_party/zlib'
if (!(Test-Path -LiteralPath "$zlib/zlib.h")) { throw 'Initialize zlib 1.4 with git submodule update --init third_party/zlib.' }
$zlib = (Resolve-Path -LiteralPath $zlib).Path
. "$PSScriptRoot/../third_party/build-zlib.ps1"
$obj = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("zsnes137n-" + [guid]::NewGuid()))
function Invoke-Checked($program, [string[]]$arguments) {
    # NASM and the compilers can emit warnings to stderr and still succeed.
    $ErrorActionPreference = 'Continue'
    & $program @arguments
    if ($LASTEXITCODE -ne 0) { throw "$program failed ($LASTEXITCODE)" }
}
$savedPath=$env:Path
$savedInclude=$env:INCLUDE
$savedLib=$env:LIB
Push-Location $src
try {
    $linkFlags=@('/subsystem:windows,5.01','/safeseh:no','/dynamicbase:no','/nxcompat:no')
    $runtimeLibs=@('legacy_stdio_definitions.lib')
    $arch=@('/arch:IA32')
    if ($VC6) {
        $vc=Join-Path $VC6Root 'VC98'
        $ide=Join-Path $VC6Root 'Common/MSDev98/Bin'
        $dx=New-Item -ItemType Directory (Join-Path $obj.FullName 'directx')
        foreach ($name in 'ddraw.h','dsound.h','dinput.h') {
            Copy-Item -LiteralPath (Join-Path $DirectXSdk "Include/$name") -Destination $dx.FullName
        }
        $env:Path="$vc\Bin;$ide;$env:Path"
        $env:INCLUDE="$PSScriptRoot\vc6;$($dx.FullName);$vc\Include"
        $env:LIB="$vc\Lib;$DirectXSdk\Lib"
        $arch=@('/G5')
        $linkFlags=@('/subsystem:windows,4.00')
        $runtimeLibs=@()
    }
    $zlibLibrary = Build-Zlib $zlib $obj.FullName $arch
    $objects = @()
    $asmRelease = @()
    $cRelease = @()
    if ($Release -eq "138") { $asmRelease += "-DZSNES_138N"; $cRelease += "/DZSNES_138N" }
    foreach ($entry in ((Get-Content -Raw link.win32) -split '\s+' -like '*.obj')) {
        if ($entry -in @('zip\unzip.obj', 'zip\zzip.obj')) { continue }
        $stem = $entry.Substring(0, $entry.Length - 4)
        $target = Join-Path $obj.FullName ($entry -replace '[\\/]', '_')
        if (Test-Path "$stem.asm") {
            Invoke-Checked $Assembler ($asmRelease + @('-I./','-f','win32','-D__WIN32__','-DZSNES_136N','-DZSNES_137N','-o',$target,"$stem.asm"))
        } else {
            $source = if (Test-Path "$stem.cpp") { "$stem.cpp" } else { "$stem.c" }
            Invoke-Checked cl ($cRelease + @('/nologo','/c','/O2','/MT',$arch,'/D__WIN32__','/DZSNES_136N','/DZSNES_137N',"/I$zlib","/Fo$target",$source))
        }
        $objects += $target
    }
    if ($Release -eq '138') {
        $public = Join-Path $obj.FullName 'public138.obj'
        Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,"/Fo$public",'win/public138.c')
        $objects += $public
        foreach ($name in @('netcart','netdirect')) {
            $target = Join-Path $obj.FullName "$name.obj"
            Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,"/Fo$target","win/$name.c")
            $objects += $target
        }
    }
    $replay = Join-Path $obj.FullName 'netreplay.obj'
    Invoke-Checked cl ($cRelease + @('/nologo','/c','/O2','/MT',$arch,"/Fo$replay",'win/netreplay.c'))
    $objects += $replay
    $support = Join-Path $obj.FullName 'release137.obj'
    Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,"/Fo$support",'win/release137.c')
    $objects += $support
    $sa1 = Join-Path $obj.FullName 'sa1dma.obj'
    Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,"/Fo$sa1",'chips/sa1dma.c')
    $objects += $sa1
    $burn = Join-Path $obj.FullName 'burn.obj'
    Invoke-Checked cl @('/nologo','/c','/O2','/MT',$arch,"/Fo$burn","$src/../../zsnes_1_51/src/effects/burn.c")
    $objects += $burn
    foreach ($name in @('romarchive', 'romfile')) {
        $target = Join-Path $obj.FullName "$name.obj"
        Invoke-Checked cl ($cRelease + @('/nologo','/c','/O2','/MT',$arch,"/I$zlib","/Fo$target","zip/$name.c"))
        $objects += $target
    }
    $res = Join-Path $obj.FullName 'zsnes.res'
    Invoke-Checked rc @('/i','win','/fo',$res,'win/zsnes.rc')
    $exe = Join-Path $obj.FullName 'zsnes137n.exe'
    Invoke-Checked link (@('/nologo',"/out:$exe",'/machine:x86','/section:.text,erw') + $linkFlags + $objects + @($res,$zlibLibrary,'wsock32.lib','user32.lib','gdi32.lib','shell32.lib','winmm.lib','ddraw.lib','dxguid.lib','dsound.lib','dinput8.lib') + $runtimeLibs)
    $destination = if ($Release -eq '138') { Join-Path $PSScriptRoot '../zsnes-1.38N/zsnes138n.exe' } else { Join-Path $PSScriptRoot 'zsnes137n.exe' }
    if ($VC6) { $destination=Join-Path (Split-Path $destination -Parent) "zsnes${Release}n-vc6.exe" }
    if ($OutputPath) { $destination = $OutputPath }
    Copy-Item -LiteralPath $exe -Destination $destination -Force
    Write-Output $destination
} finally {
    $env:Path=$savedPath
    $env:INCLUDE=$savedInclude
    $env:LIB=$savedLib
    Pop-Location
    # The directory was allocated exclusively for this invocation.
    $resolved = (Resolve-Path -LiteralPath $obj.FullName).Path
    if ((Split-Path $resolved -Parent) -eq (Resolve-Path $env:TEMP).Path -and
        (Split-Path $resolved -Leaf) -match '^zsnes137n-[0-9a-f-]{36}$') {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
