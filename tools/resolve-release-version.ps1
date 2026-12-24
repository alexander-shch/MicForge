param(
    [string]$RepositoryPath = (Get-Location).Path,
    [string]$Tag = '',
    [string]$NotesPath = ''
)

$ErrorActionPreference = 'Stop'

function Invoke-ReleaseGit {
    param([string[]]$Arguments)
    $result = & git -C $RepositoryPath @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Git command failed: $Arguments" }
    return $result
}

$cmake = Get-Content -LiteralPath (Join-Path $RepositoryPath 'CMakeLists.txt') -Raw
if ($cmake -notmatch 'set\(TURDPOLISH_BASE_VERSION "(\d+\.\d+\.\d+)"\)') {
    throw 'Cannot find the initial version in CMakeLists.txt'
}
$baseVersion = $Matches[1]
$versionPattern = '^v(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)$'
$tags = @(Invoke-ReleaseGit -Arguments @('tag', '--merged', 'HEAD', '--list', 'v*') |
    Where-Object { $_ -match $versionPattern } |
    Sort-Object { [version]($_.Substring(1)) } -Descending)

if ($Tag -and $Tag -notmatch $versionPattern) { throw "Invalid release tag: $Tag" }
if (-not $Tag) {
    # A rerun of an already tagged commit must reuse its version.
    $atHead = @(Invoke-ReleaseGit -Arguments @('tag', '--points-at', 'HEAD', '--list', 'v*') |
        Where-Object { $_ -match $versionPattern } |
        Sort-Object { [version]($_.Substring(1)) } -Descending)
    if ($atHead.Count -gt 0) { $Tag = $atHead[0] }
}

$previous = ''
if ($Tag) {
    $version = $Tag.Substring(1)
    $previous = $tags | Where-Object { [version]($_.Substring(1)) -lt [version]$version } |
        Select-Object -First 1
} elseif ($tags.Count -gt 0) {
    $previous = $tags[0]
}

$range = if ($previous) { "$previous..HEAD" } else { 'HEAD' }
$commits = @(Invoke-ReleaseGit -Arguments @('rev-list', '--no-merges', $range))
$level = 0
$groups = [ordered]@{
    'Breaking changes' = @()
    'Features' = @()
    'Fixes' = @()
    'Other changes' = @()
}
foreach ($commit in $commits) {
    $message = (Invoke-ReleaseGit -Arguments @('show', '-s', '--format=%B', $commit)) -join [Environment]::NewLine
    $subject = ([regex]::Split($message, '\r?\n')[0]).Trim()
    $type = ''
    $breaking = $message -match '(?m)^BREAKING[ -]CHANGE:\s'
    if ($subject -match '^([a-zA-Z][a-zA-Z0-9-]*)(?:\([^\r\n()]+\))?(!)?:\s+') {
        $type = $Matches[1].ToLowerInvariant()
        if ($Matches[2] -eq '!') { $breaking = $true }
    }
    $group = 'Other changes'
    $commitLevel = 0
    if ($breaking) {
        $commitLevel = 3
        $group = 'Breaking changes'
    } elseif ($type -eq 'feat') {
        $commitLevel = 2
        $group = 'Features'
    } elseif ($type -eq 'fix') {
        $commitLevel = 1
        $group = 'Fixes'
    } elseif ($type -in @('perf', 'refactor', 'revert') -or -not $type) {
        # Legacy messages and code improvements receive a patch release.
        $commitLevel = 1
    }
    $level = [Math]::Max($level, $commitLevel)
    $groups[$group] += "- $subject ($($commit.Substring(0, 7)))"
}

if (-not $Tag) {
    $baseline = if ($previous) { $previous.Substring(1) } else { $baseVersion }
    $parts = [version]$baseline
    $major, $minor, $patch = $parts.Major, $parts.Minor, $parts.Build
    switch ($level) {
        3 { $major++; $minor = 0; $patch = 0 }
        2 { $minor++; $patch = 0 }
        1 { $patch++ }
    }
    $version = "$major.$minor.$patch"
}

$release = [bool]($Tag -or $level -gt 0)
$notes = @("# TurdPolish $version", '')
foreach ($group in $groups.Keys) {
    if ($groups[$group].Count -gt 0) {
        $notes += "## $group", ''
        $notes += $groups[$group]
        $notes += ''
    }
}
if ($NotesPath) {
    $notes | Set-Content -LiteralPath $NotesPath -Encoding utf8
}
[pscustomobject]@{
    Version = $version
    Release = $release
    PreviousTag = $previous
}
