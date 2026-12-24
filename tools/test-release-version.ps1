$ErrorActionPreference = 'Stop'
$resolver = Join-Path $PSScriptRoot 'resolve-release-version.ps1'
$tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$repo = [IO.Path]::GetFullPath((Join-Path $tempRoot ("turdpolish-version-test-" + [guid]::NewGuid().ToString('N'))))
if ([IO.Path]::GetDirectoryName($repo).TrimEnd('\', '/') -ne $tempRoot.TrimEnd('\', '/')) {
    throw 'Invalid temporary repository path'
}

function Invoke-TestGit {
    param([string[]]$Arguments)
    & git -C $repo @Arguments | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Git test setup failed: $Arguments" }
}

function Assert-Version {
    param([string]$Expected, [bool]$Release, [string]$Tag = '')
    $result = & $resolver -RepositoryPath $repo -Tag $Tag
    if ($result.Version -ne $Expected -or $result.Release -ne $Release) {
        throw "Expected $Expected release=$Release, got $($result.Version) release=$($result.Release)"
    }
}

try {
    New-Item -ItemType Directory -Path $repo | Out-Null
    Invoke-TestGit -Arguments @('init', '-q')
    Invoke-TestGit -Arguments @('config', 'user.name', 'Version Test')
    Invoke-TestGit -Arguments @('config', 'user.email', 'version-test@example.invalid')
    Set-Content -LiteralPath (Join-Path $repo 'CMakeLists.txt') -Value 'set(TURDPOLISH_BASE_VERSION "0.1.0")'
    Invoke-TestGit -Arguments @('add', 'CMakeLists.txt')
    Invoke-TestGit -Arguments @('commit', '-q', '-m', 'chore: initialize')
    Assert-Version '0.1.0' $false
    Invoke-TestGit -Arguments @('tag', 'v0.1.0')
    Invoke-TestGit -Arguments @('commit', '-q', '--allow-empty', '-m', 'fix(eq): reset bands')
    Assert-Version '0.1.1' $true
    Invoke-TestGit -Arguments @('commit', '-q', '--allow-empty', '-m', 'feat: add presets')
    Assert-Version '0.2.0' $true
    Invoke-TestGit -Arguments @('commit', '-q', '--allow-empty', '-m', 'refactor!: change state format')
    Assert-Version '1.0.0' $true
    Invoke-TestGit -Arguments @('tag', 'v1.0.0')
    Assert-Version '1.0.0' $true
    Invoke-TestGit -Arguments @('commit', '-q', '--allow-empty', '-m', 'docs: update guide')
    Assert-Version '1.0.0' $false
    Invoke-TestGit -Arguments @('commit', '-q', '--allow-empty', '-m', 'refactor: update routing', '-m', 'BREAKING CHANGE: new routing')
    Assert-Version '2.0.0' $true
    Assert-Version '1.0.0' $true 'v1.0.0'
    $rejected = $false
    try { & $resolver -RepositoryPath $repo -Tag 'v1.0' | Out-Null }
    catch { $rejected = $true }
    if (-not $rejected) { throw 'Invalid tag was accepted' }
    Write-Host 'Release version tests passed.'
} finally {
    if ([IO.Directory]::Exists($repo)) {
        Get-ChildItem -LiteralPath $repo -Force -Recurse -File | ForEach-Object {
            if ($_.IsReadOnly) { $_.IsReadOnly = $false }
        }
        [IO.Directory]::Delete($repo, $true)
    }
}
