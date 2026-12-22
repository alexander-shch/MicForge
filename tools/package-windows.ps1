param(
    [Parameter(Mandatory = $true)][string]$Version,
    [string]$BuildDirectory = 'build'
)

$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?$') {
    throw "Invalid release version: $Version"
}

$artifacts = Join-Path $BuildDirectory 'MicForge_artefacts/Release'
$exe = Join-Path $artifacts 'Standalone/MicForge.exe'
$vst = Join-Path $artifacts 'VST3/MicForge.vst3'
$vstBinary = Join-Path $vst 'Contents/x86_64-win/MicForge.vst3'
foreach ($file in @($exe, $vstBinary)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Missing build output: $file"
    }
}

$destination = Join-Path $BuildDirectory 'release-assets'
New-Item -ItemType Directory -Force -Path $destination | Out-Null
$standaloneName = "MicForge-$Version-Windows-x64.exe"
$vstName = "MicForge-$Version-Windows-x64-VST3.zip"
Copy-Item -LiteralPath $exe -Destination (Join-Path $destination $standaloneName) -Force
Compress-Archive -LiteralPath $vst -DestinationPath (Join-Path $destination $vstName) -Force

$checksums = foreach ($name in @($standaloneName, $vstName)) {
    $hash = (Get-FileHash -LiteralPath (Join-Path $destination $name) -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $name"
}
$checksums | Set-Content -LiteralPath (Join-Path $destination 'SHA256SUMS.txt') -Encoding ascii
Write-Host "Release assets written to $destination"
