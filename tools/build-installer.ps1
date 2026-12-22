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
$exe = (Resolve-Path -LiteralPath (Join-Path $BuildDirectory 'MicForge_artefacts/Release/Standalone/MicForge.exe')).Path
$output = (New-Item -ItemType Directory -Force -Path (Join-Path $BuildDirectory 'installer')).FullName
$script = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../installer/MicForge.iss')).Path
$archive = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../installer/vendor/VBCABLE_Driver_Pack46.zip')).Path
$expectedHash = 'BC44E8974191A5A2427D6C979E2DAB08DBB09925F3F435DFA2F0BA3E45B6EB90'
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $expectedHash) {
    throw 'The bundled VB-CABLE archive does not match the pinned official package.'
}
$cableDir = (New-Item -ItemType Directory -Path (Join-Path $output ("vbcable-" + [guid]::NewGuid()))).FullName
try {
    Expand-Archive -LiteralPath $archive -DestinationPath $cableDir
    $setupSignature = Get-AuthenticodeSignature -LiteralPath (Join-Path $cableDir 'VBCABLE_Setup_x64.exe')
    if ($setupSignature.Status -ne 'Valid' -or $setupSignature.SignerCertificate.Subject -notlike '*BUREL VINCENT*') {
        throw 'The VB-CABLE setup signature could not be verified.'
    }
    & $compiler "/DAppVersion=$Version" "/DSourceExe=$exe" "/DOutputDir=$output" "/DCableDir=$cableDir" $script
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
$setup = Join-Path $output "MicForge-$Version-Windows-x64-Setup.exe"
if (-not (Test-Path -LiteralPath $setup -PathType Leaf)) { throw "Installer not found: $setup" }
Write-Host "Installer written to $setup"
