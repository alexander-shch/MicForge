param(
    [Parameter(Mandatory = $true)][string]$Version,
    [string]$BuildDirectory = 'build',
    [string]$CompilerPath = ''
)

$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw "Invalid version: $Version" }
$compiler = $CompilerPath
if (-not $compiler) { $compiler = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source }
if (-not $compiler) {
    foreach ($candidate in @(
        'C:\Program Files (x86)\Inno Setup 6\ISCC.exe',
        'C:\Program Files\Inno Setup 6\ISCC.exe'
    )) {
        if (Test-Path -LiteralPath $candidate) { $compiler = $candidate; break }
    }
}
if (-not $compiler) { throw 'Inno Setup 6 is required to build the installer.' }
$exe = (Resolve-Path -LiteralPath (Join-Path $BuildDirectory 'TurdPolish_artefacts/Release/Standalone/TurdPolish.exe')).Path
$playbackGuard = (Resolve-Path -LiteralPath (Join-Path $BuildDirectory 'Release/TurdPolishPlaybackGuard.exe')).Path
$vst3 = (Resolve-Path -LiteralPath (Join-Path $BuildDirectory 'TurdPolish_artefacts/Release/VST3/TurdPolish.vst3')).Path
if (-not (Test-Path -LiteralPath (Join-Path $vst3 'Contents/x86_64-win/TurdPolish.vst3') -PathType Leaf)) {
    throw 'Build the Release VST3 bundle before building the installer.'
}
$output = (New-Item -ItemType Directory -Force -Path (Join-Path $BuildDirectory 'installer')).FullName
$script = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../installer/TurdPolish.iss')).Path
$vst3Script = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../installer/TurdPolishVST3.iss')).Path
$archive = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../installer/vendor/VBCABLE_Driver_Pack46.zip')).Path
$expectedHash = 'BC44E8974191A5A2427D6C979E2DAB08DBB09925F3F435DFA2F0BA3E45B6EB90'
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $expectedHash) {
    throw 'The bundled VB-CABLE archive does not match the pinned official package.'
}
$cableDir = (New-Item -ItemType Directory -Path (Join-Path $output ("vbcable-" + [guid]::NewGuid()))).FullName
try {
    $driverDir = Join-Path $cableDir 'driver'
    Expand-Archive -LiteralPath $archive -DestinationPath $driverDir
    $setupSignature = Get-AuthenticodeSignature -LiteralPath (Join-Path $driverDir 'VBCABLE_Setup_x64.exe')
    if ($setupSignature.Status -ne 'Valid' -or $setupSignature.SignerCertificate.Subject -notlike '*BUREL VINCENT*') {
        throw 'The VB-CABLE setup signature could not be verified.'
    }
    & $compiler "/DAppVersion=$Version" "/DSourceVst3=$vst3" "/DOutputDir=$cableDir" $vst3Script
    if ($LASTEXITCODE -ne 0) { throw "VST3 installer build failed with code $LASTEXITCODE." }
    $vst3Setup = Join-Path $cableDir 'TurdPolishVST3Setup.exe'
    & $compiler "/DAppVersion=$Version" "/DSourceExe=$exe" "/DOutputDir=$output" "/DCableDir=$driverDir" "/DVst3Setup=$vst3Setup" "/DPlaybackGuard=$playbackGuard" $script
    $compileExitCode = $LASTEXITCODE
}
finally {
    $resolvedCableDir = (Resolve-Path -LiteralPath $cableDir).Path
    if ((Split-Path -Parent $resolvedCableDir) -ne $output -or
        (Split-Path -Leaf $resolvedCableDir) -notmatch '^vbcable-[0-9a-f-]{36}$') {
        throw 'Refusing to remove an unexpected temporary directory.'
    }
    Remove-Item -LiteralPath $resolvedCableDir -Recurse -Force
}
if ($compileExitCode -ne 0) { exit $compileExitCode }
$setup = Join-Path $output "TurdPolish-$Version-Windows-x64-Setup.exe"
if (-not (Test-Path -LiteralPath $setup -PathType Leaf)) { throw "Installer not found: $setup" }
Write-Host "Installer written to $setup"
