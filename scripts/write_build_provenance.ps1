param(
    [Parameter(Mandatory = $true)]
    [string]$RepoRoot,

    [string]$BuildRoot = "",

    [Parameter(Mandatory = $true)]
    [ValidateSet("Debug", "Release")]
    [string]$Configuration,

    [Parameter(Mandatory = $true)]
    [string]$ExecutablePath,

    [ValidateSet("executable", "static-library", "shared-library", "other")]
    [string]$ArtifactKind = "executable",

    [Parameter(Mandatory = $true)]
    [string]$CMakePath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")
. (Join-Path $PSScriptRoot "henka_package_runtime_dll_policy.ps1")
. (Join-Path $PSScriptRoot "henka_dedicated_server_package_policy.ps1")

$git = Get-HenkaGitPath

function Invoke-GitCapture {
    param([string[]]$Arguments)

    $previousPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = "SilentlyContinue"
        $output = @(& $git -C $RepoRoot @Arguments 2>$null)
        $exitCode = $LASTEXITCODE
    }
    finally {
        $ErrorActionPreference = $previousPreference
    }

    if ($exitCode -ne 0) {
        throw "Git provenance query failed: git $($Arguments -join ' ')"
    }
    return @($output | ForEach-Object { [string]$_ })
}

$repoPath = [System.IO.Path]::GetFullPath($RepoRoot).TrimEnd([char[]]@("\", "/"))
$exePath = [System.IO.Path]::GetFullPath($ExecutablePath)
$cmakePath = [System.IO.Path]::GetFullPath($CMakePath)
$resolvedBuildRoot = if ([string]::IsNullOrWhiteSpace($BuildRoot)) {
    Get-HenkaBuildRoot -RepositoryRoot $repoPath
} else {
    Resolve-HenkaLocalPath -RepositoryRoot $repoPath -Path $BuildRoot
}
$buildPrefix = $resolvedBuildRoot.TrimEnd([char[]]@("\", "/")) + [System.IO.Path]::DirectorySeparatorChar

if ((-not (Test-Path -LiteralPath (Join-Path $repoPath ".git") -PathType Leaf) -and
     -not (Test-Path -LiteralPath (Join-Path $repoPath ".git") -PathType Container)) -or
    -not (Test-Path -LiteralPath (Join-Path $repoPath "CMakeLists.txt") -PathType Leaf)) {
    throw "The provenance repository root is not a Henka checkout."
}
if (-not (Test-Path -LiteralPath $exePath -PathType Leaf)) {
    throw "The built sandbox executable was not found: $exePath"
}
if (-not $exePath.StartsWith($buildPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "The built artifact is outside its canonical-local build root."
}
if (-not (Test-Path -LiteralPath $cmakePath -PathType Leaf)) {
    throw "The resolved CMake executable was not found: $cmakePath"
}

$commitLines = @(Invoke-GitCapture @("rev-parse", "HEAD"))
$branchLines = @(Invoke-GitCapture @("branch", "--show-current"))
if ($commitLines.Count -ne 1 -or $branchLines.Count -gt 1) {
    throw "Git provenance output had an unexpected shape."
}
$sourceIdentity = Get-HenkaSourceIdentity -RepoRoot $repoPath

$detachedHead = $branchLines.Count -eq 0 -or [string]::IsNullOrWhiteSpace([string]$branchLines[0])
$branch = if ($detachedHead) { "detached" } else { ([string]$branchLines[0]).Trim() }
$gitRef = if (-not [string]::IsNullOrWhiteSpace($env:GITHUB_REF)) {
    $env:GITHUB_REF
}
elseif (-not [string]::IsNullOrWhiteSpace($env:GITHUB_REF_NAME)) {
    $env:GITHUB_REF_NAME
}
else {
    $branch
}
$headRef = if ([string]::IsNullOrWhiteSpace($env:GITHUB_HEAD_REF)) { "" } else { $env:GITHUB_HEAD_REF }

$cmakeVersionLines = @(& $cmakePath --version 2>$null)
if ($LASTEXITCODE -ne 0 -or $cmakeVersionLines.Count -lt 1) {
    throw "CMake version could not be read for build provenance."
}

$relativeExe = $exePath.Substring($buildPrefix.Length).Replace("\", "/")
$runtimeDlls = @()
if ($relativeExe -ieq "examples/sandbox3d/$Configuration/henka_sandbox3d.exe") {
    $runtimeDlls = @(Get-HenkaDeclaredRuntimeDllPlan -BuildRoot $resolvedBuildRoot -Configuration $Configuration -ExecutablePath $exePath)
}
$manifest = [ordered]@{
    schema_version = 3
    commit_sha = $sourceIdentity.commit_sha
    branch = $branch
    git_ref = $gitRef
    head_ref = $headRef
    detached_head = $detachedHead
    source_state = $sourceIdentity.source_state
    source_identity = $sourceIdentity.source_identity
    configuration = $Configuration
    architecture = if ([string]::IsNullOrWhiteSpace($env:PROCESSOR_ARCHITECTURE)) { "unknown" } else { $env:PROCESSOR_ARCHITECTURE }
    cmake_path = $cmakePath
    cmake_version = ([string]$cmakeVersionLines[0]).Trim()
    artifact_kind = $ArtifactKind
    artifact_relative_path = $relativeExe
    artifact_sha256 = (Get-FileHash -LiteralPath $exePath -Algorithm SHA256).Hash.ToLowerInvariant()
    artifact_last_write_utc = (Get-Item -LiteralPath $exePath).LastWriteTimeUtc.ToString("o")
    executable_relative_path = $relativeExe
    executable_sha256 = (Get-FileHash -LiteralPath $exePath -Algorithm SHA256).Hash.ToLowerInvariant()
    executable_last_write_utc = (Get-Item -LiteralPath $exePath).LastWriteTimeUtc.ToString("o")
    runtime_dlls = $runtimeDlls
    generated_utc = [DateTime]::UtcNow.ToString("o")
}

$isDedicated = $relativeExe -ieq "examples/dedicated_server/$Configuration/henka_dedicated_server.exe"
if ($isDedicated) {
    Assert-HenkaDedicatedServerStaticRuntime -BuildRoot $resolvedBuildRoot -Configuration $Configuration -ExecutablePath $exePath
    $manifest['dedicated_cache_sha256'] = (Get-FileHash -LiteralPath (Join-Path $resolvedBuildRoot 'CMakeCache.txt') -Algorithm SHA256).Hash
}
$manifestName = if ($isDedicated) { "henka-dedicated-build-info-$Configuration.json" } else { "henka-build-info.json" }
$manifestPath = Join-Path $resolvedBuildRoot $manifestName
$tempPath = $manifestPath + "." + [Guid]::NewGuid().ToString("N") + ".tmp"
$backupPath = $manifestPath + "." + [Guid]::NewGuid().ToString("N") + ".bak"
try {
    Write-HenkaUtf8NoBom `
        -Path $tempPath `
        -Text (($manifest | ConvertTo-Json -Depth 4) + [Environment]::NewLine)

    if (Test-Path -LiteralPath $manifestPath -PathType Leaf) {
        [System.IO.File]::Replace($tempPath, $manifestPath, $backupPath, $true)
        Remove-Item -LiteralPath $backupPath -Force -ErrorAction SilentlyContinue
    }
    else {
        [System.IO.File]::Move($tempPath, $manifestPath)
    }
}
finally {
    Remove-Item -LiteralPath $tempPath -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $backupPath -Force -ErrorAction SilentlyContinue
}

Write-Host "Build provenance ready:"
Write-Host "  $manifestPath"
