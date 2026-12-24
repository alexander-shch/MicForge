param([string]$BuildDirectory = 'build')

$ErrorActionPreference = 'Stop'
if (Get-Process -Name TurdPolish -ErrorAction SilentlyContinue) {
    throw 'Close any running TurdPolish standalone instance before the smoke test.'
}
$exe = (Resolve-Path -LiteralPath (Join-Path $BuildDirectory 'TurdPolish_artefacts/Release/Standalone/TurdPolish.exe')).Path
$process = Start-Process -FilePath $exe -ArgumentList '--smoke-test' -WindowStyle Hidden -PassThru
if (-not $process.WaitForExit(30000)) {
    Stop-Process -Id $process.Id -Force
    throw 'Standalone startup smoke test timed out.'
}
if ($process.ExitCode -ne 0) { throw "Standalone exited with code $($process.ExitCode)." }
Write-Host 'Standalone startup smoke test passed.'
