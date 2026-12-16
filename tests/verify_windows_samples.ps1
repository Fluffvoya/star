param(
    [Parameter(Mandatory = $true)]
    [string]$PackageDirectory
)

$ErrorActionPreference = 'Stop'
$packages = (Resolve-Path -LiteralPath $PackageDirectory).Path
$work = Join-Path ([System.IO.Path]::GetTempPath()) ("star-shipping-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $work | Out-Null
Write-Output "Verification directory $work"
$originalPath = $env:PATH
Push-Location -LiteralPath $work
try {
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    foreach ($game in 'star-platformer', 'star-push-boxes') {
        $zip = Join-Path $packages "$game.zip"
        Write-Output "$game SHA256 $((Get-FileHash -LiteralPath $zip).Hash)"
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
            & $exe --verify
            if ($LASTEXITCODE -ne 1) {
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
