param(
    [Parameter(Mandatory = $true)][string]$InstallerPath,
    [string]$ExpectedVst3Binary
)

$ErrorActionPreference = 'Stop'
$installerItem = Get-Item -LiteralPath $InstallerPath -ErrorAction Stop
if ($installerItem.PSIsContainer) { throw 'InstallerPath must be a file.' }
$installer = $installerItem.FullName
$tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$testRoot = [IO.Path]::GetFullPath((Join-Path $tempRoot ("turdpolish-installer-smoke-" + [guid]::NewGuid().ToString('N'))))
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
    if ($runKey.GetValueNames() -contains 'TurdPolish') {
        $previousRun = $runKey.GetValue('TurdPolish', $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        $previousRunKind = $runKey.GetValueKind('TurdPolish')
    }
    $runKey.Close()
}
$hadPreviousRun = $null -ne $previousRun
$silentArgs = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
$vst3Task = if ($ExpectedVst3Binary) { 'vst3' } else { '!vst3' }

try {
    # Keep driver installation and startup registration out of CI.
    $setupArgs = $silentArgs + @(('/DIR="{0}"' -f $installDir), "/TASKS=!startup,!vbcable,$vst3Task")
    $setupProcess = Start-Process -FilePath $installer -ArgumentList $setupArgs -WindowStyle Hidden -Wait -PassThru
    if ($setupProcess.ExitCode -ne 0) { throw "Installer exited with code $($setupProcess.ExitCode)." }
    $installed = $true

    $exe = Join-Path $installDir 'TurdPolish.exe'
    $uninstaller = Join-Path $installDir 'unins000.exe'
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'Installed TurdPolish.exe was not found.' }
    if (-not (Test-Path -LiteralPath $uninstaller -PathType Leaf)) { throw 'The uninstaller was not created.' }

    if ($ExpectedVst3Binary) {
        $vst3 = Join-Path $env:CommonProgramW6432 'VST3/TurdPolish.vst3/Contents/x86_64-win/TurdPolish.vst3'
        if ((Get-FileHash -LiteralPath $ExpectedVst3Binary).Hash -ne (Get-FileHash -LiteralPath $vst3).Hash) {
            throw 'The installed VST3 does not match the release build.'
        }
        Write-Host 'Installer VST3 copy passed.'
    }

    $process = Start-Process -FilePath $exe -ArgumentList '--smoke-test' -WindowStyle Hidden -PassThru
    if (-not $process.WaitForExit(30000)) {
        Stop-Process -Id $process.Id -Force
        throw 'The installed app startup smoke test timed out.'
    }
    if ($process.ExitCode -ne 0) { throw "Installed app exited with code $($process.ExitCode)." }

    $uninstallProcess = Start-Process -FilePath $uninstaller -ArgumentList $silentArgs -WindowStyle Hidden -Wait -PassThru
    if ($uninstallProcess.ExitCode -ne 0) { throw "Uninstaller exited with code $($uninstallProcess.ExitCode)." }
    $installed = $false
    if (Test-Path -LiteralPath $exe) { throw 'The uninstaller did not remove TurdPolish.exe.' }
    if ($ExpectedVst3Binary -and -not (Test-Path -LiteralPath $vst3 -PathType Leaf)) {
        throw 'Removing the standalone app also removed the separately installed VST3.'
    }
    Write-Host 'Installer install, launch and uninstall smoke test passed.'
}
finally {
    if ($installed -and (Test-Path -LiteralPath (Join-Path $installDir 'unins000.exe') -PathType Leaf)) {
        $cleanupProcess = Start-Process -FilePath (Join-Path $installDir 'unins000.exe') -ArgumentList $silentArgs -WindowStyle Hidden -Wait -PassThru
        if ($cleanupProcess.ExitCode -ne 0) {
            Write-Warning "Installer cleanup exited with code $($cleanupProcess.ExitCode)."
        }
    }
    $runKey = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($runKeyPath)
    if ($hadPreviousRun) {
        $runKey.SetValue('TurdPolish', $previousRun, $previousRunKind)
    } else {
        $runKey.DeleteValue('TurdPolish', $false)
    }
    $runKey.Close()
    if (Test-Path -LiteralPath $testRoot) {
        $resolvedRoot = [IO.Path]::GetFullPath($testRoot)
        if (
            ([IO.Path]::GetDirectoryName($resolvedRoot).TrimEnd([char[]]@('\', '/')) -ne $tempRoot.TrimEnd([char[]]@('\', '/'))) -or
            ([IO.Path]::GetFileName($resolvedRoot) -notmatch '^turdpolish-installer-smoke-[0-9a-f]{32}$')
        ) {
            throw 'Refusing to remove an unexpected installer smoke-test directory.'
        }
        Remove-Item -LiteralPath $resolvedRoot -Recurse -Force
    }
}
