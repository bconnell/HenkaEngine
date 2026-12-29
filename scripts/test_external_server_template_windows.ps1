param(
    [switch]$NoLocalProviders
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")
. (Join-Path $PSScriptRoot "henka_external_template_notice_policy.ps1")

function Invoke-ExternalServerNative {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @(),
        [Parameter(Mandatory = $true)][string]$WorkingDirectory,
        [Parameter(Mandatory = $true)][string]$Label,
        [int]$TimeoutMilliseconds = 600000
    )
    Invoke-HenkaNative -FilePath $FilePath -Arguments $Arguments -WorkingDirectory $WorkingDirectory -Label $Label -TimeoutMilliseconds $TimeoutMilliseconds
}

$repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$templateRoot = Join-Path $repoRoot "templates\external_server_minimal"
$templateLicense = Join-Path $templateRoot 'HENKA_TEMPLATE_LICENSE.txt'
$engineLicense = Join-Path $repoRoot 'LICENSE'
if ((Get-FileHash -LiteralPath $templateLicense -Algorithm SHA256).Hash -ne
    (Get-FileHash -LiteralPath $engineLicense -Algorithm SHA256).Hash) {
    throw "Template source MIT notice differs from its engine source authority."
}
$validationParent = Join-Path (Get-HenkaBuildRoot -RepositoryRoot $repoRoot) "tv"
$validationRoot = Join-Path $validationParent "external_server_minimal"
$validationSource = Join-Path $validationRoot "external_server_minimal_src"
$validationBuild = Join-Path $validationRoot "external_server_minimal_build"
$cmake = Get-HenkaCMakePath
$configureArguments = @(
    "-S", $validationSource,
    "-B", $validationBuild,
    "-DHENKA_ENGINE_DIR=$repoRoot",
    "-DCMAKE_SUPPRESS_REGENERATION=ON"
)
$dependencySelection = Resolve-HenkaBuildDependencyRoot `
    -RepositoryRoot $repoRoot `
    -BuildRoot $validationBuild `
    -Providers @("ENET", "LUA", "MINIAUDIO", "STB")
$fetchArguments = @{
    DependencyRoot = $dependencySelection.Root
    Providers = @("ENET", "LUA", "MINIAUDIO", "STB")
    PinnedRevisions = (Get-HenkaCMakeDependencyPins -RepositoryRoot $repoRoot -Providers @("ENET", "LUA", "MINIAUDIO", "STB"))
}
if ($NoLocalProviders) {
    $fetchArguments.NoLocalProviders = $true
}
$fetchContent = Get-HenkaCMakeFetchContentArguments @fetchArguments
$configureArguments += @($fetchContent.Arguments)
Write-HenkaCMakeFetchContentStatus -Resolution $fetchContent

Write-Host "cmake: $cmake"
Write-Host "repo: $repoRoot"

function Remove-GeneratedValidationTree {
    param([Parameter(Mandatory = $true)][string]$Path)

    $fullPath = [System.IO.Path]::GetFullPath($Path)
    $parentPath = [System.IO.Path]::GetFullPath($validationParent)
    $stableRoot = [System.IO.Path]::Combine($parentPath, "external_server_minimal")
    $stableSource = [System.IO.Path]::Combine($stableRoot, "external_server_minimal_src")
    if ($fullPath -ne $stableRoot -and $fullPath -ne $stableSource -and
        -not ($fullPath.StartsWith($parentPath + [System.IO.Path]::DirectorySeparatorChar, [System.StringComparison]::OrdinalIgnoreCase) -and
            [System.IO.Path]::GetFileName($fullPath) -match '^server_ext_[0-9]{8}_[0-9]{6}$')) {
        throw "Refusing to remove a non-owned external-server generated path: $fullPath"
    }
    if (Test-Path -LiteralPath $fullPath) {
        Remove-Item -LiteralPath $fullPath -Recurse -Force -ErrorAction Stop
    }
}

[System.IO.Directory]::CreateDirectory($validationParent) | Out-Null
$legacyValidationRoots = @(
    Get-ChildItem -LiteralPath $validationParent -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^server_ext_[0-9]{8}_[0-9]{6}$' }
)
foreach ($legacyRoot in $legacyValidationRoots) {
    Remove-GeneratedValidationTree -Path $legacyRoot.FullName
}
if ($legacyValidationRoots.Count -gt 0) {
    Write-Host "Retired $($legacyValidationRoots.Count) superseded external-server validation tree(s)."
}

[System.IO.Directory]::CreateDirectory($validationRoot) | Out-Null
Write-HenkaGeneratedRootMarker `
    -RepoRoot $repoRoot `
    -Path $validationRoot `
    -Purpose "stable external server template validation scratch" `
    -RetentionClass "CACHE" `
    -Active $true `
    -CleanupEligible $false `
    -CleanupCondition "retained_for_reuse" | Out-Null
Remove-GeneratedValidationTree -Path $validationSource
Copy-Item -LiteralPath $templateRoot -Destination $validationSource -Recurse

Invoke-ExternalServerNative -FilePath $cmake -Arguments $configureArguments -WorkingDirectory $repoRoot -Label "Configure external server template"
Invoke-ExternalServerNative -FilePath $cmake -Arguments @("--build", $validationBuild, "--config", "Debug") -WorkingDirectory $repoRoot -Label "Build external server template"

$templateExe = Join-Path $validationBuild "Debug\external_server_minimal.exe"
if (-not (Test-Path -LiteralPath $templateExe -PathType Leaf)) {
    throw "The external server template executable was not produced: $templateExe"
}
$noticeOutputRoot = Split-Path -Parent $templateExe
$developmentMarkerSource = Join-Path $templateRoot 'DEVELOPMENT-ONLY.txt'
Assert-HenkaExternalTemplateNotices -RuntimeRoot $noticeOutputRoot -EngineLicense $engineLicense -DevelopmentMarkerSource $developmentMarkerSource
Write-Host "[pass] External consumer development notices; not a distribution package"
$validationSourceIdentity = Get-HenkaSourceIdentity -RepoRoot $repoRoot
Write-Host ("External consumer validation-only engine source identity: " + $validationSourceIdentity.source_identity)
Write-Host ("External consumer validation-only executable SHA-256: " + (Get-FileHash -LiteralPath $templateExe -Algorithm SHA256).Hash.ToLowerInvariant())
Write-Host ("External consumer engine notice SHA-256: " + (Get-FileHash -LiteralPath $engineLicense -Algorithm SHA256).Hash.ToLowerInvariant())


$result = Invoke-HenkaNativeCapture `
    -FilePath $templateExe `
    -WorkingDirectory (Split-Path -Parent $templateExe) `
    -Label "Run external server template smoke test" `
    -TimeoutMilliseconds 30000
if ($result.Stdout -notmatch "External server template initialized\.") {
    throw "The external server template smoke test did not print the expected initialization output."
}
Write-HenkaGeneratedRootMarker `
    -RepoRoot $repoRoot `
    -Path $validationRoot `
    -Purpose "stable external server template validation scratch" `
    -RetentionClass "CACHE" `
    -Active $false `
    -CleanupEligible $false `
    -CleanupCondition "retained_for_reuse" | Out-Null
Write-Host "[pass] External server template configured, built, and ran successfully."
