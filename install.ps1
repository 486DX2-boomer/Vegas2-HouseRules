# Copies build\dinput8.dll into the game's Binaries folder. HouseRules.ini is left alone (the mod
# creates it on first start if it's missing).
#
#   .\install.bat                     find the game through Steam
#   .\install.bat "D:\Games\...\Rainbow Six Vegas 2\Binaries"
param([string]$GameDir)
$ErrorActionPreference = 'Stop'

function Find-GameDir {
    $steam = (Get-ItemProperty -Path 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath
    if (-not $steam) { return $null }
    $libraries = @($steam)
    $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
    if (Test-Path $vdf) {
        foreach ($m in [regex]::Matches((Get-Content $vdf -Raw), '"path"\s+"([^"]+)"')) {
            $libraries += $m.Groups[1].Value -replace '\\\\', '\'
        }
    }
    foreach ($lib in $libraries) {
        $dir = Join-Path $lib 'steamapps\common\Rainbow Six Vegas 2\Binaries'
        if (Test-Path (Join-Path $dir 'R6Vegas2_Game.exe')) { return $dir }
    }
    return $null
}

$dll = Join-Path $PSScriptRoot 'build\dinput8.dll'
if (-not (Test-Path $dll)) { throw "build\dinput8.dll not found. Run build.bat first." }

if (-not $GameDir) { $GameDir = Find-GameDir }
if (-not $GameDir -or -not (Test-Path (Join-Path $GameDir 'R6Vegas2_Game.exe'))) {
    throw "Couldn't find the game's Binaries folder. Pass it as an argument: install.bat `"<path to Binaries>`""
}

if (Get-Process -Name 'R6Vegas2_Game' -ErrorAction SilentlyContinue) {
    throw "The game is running, so dinput8.dll is locked. Quit the game and run install.bat again."
}

Copy-Item -Path $dll -Destination $GameDir -Force
# A debug build's symbols, for reading its crash dumps
$pdb = Join-Path $PSScriptRoot 'build\dinput8.pdb'
$installedPdb = Join-Path $GameDir 'dinput8.pdb'
if ((Test-Path $pdb) -and (Get-Item $pdb).LastWriteTime -gt (Get-Item $dll).LastWriteTime.AddSeconds(-5)) {
    Copy-Item -Path $pdb -Destination $GameDir -Force
} elseif (Test-Path $installedPdb) {
    Remove-Item $installedPdb
}
$built = (Get-Item $dll).LastWriteTime
Write-Host "Installed dinput8.dll (built $built) to $GameDir"
