<#
  Builds CloudAx.exe (Release, x64) with the MSVC toolchain from Visual Studio 2022/2026.
  Usage:  .\build.ps1            -> build\Release\CloudAx.exe
          .\build.ps1 -Debug     -> build\Debug\CloudAx.exe
#>
param([switch]$Debug)
$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$config = if ($Debug) { "Debug" } else { "Release" }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio with the C++ (MSVC x64) tools is required." }

# Load the x64 developer environment into this PowerShell session.
$envDump = cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set"
foreach ($line in $envDump) { if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($matches[1], $matches[2]) } }

$cmakeDir = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake"
$env:PATH = "$cmakeDir\CMake\bin;$cmakeDir\Ninja;$env:PATH"

$build = Join-Path $root "build\$config"
cmake -S $root -B $build -G Ninja "-DCMAKE_BUILD_TYPE=$config" | Out-Host
if ($LASTEXITCODE) { throw "CMake configure failed" }
cmake --build $build | Out-Host
if ($LASTEXITCODE) { throw "Build failed" }
$exe = Join-Path $build "CloudAx.exe"
Write-Host "Built $exe ($([math]::Round((Get-Item $exe).Length / 1KB)) KB)"
$setup = Get-ChildItem $build -Filter "CloudAx-Setup-*.exe" | Select-Object -First 1
if ($setup) { Write-Host "Built $($setup.FullName) ($([math]::Round($setup.Length / 1KB)) KB)" }
