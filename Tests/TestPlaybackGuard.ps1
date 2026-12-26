param(
    [Parameter(Mandatory = $true)][string]$Guard,
    [Parameter(Mandatory = $true)][string]$TestDirectory
)

$ErrorActionPreference = 'Stop'
$directory = Join-Path (Resolve-Path -LiteralPath $TestDirectory).Path ('playback-test-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $directory | Out-Null
$snapshot = Join-Path $directory 'defaults.xml'
try {
    & $Guard
    if ($LASTEXITCODE -ne 2) { throw 'Invalid arguments were accepted.' }
    & $Guard restore $snapshot
    if ($LASTEXITCODE -ne 1) { throw 'A missing snapshot was accepted.' }

    Set-Content -LiteralPath $snapshot -Value '<broken' -Encoding UTF8
    & $Guard restore $snapshot
    if ($LASTEXITCODE -ne 1 -or (Test-Path -LiteralPath $snapshot)) { throw 'Malformed snapshot was not discarded.' }

    Set-Content -LiteralPath $snapshot -Value '<TurdPolishPlaybackDefaults created="1" />' -Encoding UTF8
    & $Guard restore $snapshot
    if ($LASTEXITCODE -ne 1 -or (Test-Path -LiteralPath $snapshot)) { throw 'Expired snapshot was not discarded.' }

    & $Guard capture $snapshot
    if ($LASTEXITCODE -eq 1) {
        Write-Output 'No usable Windows playback default was available for capture.'
    }
    elseif ($LASTEXITCODE -ne 0) { throw 'Playback capture failed unexpectedly.' }
    else {
        [xml]$state = Get-Content -LiteralPath $snapshot -Raw
        if ($state.DocumentElement.Name -ne 'TurdPolishPlaybackDefaults' -or
            -not $state.DocumentElement.GetAttribute('created') -or
            -not $state.DocumentElement.GetAttribute('boot') -or
            -not ($state.DocumentElement.GetAttribute('role0') -or
                  $state.DocumentElement.GetAttribute('role1') -or
                  $state.DocumentElement.GetAttribute('role2'))) {
            throw 'Playback capture did not contain the expected roles.'
        }
        Write-Output 'Windows playback defaults were captured successfully.'
    }
    # A synthetic snapshot without roles exercises the restore path without
    # changing any real Windows audio device.
    $now = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()
    Set-Content -LiteralPath $snapshot -Value "<TurdPolishPlaybackDefaults created=`"$now`" />" -Encoding UTF8
    & $Guard restore $snapshot
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $snapshot)) { throw 'Valid snapshot could not be retained.' }
    Write-Output 'Playback guard tests passed.'
}
finally {
    if (Test-Path -LiteralPath $snapshot) { Remove-Item -LiteralPath $snapshot }
    Remove-Item -LiteralPath $directory
}
