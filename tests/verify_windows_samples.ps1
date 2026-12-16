param(
    [string]$PackageDirectory = $PSScriptRoot,
    [switch]$RequireHashes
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
