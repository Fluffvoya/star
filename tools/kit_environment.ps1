$ErrorActionPreference = 'Stop'
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64') { throw 'Use the x64 MSVC developer shell with Windows SDK.' }
$env:Path = "$PSScriptRoot/tools/cmake/bin;$PSScriptRoot/tools;$PSScriptRoot/bin;$env:Path"
$env:VCPKG_ROOT = "$PSScriptRoot/dependencies/vcpkg"
$env:CC = 'cl.exe'
$env:CXX = 'cl.exe'
$env:STAR_CLANG_RESOURCE_DIR = clang.exe -print-resource-dir
if ($LASTEXITCODE -or !(Test-Path "$env:STAR_CLANG_RESOURCE_DIR/include")) { throw 'Check LLVM on PATH.' }
