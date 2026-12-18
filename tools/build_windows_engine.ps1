#requires -Version 7.0
param(
    [string]$Output = "build/star-engine-win64-$(Get-Date -Format yyyyMMdd-HHmmss)",
    [string]$LlvmRoot,
    [string]$CMakeRoot,
    [string]$NinjaLicense,
    [string]$VcRedist
)

$ErrorActionPreference = 'Stop'
Push-Location "$PSScriptRoot/.."
try {
    if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64') { throw 'Run in an x64 MSVC developer shell with Windows SDK.' }
    foreach ($tool in 'cl.exe', 'rc.exe', 'dumpbin.exe', 'git.exe', 'ninja.exe') {
        Get-Command $tool | Out-Null
    }
    if (!$LlvmRoot) { $LlvmRoot = Split-Path (Split-Path (Get-Command clang.exe).Source) }
    if (!$CMakeRoot) { $CMakeRoot = Split-Path (Split-Path (Get-Command cmake.exe).Source) }
    if (!$VcRedist) { $VcRedist = "$env:VCToolsRedistDir/vc_redist.x64.exe" }
    if (!$NinjaLicense) { $NinjaLicense = "$(Split-Path (Get-Command ninja.exe).Source)/LICENSE" }
    $VcRedist = (Resolve-Path $VcRedist).Path
    $NinjaLicense = (Resolve-Path $NinjaLicense).Path
    $LlvmRoot = (Resolve-Path $LlvmRoot).Path
    $CMakeRoot = (Resolve-Path $CMakeRoot).Path
    foreach ($file in 'bin/clang.exe', 'bin/libclang.dll', 'lib/libclang.lib', 'include/clang-c/Index.h') {
        if (!(Test-Path "$LlvmRoot/$file")) { throw "Incomplete LLVM installation: $file" }
    }
    $version = & "$LlvmRoot/bin/clang.exe" --version
    if ($LASTEXITCODE -or $version[0] -notmatch 'clang version (\d+)' -or [int]$Matches[1] -lt 18) {
        throw 'LLVM 18 or later required'
    }
    foreach ($file in 'bin/cmake.exe', 'bin/ctest.exe', 'share', 'doc/cmake') {
        if (!(Test-Path "$CMakeRoot/$file")) { throw 'Use an official standalone Windows CMake distribution.' }
    }
    $env:Path = "$CMakeRoot/bin;$LlvmRoot/bin;$env:Path"
    $env:CC = 'cl.exe'
    $env:CXX = 'cl.exe'
    $samples = "$PWD/build/samples-$([guid]::NewGuid())"
    $common = @('-DCMAKE_C_COMPILER=cl.exe', '-DCMAKE_CXX_COMPILER=cl.exe', '-DSTAR_BUILD_TESTS=ON', '-DBUILD_TESTING=ON')
    $llvm = @(
        "-DSTAR_LIBCLANG_INCLUDE_DIR=$LlvmRoot/include"
        "-DSTAR_LIBCLANG_LIBRARY=$LlvmRoot/lib/libclang.lib"
        "-DSTAR_CLANG_DRIVER=$LlvmRoot/bin/clang.exe"
    )
    cmake -DSTAR_PRESET=win-dev -DSTAR_SET=full @common @llvm -P tools/bootstrap.cmake
    if ($LASTEXITCODE) { throw 'Editor or SDK build failed' }
    cmake -DSTAR_PRESET=win-shipping -DSTAR_SET=game @common -DSTAR_PACKAGE=ON -DSTAR_BUILD_GAME_UI=ON `
        "-DSTAR_SAMPLE_PACKAGE_DIR=$samples" "-DSTAR_VC_REDIST=$VcRedist" -P tools/bootstrap.cmake
    if ($LASTEXITCODE) { throw 'Shipping build failed' }
    & "$samples/verify_windows_samples.ps1" -RequireHashes -CheckD3D11
    & "$PSScriptRoot/package_windows_engine.ps1" -SampleDirectory $samples -Output $Output `
        -CMakeRoot $CMakeRoot -NinjaLicense $NinjaLicense -VcRedist $VcRedist
} finally {
    Pop-Location
}
