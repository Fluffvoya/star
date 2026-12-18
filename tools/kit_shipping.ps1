param([string]$Build = "$PSScriptRoot/shipping")

. "$PSScriptRoot/environment.ps1"
Push-Location "$PSScriptRoot/source"
try {
    cmake --preset win-shipping -B $Build -DVCPKG_MANIFEST_INSTALL=OFF `
        "-DVCPKG_INSTALLED_DIR=$PSScriptRoot/dependencies/installed" `
        "-DSTAR_SLANGC=$PSScriptRoot/tools/slang/bin/slangc.exe" `
        -DSTAR_BUILD_TESTS=OFF -DSTAR_BUILD_SAMPLES=OFF -DSTAR_BUILD_PHYSICS=ON -DSTAR_BUILD_GAME_UI=ON `
        -DSTAR_BUILD_SKELETAL_ANIMATION=ON -DSTAR_BUILD_D3D12=ON -DSTAR_VULKAN=ON
    if ($LASTEXITCODE) { throw 'Shipping configuration failed' }
    cmake --build $Build --target StarGame
    if ($LASTEXITCODE) { throw 'Shipping launcher failed' }
} finally {
    Pop-Location
}
