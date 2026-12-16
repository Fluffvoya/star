# Run from the source root after building Development full and the Shipping sample kit.
param(
    [Parameter(Mandatory)][string]$SampleDirectory,
    [Parameter(Mandatory)][string]$LlvmLicense,
    [string]$Output = 'build/star-engine-1-0-0-win64'
)

$ErrorActionPreference = 'Stop'
$dev = 'build/win-dev-x64-mingw-full'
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
$gcc = Split-Path (Get-BuildSetting CMAKE_CXX_COMPILER)
$llvm = Split-Path (Get-BuildSetting STAR_CLANG_DRIVER)
$prefix = "$dev/vcpkg_installed/star-x64-mingw-dev"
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
foreach ($name in 'libstdc++-6.dll', 'libgcc_s_seh-1.dll', 'libwinpthread-1.dll') {
    Copy-Item "$gcc/$name" "$Output/bin"
}
Copy-Item "$llvm/libclang.dll" "$Output/bin"
Copy-Item $LlvmLicense "$Output/licenses/llvm.txt"
foreach ($name in 'gcc-gpl3', 'gcc-runtime', 'mingw-w64', 'winpthreads') {
    Copy-Item ".local/notices/$name.txt" "$Output/licenses"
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
Copy-Item docs/engine-guide.md, docs/build.md "$Output/docs"
Copy-Item tests/fixtures/game-module $Output -Recurse
New-Item -ItemType Directory "$Output/starter/Content" | Out-Null
Copy-Item samples/starter/starter.starproject "$Output/starter"
Copy-Item samples/starter/Content/start.scene* "$Output/starter/Content"
Set-Content "$Output/start.cmd" -Encoding ascii -Value @(
    '@echo off'
    'cd /d "%~dp0"'
    'bin\star-editor.exe --project=starter\starter.starproject --d3d11'
)
$root = (Resolve-Path $Output).Path
[IO.Compression.ZipFile]::CreateFromDirectory($root, "$root.zip", 'Fastest', $true)
$hash = (Get-FileHash "$root.zip").Hash
"$hash  $(Split-Path $root -Leaf).zip" | Set-Content "$root.zip.sha256" -Encoding ascii
