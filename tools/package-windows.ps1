param(
    [Parameter(Mandatory = $true)][string]$Version,
    [string]$BuildDirectory = 'build',
    [string]$InstallerPath = ''
)

$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?$') {
    throw "Invalid release version: $Version"
}

$artifacts = Join-Path $BuildDirectory 'TurdPolish_artefacts/Release'
$exe = Join-Path $artifacts 'Standalone/TurdPolish.exe'
$vst = Join-Path $artifacts 'VST3/TurdPolish.vst3'
$vstBinary = Join-Path $vst 'Contents/x86_64-win/TurdPolish.vst3'
foreach ($file in @($exe, $vstBinary)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Missing build output: $file"
    }
}

$destination = Join-Path $BuildDirectory 'release-assets'
New-Item -ItemType Directory -Force -Path $destination | Out-Null
$standaloneName = "TurdPolish-$Version-Windows-x64.exe"
$vstName = "TurdPolish-$Version-Windows-x64-VST3.zip"
Copy-Item -LiteralPath $exe -Destination (Join-Path $destination $standaloneName) -Force
Compress-Archive -LiteralPath $vst -DestinationPath (Join-Path $destination $vstName) -Force
$names = @($standaloneName, $vstName)
if ($InstallerPath) {
    if (-not (Test-Path -LiteralPath $InstallerPath -PathType Leaf)) { throw "Missing installer: $InstallerPath" }
    $setupName = "TurdPolish-$Version-Windows-x64-Setup.exe"
    Copy-Item -LiteralPath $InstallerPath -Destination (Join-Path $destination $setupName) -Force
    $names += $setupName
}

$checksums = foreach ($name in $names) {
    $hash = (Get-FileHash -LiteralPath (Join-Path $destination $name) -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $name"
}
$checksums | Set-Content -LiteralPath (Join-Path $destination 'SHA256SUMS.txt') -Encoding ascii
Write-Host "Release assets written to $destination"
