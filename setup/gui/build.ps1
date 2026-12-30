# Builds the Windows setup program, tests it, and checks that it needs nothing
# but Windows. Needs Visual Studio or its Build Tools (2022 or newer, with C++),
# whose own CMake and Ninja are used.
#
#   setup\gui\build.ps1                          one program that asks for the game
#   setup\gui\build.ps1 -Game mw2 -Tag v0.1.23   mw2-windows-setup.exe, of that release
param(
    [ValidateSet('', 'mw3', 'mw2', 'cod4', 'aw', 'bo3', 'waw', 'bo1', 'ghosts', 'bo2')][string]$Game = '',
    [ValidatePattern('^(v\d+\.\d+\.\d+)?$')][string]$Tag = '',
    [string]$BuildDir = '',
    [string]$OutDir = ''
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot)
if (-not $BuildDir) { $BuildDir = Join-Path $repo 'out\build-setup-gui' }
if (-not $OutDir) { $OutDir = Join-Path $repo 'out\setup-gui' }

function Run([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE) { throw "$(Split-Path $Program -Leaf) failed with exit code $LASTEXITCODE." }
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$studio = if (Test-Path $vswhere) { & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath }
if (-not $studio) { throw 'No Visual Studio or Build Tools with C++ found.' }
$tools = Join-Path $studio 'Common7\IDE\CommonExtensions\Microsoft\CMake'
$cmake = Join-Path $tools 'CMake\bin\cmake.exe'
$ninja = Join-Path $tools 'Ninja\ninja.exe'
# The compiler's environment, for this process alone.
$vcvars = Join-Path $studio 'VC\Auxiliary\Build\vcvars64.bat'
foreach ($line in cmd /c "`"$vcvars`" >nul && set") {
    $name, $value = $line -split '=', 2
    if ($name) { Set-Item "env:$name" $value }
}

Run $cmake @('-S', $PSScriptRoot, '-B', $BuildDir, '-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$ninja", '-DCMAKE_BUILD_TYPE=Release',
             '-DCMAKE_CXX_COMPILER=cl', "-DSETUP_GAME=$Game", "-DSETUP_TAG=$Tag")
Run $cmake @('--build', $BuildDir)
Run (Join-Path $tools 'CMake\bin\ctest.exe') @('--test-dir', $BuildDir, '--output-on-failure')

$program = Join-Path $BuildDir 'cod-setup-gui.exe'
$needed = @(& dumpbin /nologo /dependents $program | ForEach-Object { $_.Trim() } | Where-Object { $_ -match '^[\w.-]+\.dll$' })
if (-not $needed) { throw 'dumpbin named no DLL.' }
foreach ($dll in $needed) {
    # In System32, and not one that a runtime's installer put there.
    if ($dll -match '^(vcruntime|msvcp|ucrtbased|concrt|libstdc|libgcc|libwinpthread|api-ms-win-crt)' -or
        -not (Test-Path (Join-Path $env:SystemRoot "System32\$dll"))) { throw "The program needs $dll, which a player's PC may not have." }
}
New-Item -ItemType Directory -Force $OutDir | Out-Null
$name = if ($Game) { "$Game-windows-setup.exe" } else { 'cod-setup-gui.exe' }
$result = Join-Path $OutDir $name
Copy-Item $program $result -Force
"${result}: $([Math]::Round((Get-Item $result).Length / 1KB)) KB, needs $($needed -join ', ')"
