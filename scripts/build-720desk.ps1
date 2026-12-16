param([string]$Apk = '', [int]$Jobs = 6)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$savedPath = $env:PATH
$savedDevkit = $env:DEVKITPRO
try {
    $uiAssets = Join-Path $projectRoot '.tools/ui-tv'
    if ($Apk) {
        & py -3.11 (Join-Path $PSScriptRoot 'extract_ui_assets.py') $Apk --output $uiAssets
        if ($LASTEXITCODE) { throw 'Original UI extraction failed' }
    }
    $localPaths = @('.tools/python314', '.tools/host-tools/cmake/data/bin', '.tools/ninja')
    foreach ($tool in @('.tools/python314/python.exe', '.tools/host-tools/cmake/data/bin/cmake.exe',
                        '.tools/ninja/ninja.exe', '.tools/sdk/opt/devkitpro/tools/bin/uam.exe')) {
        if (-not (Test-Path -LiteralPath (Join-Path $projectRoot $tool))) {
            throw "Missing local build tool: $tool; see docs/local-720desk.md"
        }
    }
    $env:DEVKITPRO = (Join-Path $projectRoot '.tools/sdk/opt/devkitpro').Replace('\', '/')
    $env:PATH = (($localPaths | ForEach-Object { Join-Path $projectRoot $_ }) -join ';') +
                ';' + $env:DEVKITPRO + '/tools/bin;' + $savedPath
    & (Join-Path $PSScriptRoot 'build.ps1') -Apk $Apk -ResourceMode FULL -UiAssetDir $uiAssets -Jobs $Jobs
} finally {
    $env:PATH = $savedPath
    $env:DEVKITPRO = $savedDevkit
}
