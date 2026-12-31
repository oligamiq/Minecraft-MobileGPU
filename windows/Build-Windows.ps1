[CmdletBinding()]
param(
    [string]$VcpkgRoot = $env:VCPKG_ROOT,
    [switch]$TransportOnly
)
$ErrorActionPreference = 'Stop'
if (-not $VcpkgRoot) { throw 'Set VCPKG_ROOT or pass -VcpkgRoot.' }
$root = (Resolve-Path -LiteralPath $VcpkgRoot).Path
$toolchain = Join-Path $root 'scripts/buildsystems/vcpkg.cmake'
if (-not (Test-Path -LiteralPath $toolchain -PathType Leaf)) { throw "Missing vcpkg toolchain: $toolchain" }
if (-not (Test-Path -LiteralPath (Join-Path $root 'vcpkg.exe') -PathType Leaf)) {
    throw 'Run bootstrap-vcpkg.bat yourself in the pinned vcpkg checkout first.'
}
$baseline = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'vcpkg.json') -Raw | ConvertFrom-Json).'builtin-baseline'
$actual = (& git -C $root rev-parse HEAD).Trim()
if ($LASTEXITCODE -ne 0 -or $actual -ne $baseline) { throw "Use the pinned vcpkg checkout: $baseline (found $actual)" }
if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) { throw 'CMake not found in PATH.' }
$oldVcpkgRoot = $env:VCPKG_ROOT
$oldPath = $env:PATH
$oldSdlDriver = $env:SDL_VIDEODRIVER
$env:VCPKG_ROOT = $root
$configure = if ($TransportOnly) { 'windows-x64-transport' } else { 'windows-x64' }
$release = "$configure-release"
Push-Location -LiteralPath $PSScriptRoot
try {
    & cmake --preset $configure
    if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
    & cmake --build --preset $release
    if ($LASTEXITCODE -ne 0) { throw 'Windows build failed.' }
    $build = Join-Path $PSScriptRoot "../build-$configure"
    $runtime = Join-Path $build 'vcpkg_installed/x64-windows/bin'
    if (-not (Test-Path -LiteralPath $runtime -PathType Container)) { throw "Missing dependency runtime directory: $runtime" }
    $env:PATH = "$runtime;$oldPath"
    $env:SDL_VIDEODRIVER = 'dummy'
    # Tests are fake/synthetic. Neither --list nor --connect is invoked.
    & ctest --preset $release
    if ($LASTEXITCODE -ne 0) { throw 'Windows tests failed.' }
    Write-Output "Built and tested $configure. Build directory: $build"
} finally {
    Pop-Location
    $env:VCPKG_ROOT = $oldVcpkgRoot
    $env:PATH = $oldPath
    $env:SDL_VIDEODRIVER = $oldSdlDriver
}
