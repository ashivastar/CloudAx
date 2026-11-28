<#
  Packs build\Release\CloudAx.exe into an MSIX for the Microsoft Store.
  Run .\build.ps1 first. Output: build\CloudAx-<version>-x64.msix (unsigned; the Store signs it).
#>
$ErrorActionPreference = "Stop"
$win = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $win "build\Release\CloudAx.exe"
if (-not (Test-Path $exe)) { throw "Build first: .\build.ps1" }

$sdk = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Directory |
  Where-Object { $_.Name -match '^10\.' -and (Test-Path "$($_.FullName)\x64\makeappx.exe") } |
  Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
if (-not $sdk) { throw "Windows SDK with makeappx.exe not found" }
$bin = "$($sdk.FullName)\x64"

[xml]$manifest = Get-Content (Join-Path $PSScriptRoot "AppxManifest.xml")
$version = $manifest.Package.Identity.Version

$stage = Join-Path $win "build\msix-stage"
Remove-Item -Recurse -Force $stage -ErrorAction SilentlyContinue
New-Item -ItemType Directory $stage | Out-Null
Copy-Item $exe $stage
Copy-Item (Join-Path $PSScriptRoot "AppxManifest.xml") $stage
Copy-Item -Recurse (Join-Path $PSScriptRoot "Assets") $stage

# resources.pri lets Windows pick the right icon size (targetsize-* assets).
Push-Location $stage
& "$bin\makepri.exe" createconfig /cf priconfig.xml /dq en-US /o | Out-Null
& "$bin\makepri.exe" new /pr . /cf priconfig.xml /of resources.pri /o | Out-Null
Remove-Item priconfig.xml
Pop-Location
if ($LASTEXITCODE) { throw "makepri failed" }

$out = Join-Path $win "build\CloudAx-$version-x64.msix"
& "$bin\makeappx.exe" pack /d $stage /p $out /o | Out-Host
if ($LASTEXITCODE) { throw "makeappx failed" }
Write-Host "Packed $out ($([math]::Round((Get-Item $out).Length / 1KB)) KB)"
