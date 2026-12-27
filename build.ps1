# Builds build/Release/apipp.exe (x64, static: one file to deploy).
# Needs Visual Studio 2022 or later (C++), and vcpkg: VCPKG_ROOT, else
# %USERPROFILE%\vcpkg. The libraries (vcpkg.json) build on the first run,
# which takes a while (MySQL's client most of all).
param(
    [string]$BuildDir = (Join-Path $PSScriptRoot 'build'),
    [string]$Triplet = 'x64-windows-static-release'
)
$ErrorActionPreference = 'Stop'
$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake) {
    $cmake = Get-ChildItem 'C:\Program Files\Microsoft Visual Studio', 'C:\Program Files (x86)\Microsoft Visual Studio' `
        -Recurse -Filter cmake.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName
}
if (-not $cmake) { throw 'CMake not found' }
$vcpkg = $env:VCPKG_ROOT
if (-not $vcpkg) { $vcpkg = Join-Path $env:USERPROFILE 'vcpkg' }
$toolchain = Join-Path $vcpkg 'scripts\buildsystems\vcpkg.cmake'
if (-not (Test-Path $toolchain)) { throw "vcpkg not found at $vcpkg (set VCPKG_ROOT)" }
& $cmake -S $PSScriptRoot -B $BuildDir -A x64 "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
    "-DVCPKG_TARGET_TRIPLET=$Triplet" "-DVCPKG_HOST_TRIPLET=$Triplet" `
    "-DVCPKG_INSTALLED_DIR=$(Join-Path $BuildDir 'vcpkg_installed')"
if ($LASTEXITCODE -ne 0) { throw "configure failed ($LASTEXITCODE)" }
& $cmake --build $BuildDir --config Release --parallel 4
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
