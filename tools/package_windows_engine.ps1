param(
    [Parameter(Mandatory)][string]$SampleDirectory,
    [Parameter(Mandatory)][string]$CMakeRoot,
    [Parameter(Mandatory)][string]$NinjaLicense,
    [Parameter(Mandatory)][string]$VcRedist,
    [string]$Output = 'build/star-engine-1-0-0-win64'
)

$ErrorActionPreference = 'Stop'
$dev = 'build/win-dev-x64-windows-full'
$cache = Get-Content "$dev/CMakeCache.txt"
function Get-BuildSetting([string]$Name) {
    $line = $cache | Where-Object { $_.StartsWith("${Name}:") }
    if (!$line) { throw "Missing build setting $Name" }
    return ($line -split '=', 2)[1]
}

if ((Test-Path $Output) -or (Test-Path "$Output.zip") -or (Test-Path "$Output.zip.sha256")) {
    throw 'Choose a fresh destination for the kit and archive.'
}
if ((Get-BuildSetting CMAKE_PROJECT_VERSION) -ne '1.0.0') { throw 'Expected Star Engine 1.0.0' }
$ship = 'build/win-shipping-x64-windows-game'
$prefix = "$dev/vcpkg_installed/star-x64-windows-dev"
foreach ($tree in $dev, $ship) {
    $cache = Get-Content "$tree/CMakeCache.txt"
    if ((Split-Path (Get-BuildSetting CMAKE_CXX_COMPILER) -Leaf) -ne 'cl.exe') { throw 'MSVC required' }
}
$vcpkg = Split-Path (Split-Path (Split-Path (Get-BuildSetting CMAKE_TOOLCHAIN_FILE)))
$slang = Split-Path (Split-Path (Get-BuildSetting STAR_SLANGC))
$hashes = Get-Content "$SampleDirectory/sample-hashes.json" -Raw | ConvertFrom-Json
foreach ($game in 'star-platformer', 'star-push-boxes') {
    $file = "$game.zip"
    if ((Get-FileHash "$SampleDirectory/$file").Hash -ne $hashes.$file) { throw "Invalid $file" }
}

New-Item -ItemType Directory "$Output/bin", "$Output/licenses", "$Output/samples", "$Output/docs" | Out-Null
cmake --install $dev --prefix "$Output/sdk"
if ($LASTEXITCODE) { throw 'SDK installation failed' }
Get-ChildItem "$dev/bin" -File | Where-Object {
    # Incremental builds can leave retired milestone binaries in bin.
    $_.Name -notmatch '^star-m[0-9]+-' -and (
        $_.Extension -in '.dll', '.spv', '.dxbc', '.dxil', '.yaml', '.map', '.obj' -or
        ($_.Name -like 'star*.exe' -and $_.Name -notmatch '(-tests?|-smoke)\.exe$')
    )
} | Copy-Item -Destination "$Output/bin"
foreach ($name in 'Content', 'D3D12', 'signal-run', 'star-package') {
    Copy-Item "$dev/bin/$name" "$Output/bin" -Recurse -Exclude '*.d'
}
foreach ($file in 'star-editor.exe', 'star-header-tool.exe', 'star.exe', 'star-ui.dll', 'D3D12/D3D12Core.dll') {
    if (!(Test-Path "$Output/bin/$file")) { throw "Incomplete engine: missing $file" }
}
New-Item -ItemType Directory "$Output/tools", "$Output/dependencies/vcpkg" | Out-Null
New-Item -ItemType Directory "$Output/tools/cmake" | Out-Null
foreach ($directory in 'bin', 'share', 'doc') {
    Copy-Item "$CMakeRoot/$directory" "$Output/tools/cmake" -Recurse
}
Copy-Item (Get-Command ninja.exe).Source "$Output/tools"
Copy-Item $NinjaLicense "$Output/licenses/ninja.txt"
Copy-Item $VcRedist "$Output/tools/vc_redist.x64.exe"
Copy-Item $slang "$Output/tools/slang" -Recurse
Copy-Item "$vcpkg/scripts", "$vcpkg/.vcpkg-root", "$vcpkg/LICENSE.txt", "$vcpkg/vcpkg.exe" `
    "$Output/dependencies/vcpkg" -Recurse -Force
Copy-Item "$ship/vcpkg_installed" "$Output/dependencies/installed" -Recurse
Copy-Item vcpkg.json, vcpkg-configuration.json "$Output/dependencies/installed"
Copy-Item tools/kit_environment.ps1 "$Output/environment.ps1"
Copy-Item tools/kit_shipping.ps1 "$Output/shipping.ps1"
$files = git -c core.quotepath=false ls-files --recurse-submodules -- engine cmake samples `
    CMakeLists.txt CMakePresets.json vcpkg.json vcpkg-configuration.json LICENSE
