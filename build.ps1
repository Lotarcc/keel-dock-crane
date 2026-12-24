<# Builds Dock Crane.
   .\build.ps1             build into build\mods\DockCrane
   .\build.ps1 -Install    ... and copy it into the game. A running game loads the new version by itself
   .\build.ps1 -Test       the offline tests; no game needed
   .\build.ps1 -Pack       ... and make the zip that players download
   -Sdk <folder>           a Keel SDK or a checkout of keel-tlc. Normally ..\keel-tlc or ..\keel if there is one,
                           else the released SDK this mod was made for is downloaded once into build\sdk
   -Game <folder>          the game's folder, if it is not found by itself #>
param([switch]$Install, [switch]$Test, [switch]$Pack, [string]$Sdk, [string]$Game)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$out = "$root/build"
$sdkVersion = '0.9.0'
$sdkHash = '0de64d52775351c589e640b6eb7113b71be8267ac80bf6b89cf962fe5c15a320' # SHA-256 of keel-sdk-<version>.zip

if (-not $Sdk) { $Sdk = "$root/../keel-tlc", "$root/../keel" | Where-Object { Test-Path "$_/include/keel/keel.hpp" } | Select-Object -First 1 }
if (-not $Sdk) {
    $Sdk = "$out/sdk/$sdkVersion"
    if (-not (Test-Path "$Sdk/include/keel/keel.hpp")) {
        New-Item -ItemType Directory -Force "$out/sdk" | Out-Null
        $zip = "$out/sdk/keel-sdk-$sdkVersion.zip"
        Invoke-WebRequest "https://github.com/Lotarcc/keel-tlc/releases/download/v$sdkVersion/keel-sdk-$sdkVersion.zip" -OutFile $zip
        if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne $sdkHash) { Remove-Item $zip; throw "The downloaded SDK is not the one this mod was made for (SHA-256 $sdkHash)." }
        Expand-Archive $zip $Sdk -Force
    }
}
$Sdk = (Resolve-Path $Sdk).Path

if (-not (Get-Command cl.exe -ErrorAction Ignore)) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { throw 'Visual Studio or its Build Tools with C++ are required.' }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'The C++ build tools are not installed.' }
    $env:PATH += ";$(Split-Path $vswhere)"
    cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] }
    }
}
function Compile($target, [string[]]$source, [string[]]$options) {
    $obj = "$out/obj/$([IO.Path]::GetFileNameWithoutExtension($target))"
    New-Item -ItemType Directory -Force $obj, (Split-Path $target) | Out-Null
    # PDBALTPATH: only the file name goes into the binary, not the folder it was built in
    $log = & cl.exe /nologo /std:c++20 /utf-8 /permissive- /Zc:preprocessor /EHsc /O2 /GL /Zi /MT /W3 /WX /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN "/I$Sdk/include" @options `
        "/Fo$obj/" "/Fd$obj/" "/Fe$target" @source /link /LTCG /INCREMENTAL:NO /OPT:REF /OPT:ICF /DEBUG "/PDB:$obj/$([IO.Path]::GetFileNameWithoutExtension($target)).pdb" `
        '/PDBALTPATH:%_PDB%' "/IMPLIB:$obj/import.lib" user32.lib 2>&1
    if ($LASTEXITCODE) { $log | Out-Host; throw "$(Split-Path $target -Leaf) failed to build." }
}

if ($Test) {
    Compile "$out/tests.exe" (Get-ChildItem "$root/tests/*.cpp").FullName
    & "$out/tests.exe" "$root"
    if ($LASTEXITCODE) { throw 'Tests failed.' }
    return
}
$mod = "$out/mods/DockCrane"
if (Test-Path $mod) { Remove-Item $mod -Recurse -Force }
Compile "$mod/DockCrane.dll" (Get-ChildItem "$root/src/*.cpp").FullName '/LD'
Copy-Item "$root/mod.ini", "$root/settings.ini", "$root/config.ini", "$root/LICENSE", "$root/model" $mod -Recurse
"Built into $mod"

if ($Install) {
    $places = @($Game, $env:TLC_GAME) | Where-Object { $_ } | Select-Object -First 1
    if (-not $places) {
        $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction Ignore).SteamPath
        if ($steam) {
            $places = Select-String "$steam\steamapps\libraryfolders.vdf" -Pattern '"path"\s+"([^"]+)"' |
                ForEach-Object { "$($_.Matches[0].Groups[1].Value -replace '\\\\', '\')\steamapps\common\Voyage" }
        }
    }
    $keel = $places | ForEach-Object { "$_\Voyage\Binaries\Win64\keel" } | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $keel) { throw 'The game with Keel in it was not found. Pass -Game "<path to the Voyage folder>".' }
    New-Item -ItemType Directory -Force "$keel\mods\DockCrane" | Out-Null
    Copy-Item "$mod\*" "$keel\mods\DockCrane" -Recurse -Force
    "Installed into $keel\mods\DockCrane"
}
if ($Pack) { # laid out from the game folder, so that any mod manager can unpack it there
    $version = [regex]::Match((Get-Content "$root/mod.ini" -Raw), '(?m)^version\s*=\s*(\S+)').Groups[1].Value
    $stage = "$out/pack/Voyage/Binaries/Win64/keel/mods"
    if (Test-Path "$out/pack") { Remove-Item "$out/pack" -Recurse -Force }
    New-Item -ItemType Directory -Force $stage | Out-Null
    Copy-Item $mod $stage -Recurse
    Rename-Item "$stage/DockCrane/LICENSE" LICENSE.txt
    Compress-Archive "$out/pack/Voyage" "$out/DockCrane-$version.zip" -Force
    "Packed $out/DockCrane-$version.zip"
}
