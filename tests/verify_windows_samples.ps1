#requires -Version 7.0
param(
    [string]$PackageDirectory = $PSScriptRoot,
    [switch]$RequireHashes,
    [switch]$CheckD3D12,
    [switch]$CheckVulkan,
    [switch]$CheckD3D11,
    [string]$CaptureDirectory
)

$ErrorActionPreference = 'Stop'

function Test-SampleScreenshot([string]$Path) {
    $bytes = [IO.File]::ReadAllBytes($Path)
    $header = [Text.Encoding]::ASCII.GetString($bytes, 0, [Math]::Min(48, $bytes.Length))
    if ($header -cnotmatch '^P6\n([1-9][0-9]*) ([1-9][0-9]*)\n255\n') {
        throw "Invalid PPM header in $Path"
    }
    $offset = $Matches[0].Length
    $width = [int]$Matches[1]
    $height = [int]$Matches[2]
    if ($bytes.Length -ne ($offset + 3L * $width * $height)) {
        throw "Incomplete screenshot in $Path"
    }
    # Both scenes have a backdrop, geometry and a character. Sample a grid across the whole frame.
    $colors = [Collections.Generic.HashSet[int]]::new()
    $stepX = [Math]::Max(1, [int]($width / 128))
    $stepY = [Math]::Max(1, [int]($height / 72))
    for ($y = 0; $y -lt $height; $y += $stepY) {
        for ($x = 0; $x -lt $width; $x += $stepX) {
            $i = $offset + 3 * ($y * $width + $x)
            [void]$colors.Add(65536 * $bytes[$i] + 256 * $bytes[$i + 1] + $bytes[$i + 2])
        }
    }
    if ($colors.Count -lt 4) {
        throw "Too few colors in $Path"
    }
    Write-Output "Screenshot $Path ($width x $height, $($colors.Count) sampled colors)"
}

function Invoke-SamplePresentation([string]$Mode, [string]$Backend, [hashtable]$Environment = @{}) {
    $label = "$game-$Mode"
    if ($Backend) { $label += "-$Backend" }
    $settings = [Diagnostics.ProcessStartInfo]::new($exe)
    $settings.WorkingDirectory = $work
    $settings.UseShellExecute = $false
    $settings.CreateNoWindow = $true
    $settings.RedirectStandardOutput = $true
    $settings.RedirectStandardError = $true
    foreach ($key in $Environment.Keys) { $settings.Environment[$key] = $Environment[$key] }
    if ($Mode -in 'explicit', 'unavailable' -and $Backend) { $settings.ArgumentList.Add("--$Backend") }
    foreach ($option in '--frames=12', '--check-input', "--screenshot=$label.ppm") {
        $settings.ArgumentList.Add($option)
    }
    $process = [Diagnostics.Process]::Start($settings)
    try {
        $output = $process.StandardOutput.ReadToEndAsync()
        $errors = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit(45000)) {
            $process.Kill($true)
            throw "$label timed out"
        }
        $status = $process.ExitCode
        $stdout = $output.GetAwaiter().GetResult()
        $stderr = $errors.GetAwaiter().GetResult()
    } finally {
        $process.Dispose()
    }
    $log = "$label exit=$status`n$stdout$stderr"
    Set-Content -LiteralPath (Join-Path $captures "$label.log") -Value $log -Encoding utf8
    Write-Output $log
    $failures = [regex]::Matches($stderr, '(?m)^--(d3d12|vulkan|d3d11) [^\r\n]*unavailable')
    $attempts = ($failures | ForEach-Object { $_.Groups[1].Value }) -join ','
    if ($Mode -eq 'unavailable') {
        $expected = if ($Backend) { $Backend } else { 'd3d12,vulkan,d3d11' }
        if ($status -ne 1 -or $stdout -match 'RHI=' -or $attempts -ne $expected) {
            throw "$label did not report the expected unavailable backends"
        }
        return
    }
    if ($status -ne 0 -or $stdout -notmatch 'Input check passed' -or
        $stdout -notmatch 'Presented 12 (platformer )?frames on ' -or
        $stdout -cnotmatch '(?m)^RHI=(d3d12|vulkan|d3d11) tier=(Modern|Basic) adapter=\S[^\r\n]*') {
        throw "$label failed presentation or input verification"
    }
    $actual = $Matches[1]
    $tier = if ($actual -eq 'd3d11') { 'Basic' } else { 'Modern' }
    if (($Backend -and $actual -ne $Backend) -or $Matches[2] -ne $tier) {
        throw "$label reported the wrong backend or tier"
    }
    $expected = ''
    if ($Mode -ne 'explicit') {
        if ($actual -eq 'vulkan') { $expected = 'd3d12' }
        if ($actual -eq 'd3d11') { $expected = 'd3d12,vulkan' }
    }
    if ($attempts -ne $expected) { throw "$label unexpected fallback order '$attempts'" }
    $capture = Join-Path $work "$label.ppm"
    Test-SampleScreenshot $capture
    [IO.File]::Copy($capture, (Join-Path $captures "$label.ppm"), $true)
}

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
$captures = if ($CaptureDirectory) {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($CaptureDirectory)
} else {
    Join-Path $work 'captures'
}
[void][IO.Directory]::CreateDirectory($captures)
Write-Output "Screenshots and logs $captures"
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
        $preferred = if ($CheckD3D12) { 'd3d12' } else { '' }
        Invoke-SamplePresentation default $preferred
        if ($CheckD3D12) { Invoke-SamplePresentation explicit d3d12 }
        if ($CheckVulkan) { Invoke-SamplePresentation explicit vulkan }
        if ($CheckD3D11) { Invoke-SamplePresentation explicit d3d11 }
        if ($CheckVulkan -or $CheckD3D11) {
            # Hide Agility only inside the extracted copy. Inject driver failures per child process.
            $agility = Join-Path $root 'D3D12'
            $hideAgility = Test-Path -LiteralPath $agility -PathType Container
            if ($hideAgility) { Rename-Item -LiteralPath $agility -NewName 'D3D12.disabled' }
            try {
                Invoke-SamplePresentation unavailable d3d12
                if ($CheckVulkan) { Invoke-SamplePresentation fallback vulkan }
                if ($CheckD3D11) {
                    $absent = Join-Path $work 'absent-driver.json'
                    $noVulkan = @{ VK_DRIVER_FILES = $absent; VK_ICD_FILENAMES = $absent }
                    Invoke-SamplePresentation unavailable vulkan $noVulkan
                    Invoke-SamplePresentation fallback d3d11 $noVulkan
                    $dummy = @{ SDL_VIDEO_DRIVER = 'dummy'; SDL_VIDEODRIVER = 'dummy' }
                    Invoke-SamplePresentation unavailable d3d11 $dummy
                    Invoke-SamplePresentation unavailable '' $dummy
                }
            } finally {
                if ($hideAgility) { Rename-Item -LiteralPath "$agility.disabled" -NewName 'D3D12' }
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