if ($LASTEXITCODE) { throw 'Cannot enumerate engine sources' }
foreach ($file in $files) {
    $target = "$Output/source/$file"
    New-Item -ItemType Directory (Split-Path $target) -Force | Out-Null
    Copy-Item -LiteralPath $file -Destination $target
}
Get-ChildItem "$prefix/share/*/copyright" | ForEach-Object {
    Copy-Item $_.FullName "$Output/licenses/$($_.Directory.Name).txt"
}
$catalog = Get-Content cmake/dependencies/catalog.json -Raw | ConvertFrom-Json
foreach ($entry in $catalog.PSObject.Properties) {
    if ($entry.Value.policy -eq 'VENDORED') {
        Copy-Item "engine/source/third-party/$($entry.Value.license)" "$Output/licenses/$($entry.Name).txt"
    }
}
foreach ($name in 'star-platformer.zip', 'star-push-boxes.zip', 'sample-hashes.json', 'verify_windows_samples.ps1') {
    Copy-Item "$SampleDirectory/$name" "$Output/samples"
}
Copy-Item LICENSE, "$dev/dependencies/versions.json" $Output
# Include tracked documentation and the files referenced outside docs by offline links.
$documents = git -c core.quotepath=false ls-files -- docs README.md agent-rules/adr.md agent-rules/git.md `
    cmake/dependencies/references/win-shipping-x64-mingw-game.json
if ($LASTEXITCODE) { throw 'Cannot enumerate engine documentation' }
$documents = ($documents + @('docs/engine-guide.md', 'docs/tutorials.md', 'docs/build.md')) | Sort-Object -Unique
foreach ($file in $documents) {
    $target = "$Output/$file"
    New-Item -ItemType Directory (Split-Path $target) -Force | Out-Null
    Copy-Item -LiteralPath $file -Destination $target
}
Get-Content "$dev/sdk/StarEngineConfig.cmake" | Select-String 'CMAKE_CXX_COMPILER_VERSION' |
    ForEach-Object { $_.Line.Trim() } | Set-Content "$Output/toolchain.txt"
clang.exe --version | Add-Content "$Output/toolchain.txt"

Copy-Item tests/fixtures/game-module $Output -Recurse
New-Item -ItemType Directory "$Output/starter/Content" | Out-Null
Copy-Item samples/starter/starter.starproject "$Output/starter"
Copy-Item samples/starter/Content/start.scene* "$Output/starter/Content"
Set-Content "$Output/start.cmd" -Encoding ascii -Value @(
    '@echo off'
    'cd /d "%~dp0"'
    'set "PATH=%~dp0tools\cmake\bin;%~dp0tools;%PATH%"'
    'bin\star-editor.exe --project=starter\starter.starproject --d3d11'
)
$root = (Resolve-Path $Output).Path
$check = "$PWD/build/kit-check-$([guid]::NewGuid())"
. "$root/environment.ps1"
cmake "-Dtool=$root/bin/star.exe" "-Dwork=$check/native" -Dplatform=windows "-Dsuffix=.dll" `
    "-Dcompiler=cl.exe" "-Dninja=$root/tools/ninja.exe" -P tests/native_project_cli.cmake
if ($LASTEXITCODE) { throw 'Native project creation, iteration or recovery failed with the installed SDK' }
cmake -S "$root/game-module" -B "$check/module" -G Ninja -DCMAKE_BUILD_TYPE=Development `
    "-DStarEngine_DIR=$root/sdk/lib/cmake/StarEngine" "-DSTAR_MODULE_SUFFIX=.dll"
if ($LASTEXITCODE) { throw 'SDK configuration failed' }
cmake --build "$check/module" --target fixture
if ($LASTEXITCODE) { throw 'SDK module failed' }
& "$root/shipping.ps1" -Build "$check/shipping"
Copy-Item "$root/starter" "$check/starter" -Recurse
$notices = (Get-ChildItem "$root/licenses/*.txt" | ForEach-Object { "$($_.BaseName)=$($_.FullName)" }) -join ';'
& "$root/bin/star.exe" package --project "$check/starter/starter.starproject" --platform windows `
    --config shipping --build-dir "$check/shipping" --output "$check/package" --license-files $notices `
    --vc-redist "$root/tools/vc_redist.x64.exe"
if ($LASTEXITCODE) { throw 'Starter packaging failed' }
Expand-Archive "$check/package/Starter.zip" "$check/unpacked"
& "$check/unpacked/Starter/Starter.exe" --verify
if ($LASTEXITCODE) { throw 'Starter verification failed' }
& "$PSScriptRoot/verify_native_project.ps1" -Kit $root -Build "$check/shipping" -Work "$check/runner"
[IO.Compression.ZipFile]::CreateFromDirectory($root, "$root.zip", 'Fastest', $true)
$archive = [IO.Compression.ZipFile]::OpenRead("$root.zip")
try {
    $folder = Split-Path $root -Leaf
    foreach ($file in $documents) {
        $entry = $archive.GetEntry("$folder/$file")
        if (!$entry -or $entry.Length -ne (Get-Item -LiteralPath $file).Length) {
            throw "Missing or incomplete documentation in kit: $file"
        }
    }
} finally {
    $archive.Dispose()
}
$hash = (Get-FileHash "$root.zip").Hash
"$hash  $(Split-Path $root -Leaf).zip" | Set-Content "$root.zip.sha256" -Encoding ascii
Write-Output "Verified kit: $root.zip"
