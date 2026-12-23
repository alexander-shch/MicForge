param(
    [Parameter(Mandatory = $true)][string]$InstallerPath
)

$ErrorActionPreference = 'Stop'
$installerItem = Get-Item -LiteralPath $InstallerPath -ErrorAction Stop
if ($installerItem.PSIsContainer) { throw 'InstallerPath must be a file.' }
$installer = $installerItem.FullName
$tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$testRoot = [IO.Path]::GetFullPath((Join-Path $tempRoot ("micforge-installer-smoke-" + [guid]::NewGuid().ToString('N'))))
if ([IO.Path]::GetDirectoryName($testRoot).TrimEnd([char[]]@('\', '/')) -ne $tempRoot.TrimEnd([char[]]@('\', '/'))) {
    throw 'Invalid temporary install path.'
}
$installDir = Join-Path $testRoot 'app'
$installed = $false
$runKeyPath = 'Software\Microsoft\Windows\CurrentVersion\Run'
$runKey = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($runKeyPath)
$previousRun = $null
$previousRunKind = [Microsoft.Win32.RegistryValueKind]::String
if ($runKey -ne $null) {
    if ($runKey.GetValueNames() -contains 'MicForge') {
        $previousRun = $runKey.GetValue('MicForge', $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        $previousRunKind = $runKey.GetValueKind('MicForge')
    }
    $runKey.Close()
}
$hadPreviousRun = $null -ne $previousRun

try {
    # Keep both the driver and startup tasks out of CI while exercising the
    # ordinary per-user application install path.
    $installerProcess = Start-Process -FilePath $installer `
        -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/DIR=`"$installDir`"", '/TASKS=!startup,!vbcable' `
        -Wait -PassThru
    if ($installerProcess.ExitCode -ne 0) { throw "Installer exited with code $($installerProcess.ExitCode)." }
    $installed = $true

    $exe = Join-Path $installDir 'MicForge.exe'
    $uninstaller = Join-Path $installDir 'unins000.exe'
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'Installed MicForge.exe was not found.' }
    if (-not (Test-Path -LiteralPath $uninstaller -PathType Leaf)) { throw 'The uninstaller was not created.' }

    $process = Start-Process -FilePath $exe -ArgumentList '--smoke-test' -WindowStyle Hidden -PassThru
    if (-not $process.WaitForExit(30000)) {
        Stop-Process -Id $process.Id -Force
        throw 'The installed app startup smoke test timed out.'
    }
    if ($process.ExitCode -ne 0) { throw "Installed app exited with code $($process.ExitCode)." }

    $uninstallerProcess = Start-Process -FilePath $uninstaller `
        -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' `
        -Wait -PassThru
    if ($uninstallerProcess.ExitCode -ne 0) { throw "Uninstaller exited with code $($uninstallerProcess.ExitCode)." }
    $installed = $false
    if (Test-Path -LiteralPath $exe) { throw 'The uninstaller did not remove MicForge.exe.' }
    Write-Host 'Installer install, launch and uninstall smoke test passed.'
}
finally {
    if ($installed -and (Test-Path -LiteralPath (Join-Path $installDir 'unins000.exe') -PathType Leaf)) {
        $cleanupProcess = Start-Process -FilePath (Join-Path $installDir 'unins000.exe') `
            -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' `
            -Wait -PassThru
        if ($cleanupProcess.ExitCode -ne 0) {
            Write-Warning "Installer cleanup exited with code $($cleanupProcess.ExitCode)."
        }
    }
    $runKey = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($runKeyPath)
    if ($hadPreviousRun) {
        $runKey.SetValue('MicForge', $previousRun, $previousRunKind)
    } else {
        $runKey.DeleteValue('MicForge', $false)
    }
    $runKey.Close()
    if (Test-Path -LiteralPath $testRoot) {
        $resolvedRoot = [IO.Path]::GetFullPath($testRoot)
        if (
            ([IO.Path]::GetDirectoryName($resolvedRoot).TrimEnd([char[]]@('\', '/')) -ne $tempRoot.TrimEnd([char[]]@('\', '/'))) -or
            ([IO.Path]::GetFileName($resolvedRoot) -notmatch '^micforge-installer-smoke-[0-9a-f]{32}$')
        ) {
            throw 'Refusing to remove an unexpected installer smoke-test directory.'
        }
        Remove-Item -LiteralPath $resolvedRoot -Recurse -Force
    }
}
