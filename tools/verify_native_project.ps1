#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Kit,
    [Parameter(Mandatory)][string]$Build,
    [Parameter(Mandatory)][string]$Work
)

$ErrorActionPreference = 'Stop'
$Kit = (Resolve-Path -LiteralPath $Kit).Path
$Build = (Resolve-Path -LiteralPath $Build).Path
if (Test-Path -LiteralPath $Work) { throw 'Use a fresh test directory' }
New-Item -ItemType Directory -Path $Work | Out-Null
$Work = (Resolve-Path -LiteralPath $Work).Path
. "$Kit/environment.ps1"
$game = "$Work/Runner Project"
$project = "$game/Runner.starproject"
$tool = "$Kit/bin/star.exe"
$module = "$game/Build/native/star-project-module.dll"
$runner = "$game/source/objects/runner.hpp"
$notices = (Get-ChildItem "$Kit/licenses/*.txt" | ForEach-Object { "$($_.BaseName)=$($_.FullName)" }) -join ';'
$package = @('package', '--project', $project, '--platform', 'windows', '--config', 'shipping',
    '--build-dir', $Build, '--output', "$Work/package", '--license-files', $notices,
    '--vc-redist', "$Kit/tools/vc_redist.x64.exe")
$archive = "$Work/package/Runner.zip"
$old_local = $env:LOCALAPPDATA
$old_path = $env:Path
Push-Location $Work
try {
    & $tool new --project $project --template 3d
    if ($LASTEXITCODE) { throw 'Cannot create Runner' }
    & $tool build --project $project
    if ($LASTEXITCODE) { throw 'Initial module build failed' }
    $before = (Get-FileHash $module).Hash
    $source = (Get-Content $runner -Raw).Replace('#include <limits>', "#include <limits>`n#include <cstdio>")
    $source = $source.Replace('steps->count <', 'steps->count + 1LL <')
    $source = $source.Replace('++steps->count;', 'steps->count += 2; std::printf("Runner tick %d\n", steps->count);')
    Set-Content $runner ($source + [Environment]::NewLine + '#error runner_recovery')
    & $tool build --project $project *> "$Work/failure.log"
    if (!$LASTEXITCODE -or (Get-FileHash $module).Hash -ne $before -or
        !(Select-String -Quiet -Path "$Work/failure.log" -Pattern 'runner_recovery')) {
        throw 'Failed compilation must diagnose the error and preserve the DLL'
    }
    Set-Content $runner $source
    & $tool @package *> "$Work/stale.log"
    if (!$LASTEXITCODE -or (Test-Path $archive) -or
        !(Select-String -Quiet -Path "$Work/stale.log" -Pattern 'module mismatch.*Runner')) {
        throw "Stale DLL was not diagnosed. See $Work/stale.log"
    }
    # Both builds see identical source bytes, but only Shipping registers the wrong field.
    $steps = "$game/source/components/steps.hpp"
    $original = [IO.File]::ReadAllText($steps)
    $conditional = @(
        '#if defined(STAR_SHIPPING)'
        '#define RUNNER_FIELD "shipping_count"'
        '#else'
        '#define RUNNER_FIELD "count"'
        '#endif'
        $original.Replace('("count")', '(RUNNER_FIELD)')
        '#undef RUNNER_FIELD'
    )
    try {
        Set-Content $steps $conditional
        & $tool build --project $project
        if ($LASTEXITCODE) { throw 'Conditional field build failed' }
        & $tool @package *> "$Work/fields.log"
        if (!$LASTEXITCODE -or (Test-Path $archive) -or
            !(Select-String -Quiet -Path "$Work/fields.log" -Pattern 'module mismatch.*Runner')) {
            throw "Divergent fields were not diagnosed. See $Work/fields.log"
        }
    } finally {
        [IO.File]::WriteAllText($steps, $original)
    }
    & $tool build --project $project
    if ($LASTEXITCODE) { throw 'Recovery failed' }
    cmake -S "$PSScriptRoot/../tests/fixtures/native-runner" -B "$Work/check" -G Ninja -DCMAKE_BUILD_TYPE=Development `
        "-DStarEngine_DIR=$Kit/sdk/lib/cmake/StarEngine" "-Dgame_source=$game/source"
    if ($LASTEXITCODE) { throw 'Runner check configuration failed' }
    cmake --build "$Work/check"
    if ($LASTEXITCODE) { throw 'Runner check build failed' }
    & "$Work/check/runner-check.exe" $game
    if ($LASTEXITCODE) { throw "Scene, prefab or tick check failed at $LASTEXITCODE" }
    & "$Kit/bin/star-editor.exe" "--project=$project" --d3d11 --frames=8 *> "$Work/editor.log"
    if ($LASTEXITCODE -or !(Select-String -Quiet -Path "$Work/editor.log" -Pattern '3 objects and 0 diagnostics')) {
        throw "D3D11 editor failed to open Runner. See $Work/editor.log"
    }
    & $tool @package
    if ($LASTEXITCODE) { throw 'Native packaging failed' }
    Expand-Archive -LiteralPath $archive -DestinationPath "$Work/unpacked"
    $release = "$Work/unpacked/Runner"
    if (Get-ChildItem $release -Recurse -Filter 'star-project-module*') { throw 'Development module leaked' }
    $env:LOCALAPPDATA = "$Work/user"
    $env:Path = "$env:SystemRoot/System32;$env:SystemRoot"
    $ticks = & "$release/Runner.exe" --verify
    if ($LASTEXITCODE -or $ticks -notcontains 'Runner tick 7' -or $ticks -notcontains 'Runner tick 12') {
        throw "Static Runner disagrees with the SDK. Output was $ticks"
    }
    Write-Output "Verified Runner package $archive"
} finally {
    $env:Path = $old_path
    $env:LOCALAPPDATA = $old_local
    Pop-Location
}
