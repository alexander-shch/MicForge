# Installs the built TurdPolish VST3 into the system VST3 folder used by Wave Link.
# Run from an elevated PowerShell (Administrator) if "Program Files" needs rights.
$ErrorActionPreference = 'Stop'
$src = Join-Path $PSScriptRoot 'build\TurdPolish_artefacts\Release\VST3\TurdPolish.vst3'
$dstRoot = 'C:\Program Files\Common Files\VST3'
$dst = Join-Path $dstRoot 'TurdPolish.vst3'
if (-not (Test-Path $src)) { throw "Build output not found: $src. Build Release first." }
New-Item -ItemType Directory -Force -Path $dstRoot | Out-Null
if (Test-Path $dst) { Remove-Item -Recurse -Force $dst }
Copy-Item -Recurse -Force $src $dst
Write-Host "Installed to $dst"
Write-Host "Now open Wave Link -> Preferences -> Rescan Folders, then add TurdPolish on your mic channel."
