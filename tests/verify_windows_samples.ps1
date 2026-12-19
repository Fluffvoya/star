param(
    [string]$PackageDirectory = $PSScriptRoot,
    [switch]$RequireHashes,
    [switch]$CheckD3D12,
    [switch]$CheckVulkan,
    [switch]$CheckD3D11
)

$ErrorActionPreference = 'Stop'
$packages = (Resolve-Path -LiteralPath $PackageDirectory).Path
$games = 'star-platformer', 'star-push-boxes'
$manifest = Join-Path $packages 'sample-hashes.json'
$hashes = $null
if ($RequireHashes -or (Test-Path -LiteralPath $manifest)) {
    $hashes = Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
    if ($null -eq $hashes) {
        throw "Empty manifest: $manifest"
    }
}
foreach ($game in $games) {
    $file = "$game.zip"
    $hash = (Get-FileHash -LiteralPath (Join-Path $packages $file) -Algorithm SHA256).Hash
    Write-Output "$game SHA256 $hash"
    if ($null -ne $hashes -and $hash -ne $hashes.$file) {
        throw "SHA256 mismatch for $file"
    }
}
$work = Join-Path ([System.IO.Path]::GetTempPath()) ("star-shipping-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work | Out-Null
Write-Output "Verification directory $work"
$originalPath = $env:PATH
Push-Location -LiteralPath $work
try {
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    foreach ($game in $games) {
        $zip = Join-Path $packages "$game.zip"
        Expand-Archive -LiteralPath $zip -DestinationPath $work
        $exe = Join-Path $work "$game\$game.exe"
        $pak = Join-Path $work "$game\Content\Game.pak"
        if (!(Test-Path -LiteralPath $pak -PathType Leaf)) {
            throw "Missing $pak"
        }
        $root = Join-Path $work $game
        $inventory = Get-Content -LiteralPath (Join-Path $root 'runtime-files.json') -Raw | ConvertFrom-Json
        $files = @(Get-ChildItem -LiteralPath $root -File -Recurse)
        if ($files.Count -ne (@($inventory.PSObject.Properties).Count + 1)) {
            throw "Unexpected file count in $game"
        }
        foreach ($item in $files) {
            $relative = $item.FullName.Substring($root.Length + 1).Replace('\', '/')
            if ($relative -eq 'runtime-files.json') { continue }
            $expected = $inventory.PSObject.Properties[$relative].Value
            if (!$expected -or (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash -ne $expected) {
                throw "Invalid payload hash for $relative"
            }
        }
        foreach ($notice in 'ThirdPartyLicenses.txt', 'Licenses/sdl3.txt', 'Licenses/entt.txt', 'dependencies.json') {
            if (!(Test-Path -LiteralPath (Join-Path $root $notice) -PathType Leaf)) {
                throw "Missing $notice"
            }
        }
        & $exe --verify
        if ($LASTEXITCODE -ne 0) {
            throw "$game gameplay check failed with $LASTEXITCODE"
        }
        $frames = & $exe --frames=12
        $status = $LASTEXITCODE
        Write-Output $frames
        if ($status -ne 0 -or ($frames -join ' ') -notmatch 'Presented 12 (platformer )?frames on ') {
            throw "$game presentation check failed with $status"
        }
        foreach ($backend in 'd3d12', 'vulkan') {
            if (($backend -eq 'd3d12' -and !$CheckD3D12) -or ($backend -eq 'vulkan' -and !$CheckVulkan)) { continue }
            $frames = & $exe "--$backend" --frames=12
            $status = $LASTEXITCODE
            Write-Output $frames
            if ($status -ne 0 -or ($frames -join ' ') -notmatch "RHI=$backend tier=Modern adapter=.+" -or
                ($frames -join ' ') -notmatch 'Presented 12 (platformer )?frames on ') {
                throw "$game failed explicit $backend with $status"
            }
        }
        if ($CheckD3D11) {
            $drivers = $env:VK_DRIVER_FILES
            $legacyDrivers = $env:VK_ICD_FILENAMES
            try {
                foreach ($mode in 'explicit', 'fallback') {
                    $options = @('--frames=12')
                    if ($mode -eq 'explicit') {
                        $options += '--d3d11'
                    } else {
                        # Only the temporary extraction is modified. Hide the Agility SDK for this run.
                        $agility = Join-Path $root 'D3D12'
                        if (Test-Path -LiteralPath $agility) {
                            Rename-Item -LiteralPath $agility -NewName 'D3D12.disabled'
                        }
                        $env:VK_DRIVER_FILES = Join-Path $work 'absent-driver.json'
                        $env:VK_ICD_FILENAMES = $env:VK_DRIVER_FILES
                    }
                    $log = Join-Path $work "$game-$mode.log"
                    $frames = & $exe @options 2> $log
                    $status = $LASTEXITCODE
                    $diagnostics = Get-Content -LiteralPath $log
                    Write-Output $diagnostics
                    Write-Output $frames
                    if ($status -ne 0 -or ($frames -join ' ') -notmatch 'RHI=d3d11 tier=Basic' -or
                        ($frames -join ' ') -notmatch 'Presented 12 (platformer )?frames on D3D11 Basic') {
                        throw "$game failed D3D11 $mode"
                    }
                    if ($mode -eq 'fallback' -and
                        ($diagnostics -join ' ') -notmatch '--d3d12 .*unavailable.*--vulkan .*unavailable') {
                        throw "$game fallback order was not verified"
                    }
                }
            } finally {
                $disabled = Join-Path $root 'D3D12.disabled'
                if (Test-Path -LiteralPath $disabled) {
                    Rename-Item -LiteralPath $disabled -NewName 'D3D12'
                }
                $env:VK_DRIVER_FILES = $drivers
                $env:VK_ICD_FILENAMES = $legacyDrivers
            }
        }
        Rename-Item -LiteralPath $pak -NewName 'Game.pak.disabled'
        try {
            $log = Join-Path $work "$game-missing-pak.log"
            $process = Start-Process -FilePath $exe -ArgumentList '--verify' -Wait -PassThru -WindowStyle Hidden `
                -RedirectStandardError $log
            if ($process.ExitCode -ne 1 -or !(Select-String -LiteralPath $log -SimpleMatch 'Cannot open sample Pak:')) {
                throw "$game did not report a missing Pak as expected"
            }
        } finally {
            Rename-Item -LiteralPath "$pak.disabled" -NewName 'Game.pak'
        }
        Write-Output "$game passed"
    }
} finally {
    $env:PATH = $originalPath
    Pop-Location
}
