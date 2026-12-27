param(
    [switch]$SkipVisualCaptureRuntimeCleanupRegression,
    [switch]$SkipFetchContentCleanupRegressions
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")

$repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$manager = Join-Path $PSScriptRoot "manage_generated_artifacts_windows.ps1"
$captureScript = Join-Path $PSScriptRoot "capture_visual_evidence_windows.ps1"
$buildRoot = Get-HenkaBuildRoot -RepositoryRoot $repoRoot
$localRoot = Get-HenkaLocalRoot -RepositoryRoot $repoRoot
$testTemporaryRoot = Get-HenkaTestTemporaryRoot -RepositoryRoot $repoRoot
$legacyTestTemporaryRoot = Join-Path $localRoot "test_tmp"
$legacyTestCandidate = Join-Path $legacyTestTemporaryRoot ("gal-legacy-" + [Guid]::NewGuid().ToString("N"))
$captureExecutable = Join-Path $buildRoot "examples\sandbox3d\Debug\henka_sandbox3d.exe"
$captureRuntimeRoot = $testTemporaryRoot
$testRoot = Join-Path $testTemporaryRoot ("gal-" + [Guid]::NewGuid().ToString("N"))
$outside = Join-Path $localRoot ("generated-artifact-lifecycle-outside-" + [Guid]::NewGuid().ToString("N"))
$junction = Join-Path $testRoot "junction"
$captureProbeNewPaths = @()
$cleanupFailures = New-Object 'System.Collections.Generic.List[string]'
$ownedTestRepositories = New-Object 'System.Collections.Generic.List[string]'

function Get-VisualCaptureRuntimePaths {
    if (-not (Test-Path -LiteralPath $captureRuntimeRoot -PathType Container)) {
        return @()
    }

    return @(
        Get-ChildItem -LiteralPath $captureRuntimeRoot -Directory -Filter "visual-evidence-runtime-*" -Force -ErrorAction SilentlyContinue |
            Select-Object -ExpandProperty FullName
    )
}

function Write-TestMarker {
    param(
        [Parameter(Mandatory = $true)] [string]$Path,
        [Parameter(Mandatory = $true)] [string]$RetentionClass,
        [Parameter(Mandatory = $true)] [bool]$Active,
        [Parameter(Mandatory = $true)] [bool]$CleanupEligible,
        [string]$CleanupCondition = "",
        [string]$Purpose = "bounded cleanup contract regression",
        [string]$SourceSha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
    )

    $marker = [ordered]@{
        schema_version = 1
        owner = "generated-artifact-lifecycle-regression"
        purpose = $Purpose
        source_sha = $SourceSha
        configuration = "Debug"
        created_utc = [DateTime]::UtcNow.ToString("o")
        retention_class = $RetentionClass
        cleanup_owner = "generated-artifact-lifecycle-regression"
        cleanup_condition = if (-not [string]::IsNullOrWhiteSpace($CleanupCondition)) {
            $CleanupCondition
        } elseif ($CleanupEligible) { "proof_consumed" } else { "active_or_protected" }
        active = $Active
        cleanup_eligible = $CleanupEligible
    }
    $marker | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $Path ".henka-generated.json")
}

function Invoke-Manager {
    param(
        [Parameter(Mandatory = $true)] [string[]]$Arguments,
        [string]$ManagerScript = ""
    )
    if ([string]::IsNullOrWhiteSpace($ManagerScript)) {
        $ManagerScript = $manager
    }
    $previousErrorActionPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = "Continue"
        $output = @(& powershell.exe -NoProfile -NonInteractive -File $ManagerScript @Arguments 2>&1)
        return [pscustomobject]@{
            ExitCode = $LASTEXITCODE
            Output = (($output | ForEach-Object { [string]$_ }) -join "`n")
        }
    }
    finally {
        $ErrorActionPreference = $previousErrorActionPreference
    }
}

function Assert-ManagerFailure {
    param(
        [Parameter(Mandatory = $true)] [string[]]$Arguments,
        [Parameter(Mandatory = $true)] [string]$ExpectedText,
        [string]$ManagerScript = ""
    )
    $result = Invoke-Manager -Arguments $Arguments -ManagerScript $ManagerScript
    # Native PowerShell hosts wrap error messages differently. Compare the
    # expected reason after removing continuation prefixes and folding whitespace,
    # while still requiring an actual nonzero process result.
    $normalizedOutput = ($result.Output -replace '(?m)^\s*\|\s*', '') -replace '\s+', ' '
    if ($result.ExitCode -eq 0 -or $normalizedOutput -notmatch [regex]::Escape($ExpectedText)) {
        throw "Expected lifecycle manager failure containing '$ExpectedText'. Output: $($result.Output)"
    }
}

function New-CMakeFetchContentCleanupCandidate {
    param(
        [Parameter(Mandatory = $true)] [string]$Name,
        [Parameter(Mandatory = $true)] [string]$PinnedRevision,
        [switch]$DirtyDependency,
        [switch]$MismatchedDependency,
        [switch]$UnexpectedGitPath,
        [switch]$WrongOrigin
    )

    $candidate = Join-Path $testRoot $Name
    $sourceRoot = $repoRoot
    $dependencyRoot = Join-Path $candidate "_deps"
    $dependencyResolution = Resolve-HenkaBuildDependencyRoot `
        -RepositoryRoot $repoRoot `
        -BuildRoot $buildRoot `
        -Providers @("ENET")
    if ($null -eq $dependencyResolution) {
        throw "The canonical Henka build dependency resolver did not find its ENet fixture source."
    }
    $dependencyRootPath = switch ([string]$dependencyResolution.Mode) {
        "build-local" { [string]$dependencyResolution.Root; break }
        "shared" { Get-HenkaCMakeSharedDependencyRoot -RepositoryRoot $repoRoot; break }
        default { "" }
    }
    if ([string]::IsNullOrWhiteSpace($dependencyRootPath)) {
        throw "The canonical Henka build dependency resolver returned unsupported mode '$($dependencyResolution.Mode)' for the ENet fixture."
    }
    $resolvedDependency = Join-Path $dependencyRootPath "enet-src"
    if (-not (Test-Path -LiteralPath $resolvedDependency -PathType Container)) {
        throw "The resolved Henka ENet fixture source is unavailable: $resolvedDependency"
    }
    $dependencyClone = if ($UnexpectedGitPath.IsPresent) {
        Join-Path $candidate "unexpected-src"
    } else {
        Join-Path $dependencyRoot "enet-src"
    }
    New-Item -ItemType Directory -Path $candidate,$dependencyRoot -Force | Out-Null
    $gitPath = Get-HenkaGitPath
    $sourceSha = ([string](& $gitPath -C $sourceRoot rev-parse HEAD)).Trim()
    if ($LASTEXITCODE -ne 0 -or $sourceSha -notmatch "^[0-9a-f]{40}$") {
        throw "Could not identify the Henka CMake source fixture commit."
    }

    $fetchContentPins = Get-HenkaCMakeFetchContentPins -PinSourceRoot $sourceRoot
    if (-not $fetchContentPins.ContainsKey("ENET")) {
        throw "The Henka CMake source fixture has no ENet FetchContent declaration."
    }
    $fetchContentPin = $fetchContentPins["ENET"]
    if (-not $fetchContentPin.Immutable -or
        -not [string]::Equals([string]$fetchContentPin.Commit, $PinnedRevision, [System.StringComparison]::OrdinalIgnoreCase) -or
        [string]::IsNullOrWhiteSpace([string]$fetchContentPin.Repository)) {
        throw "The ENet test fixture does not match Henka's immutable FetchContent declaration."
    }
    $resolvedSourceValidation = Test-HenkaPinnedFetchContentSource `
        -RepositoryRoot $repoRoot `
        -SourceRoot $resolvedDependency `
        -Marker "CMakeLists.txt" `
        -PinnedCommit ([string]$fetchContentPin.Commit) `
        -PinnedRepository ([string]$fetchContentPin.Repository)
    if (-not $resolvedSourceValidation.Available) {
        throw "The resolved ENet source is not an exact clean mirror of Henka's pin: $($resolvedSourceValidation.RejectionReason)"
    }

    # A generated build may be cleaned only when its nested FetchContent source
    # also has a verified copy in Henka's shared dependency cache. Hosted jobs
    # can start without that cache, so establish the exact pinned mirror from
    # the already-resolved source before exercising the positive cleanup case.
    $fetchContentDefinitions = Get-HenkaCMakeFetchContentDefinitions
    $sharedDependencyRoot = Get-HenkaCMakeSharedDependencyRoot -RepositoryRoot $repoRoot
    $sharedMirror = Join-Path $sharedDependencyRoot ([string]$fetchContentDefinitions["ENET"].RelativePath)
    if (-not (Test-Path -LiteralPath $sharedMirror -PathType Container)) {
        $sharedMirrorParent = Split-Path -Parent $sharedMirror
        New-Item -ItemType Directory -Path $sharedMirrorParent -Force | Out-Null
        $sharedMirrorStage = Join-Path $testRoot ("shared-enet-" + [Guid]::NewGuid().ToString("N"))
        $gitPath = Get-HenkaGitPath
        & $gitPath clone --quiet --local --no-hardlinks $resolvedDependency $sharedMirrorStage
        if ($LASTEXITCODE -ne 0) { throw "Could not stage the canonical pinned ENet shared-cache fixture." }
        & $gitPath -C $sharedMirrorStage remote set-url origin ([string]$fetchContentPin.Repository)
        if ($LASTEXITCODE -ne 0) { throw "Could not set the canonical ENet shared-cache fixture origin." }
        $stagedMirrorValidation = Test-HenkaPinnedFetchContentSource `
            -RepositoryRoot $repoRoot `
            -SourceRoot $sharedMirrorStage `
            -Marker "CMakeLists.txt" `
            -PinnedCommit ([string]$fetchContentPin.Commit) `
            -PinnedRepository ([string]$fetchContentPin.Repository)
        if (-not $stagedMirrorValidation.Available) {
            throw "The staged canonical ENet shared-cache fixture is not an exact clean pin: $($stagedMirrorValidation.RejectionReason)"
        }
        if (-not (Test-Path -LiteralPath $sharedMirror -PathType Container)) {
            Move-Item -LiteralPath $sharedMirrorStage -Destination $sharedMirror
        }
    }
    $sharedMirrorValidation = Test-HenkaPinnedFetchContentSource `
        -RepositoryRoot $repoRoot `
        -SourceRoot $sharedMirror `
        -Marker "CMakeLists.txt" `
        -PinnedCommit ([string]$fetchContentPin.Commit) `
        -PinnedRepository ([string]$fetchContentPin.Repository)
    if (-not $sharedMirrorValidation.Available) {
        throw "The canonical shared ENet source is not an exact clean pin: $($sharedMirrorValidation.RejectionReason)"
    }

    & $gitPath clone --quiet --local --no-hardlinks $resolvedDependency $dependencyClone
    if ($LASTEXITCODE -ne 0) { throw "Could not clone the shared pinned ENet dependency into the generated CMake fixture." }
    $ownedTestRepositories.Add([System.IO.Path]::GetFullPath($dependencyClone))
    $fixtureOrigin = [string]$fetchContentPin.Repository
    if ($WrongOrigin.IsPresent) {
        $fixtureOrigin = $resolvedDependency
    }
    & $gitPath -C $dependencyClone remote set-url origin $fixtureOrigin
    if ($LASTEXITCODE -ne 0) { throw "Could not set the generated ENet fixture's origin metadata." }
    $actualFixtureOrigin = ([string](& $gitPath -C $dependencyClone remote get-url origin)).Trim()
    if ($LASTEXITCODE -ne 0 -or
        -not $actualFixtureOrigin.TrimEnd("/").Equals(
            $fixtureOrigin.TrimEnd("/"),
            [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "The generated ENet fixture origin does not match its requested test value."
    }
    if ($DirtyDependency.IsPresent) {
        Add-Content -LiteralPath (Join-Path $dependencyClone "CMakeLists.txt") -Value "`n# lifecycle dirty-source negative control"
    }
    if ($MismatchedDependency.IsPresent) {
        Add-Content -LiteralPath (Join-Path $dependencyClone "CMakeLists.txt") -Value "`n# lifecycle revision-mismatch negative control"
        & $gitPath -C $dependencyClone config user.name "Henka lifecycle regression"
        if ($LASTEXITCODE -ne 0) { throw "Could not configure the generated ENet dependency fixture identity." }
        & $gitPath -C $dependencyClone config user.email "henka-lifecycle-regression@example.invalid"
        if ($LASTEXITCODE -ne 0) { throw "Could not configure the generated ENet dependency fixture identity." }
        & $gitPath -C $dependencyClone add -- CMakeLists.txt
        if ($LASTEXITCODE -ne 0) { throw "Could not stage the generated ENet dependency fixture change." }
        & $gitPath -C $dependencyClone commit --quiet -m "fixture: mismatch pinned dependency revision"
        if ($LASTEXITCODE -ne 0) { throw "Could not create the generated ENet dependency mismatch." }
    }

    $cache = @(
        "CMAKE_HOME_DIRECTORY:INTERNAL=$($sourceRoot.Replace('\', '/'))",
        "FETCHCONTENT_FULLY_DISCONNECTED:BOOL=OFF"
    ) -join "`n"
    Set-Content -LiteralPath (Join-Path $candidate "CMakeCache.txt") -Value $cache -Encoding ASCII
    Write-TestMarker -Path $candidate -RetentionClass "REBUILDABLE" -Active $false -CleanupEligible $true `
        -CleanupCondition "source inputs are preserved and no validation process is using this build root" `
        -Purpose "CMake build output" -SourceSha $sourceSha
    return [pscustomobject]@{ Candidate = $candidate; SourceRoot = $sourceRoot; DependencyClone = $dependencyClone }
}

function New-MissingSharedMirrorCleanupFixture {
    param(
        [Parameter(Mandatory = $true)] [string]$PinnedRevision,
        [Parameter(Mandatory = $true)] [string]$PinnedRepository,
        [Parameter(Mandatory = $true)] [string]$DependencySource
    )

    $fixtureRepository = Join-Path $testRoot "missing-shared-mirror-repository"
    $fixtureScripts = Join-Path $fixtureRepository "scripts"
    $fixtureLocalRoot = Join-Path $testRoot "_local"
    $fixtureSharedRoot = Join-Path $fixtureLocalRoot "dependencies\fetchcontent"
    $candidate = Join-Path $fixtureLocalRoot "bld\missing-shared-mirror"
    $candidateDependencyRoot = Join-Path $candidate "_deps"
    $candidateDependency = Join-Path $candidateDependencyRoot "enet-src"
    New-Item -ItemType Directory -Path $fixtureScripts,$fixtureSharedRoot,$candidateDependencyRoot -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $repoRoot "CMakeLists.txt") -Destination (Join-Path $fixtureRepository "CMakeLists.txt")
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot "henka_script_common.ps1") -Destination (Join-Path $fixtureScripts "henka_script_common.ps1")
    $fixtureManager = Join-Path $fixtureScripts "manage_generated_artifacts_windows.ps1"
    Copy-Item -LiteralPath $manager -Destination $fixtureManager

    $gitPath = Get-HenkaGitPath
    & $gitPath -C $fixtureRepository init --quiet
    if ($LASTEXITCODE -ne 0) { throw "Could not initialize the isolated cleanup-manager regression repository." }
    $ownedTestRepositories.Add([System.IO.Path]::GetFullPath($fixtureRepository))
    & $gitPath -C $fixtureRepository config user.name "Henka lifecycle regression"
    if ($LASTEXITCODE -ne 0) { throw "Could not configure the isolated regression repository identity." }
    & $gitPath -C $fixtureRepository config user.email "henka-lifecycle-regression@example.invalid"
    if ($LASTEXITCODE -ne 0) { throw "Could not configure the isolated regression repository identity." }
    & $gitPath -C $fixtureRepository add -- CMakeLists.txt
    if ($LASTEXITCODE -ne 0) { throw "Could not stage the isolated regression CMake source." }
    & $gitPath -C $fixtureRepository commit --quiet -m "fixture: pinned CMake source"
    if ($LASTEXITCODE -ne 0) { throw "Could not commit the isolated regression CMake source." }
    $sourceSha = ([string](& $gitPath -C $fixtureRepository rev-parse HEAD)).Trim()
    if ($LASTEXITCODE -ne 0 -or $sourceSha -notmatch "^[0-9a-f]{40}$") {
        throw "Could not identify the isolated regression CMake source commit."
    }

    & $gitPath clone --quiet --local --no-hardlinks $DependencySource $candidateDependency
    if ($LASTEXITCODE -ne 0) { throw "Could not clone the pinned ENet source into the missing-mirror regression candidate." }
    $ownedTestRepositories.Add([System.IO.Path]::GetFullPath($candidateDependency))
    & $gitPath -C $candidateDependency remote set-url origin $PinnedRepository
    if ($LASTEXITCODE -ne 0) { throw "Could not set the pinned origin for the missing-mirror regression candidate." }
    $dependencyValidation = Test-HenkaPinnedFetchContentSource `
        -RepositoryRoot $fixtureRepository `
        -SourceRoot $candidateDependency `
        -Marker "CMakeLists.txt" `
        -PinnedCommit $PinnedRevision `
        -PinnedRepository $PinnedRepository
    if (-not $dependencyValidation.Available) {
        throw "The missing-mirror regression candidate does not contain the exact clean ENet pin: $($dependencyValidation.RejectionReason)"
    }
    $cache = @(
        "CMAKE_HOME_DIRECTORY:INTERNAL=$($fixtureRepository.Replace('\', '/'))",
        "FETCHCONTENT_FULLY_DISCONNECTED:BOOL=OFF"
    ) -join "`n"
    Set-Content -LiteralPath (Join-Path $candidate "CMakeCache.txt") -Value $cache -Encoding ASCII
    Write-TestMarker -Path $candidate -RetentionClass "REBUILDABLE" -Active $false -CleanupEligible $true `
        -CleanupCondition "source inputs are preserved and no validation process is using this build root" `
        -Purpose "CMake build output" -SourceSha $sourceSha
    return [pscustomobject]@{ Candidate = $candidate; ManagerScript = $fixtureManager }
}

try {
    New-Item -ItemType Directory -Path $testRoot -Force | Out-Null
    $eligible = Join-Path $testRoot "eligible"
    $active = Join-Path $testRoot "active"
    $unmarked = Join-Path $testRoot "unmarked"
    $legacyBuild = Join-Path $testRoot "legacy-rebuildable"
    $unknownCondition = Join-Path $testRoot "unknown-cleanup-condition"
    $commonMarkerRoot = Join-Path $testRoot "common-marker"
    $finalizedPass = Join-Path $testRoot "finalized-pass"
    $finalizedFailure = Join-Path $testRoot "finalized-failure"
    $reviewPending = Join-Path $testRoot "review-pending"
    $legacyActive = Join-Path $testRoot "legacy-active-marker"
    New-Item -ItemType Directory -Path $eligible,$active,$unmarked,$legacyBuild,$unknownCondition,$outside,$finalizedPass,$finalizedFailure,$reviewPending,$legacyActive -Force | Out-Null
    New-Item -ItemType Directory -Path $commonMarkerRoot -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $eligible "evidence.txt") -Value "eligible"
    Set-Content -LiteralPath (Join-Path $active "evidence.txt") -Value "active"
    Set-Content -LiteralPath (Join-Path $unmarked "evidence.txt") -Value "unmarked"
    Set-Content -LiteralPath (Join-Path $legacyBuild "evidence.txt") -Value "legacy but rebuildable"
    Set-Content -LiteralPath (Join-Path $unknownCondition "evidence.txt") -Value "must remain"
    Set-Content -LiteralPath (Join-Path $outside "evidence.txt") -Value "outside"
    $commonMarkerPath = Write-HenkaGeneratedRootMarker `
        -RepoRoot $repoRoot `
        -Path $commonMarkerRoot `
        -Purpose "common marker contract regression" `
        -RetentionClass "CACHE" `
        -Active $false `
        -CleanupEligible $false `
        -CleanupCondition "retained_for_test" `
        -Configuration "Debug"
    if (-not (Test-Path -LiteralPath $commonMarkerPath -PathType Leaf)) {
        throw "The common generated-root marker helper did not write its marker."
    }
    $activeEligibleRejected = $false
    try {
        Write-HenkaGeneratedRootMarker -RepoRoot $repoRoot -Path $commonMarkerRoot `
            -Purpose "invalid active cleanup eligibility regression" -RetentionClass "SCRATCH" `
            -Active $true -CleanupEligible $true -CleanupCondition "proof_consumed" -Configuration "Debug" | Out-Null
    }
    catch {
        $activeEligibleRejected = $_.Exception.Message -match "active generated root cannot be cleanup-eligible"
    }
    if (-not $activeEligibleRejected) {
        throw "The shared marker writer accepted an active root as cleanup-eligible."
    }

    $finalizedPassMarker = Write-HenkaGeneratedRootMarker `
        -RepoRoot $repoRoot `
        -Path $finalizedPass `
        -Purpose "generated-root terminal lifecycle regression" `
        -RetentionClass "SCRATCH" `
        -Active $true `
        -CleanupEligible $false `
        -CleanupCondition "validation_in_progress" `
        -Configuration "Debug"
    $passMarkerBefore = Get-Content -LiteralPath $finalizedPassMarker -Raw | ConvertFrom-Json
    $passMarkerHash = (Get-FileHash -LiteralPath $finalizedPassMarker -Algorithm SHA256).Hash
    foreach ($confirmationCase in @("missing", "explicit-false")) {
        $completionArgs = @{ RepoRoot = $repoRoot; Path = $finalizedPass; Outcome = "PASSED" }
        if ($confirmationCase -eq "explicit-false") {
            $completionArgs.OwningProcessTerminated = $false
        }
        $prematureCompletionRejected = $false
        try {
            Complete-HenkaGeneratedRootMarker @completionArgs | Out-Null
        }
        catch {
            $prematureCompletionRejected = $_.Exception.Message -match "owning process termination confirmation"
        }
        if (-not $prematureCompletionRejected -or
            (Get-FileHash -LiteralPath $finalizedPassMarker -Algorithm SHA256).Hash -cne $passMarkerHash) {
            throw "Generated-root lifecycle completion failed to reject '$confirmationCase' confirmation without changing the marker."
        }
    }
    Write-Output "[pass] Missing and explicitly false process-termination confirmations fail closed without prompting or changing the marker."
    $null = Complete-HenkaGeneratedRootMarker `
        -RepoRoot $repoRoot `
        -Path $finalizedPass `
        -Outcome "PASSED" `
        -OwningProcessTerminated
    $passMarkerAfter = Get-Content -LiteralPath $finalizedPassMarker -Raw | ConvertFrom-Json
    if ([bool]$passMarkerAfter.active -or
        -not [bool]$passMarkerAfter.cleanup_eligible -or
        [string]$passMarkerAfter.retention_class -cne "PROOF_CONSUMED" -or
        [string]$passMarkerAfter.cleanup_condition -cne "proof_consumed" -or
        [string]$passMarkerAfter.lifecycle_outcome -cne "passed" -or
        [string]$passMarkerAfter.source_sha -cne [string]$passMarkerBefore.source_sha -or
        [string]$passMarkerAfter.created_utc -cne [string]$passMarkerBefore.created_utc -or
        [string]::IsNullOrWhiteSpace([string]$passMarkerAfter.completed_utc)) {
        throw "Successful generated-root completion did not preserve provenance and publish the terminal cleanup state."
    }

    Set-Content -LiteralPath (Join-Path $finalizedFailure "failure-evidence.txt") -Value "retain until classified"
    $finalizedFailureMarker = Write-HenkaGeneratedRootMarker `
        -RepoRoot $repoRoot `
        -Path $finalizedFailure `
        -Purpose "generated-root failed-evidence lifecycle regression" `
        -RetentionClass "SCRATCH" `
        -Active $true `
        -CleanupEligible $false `
        -CleanupCondition "validation_in_progress" `
        -Configuration "Debug"
    $null = Complete-HenkaGeneratedRootMarker `
        -RepoRoot $repoRoot `
        -Path $finalizedFailure `
        -Outcome "FAILED" `
        -OwningProcessTerminated
    $failureMarkerAfter = Get-Content -LiteralPath $finalizedFailureMarker -Raw | ConvertFrom-Json
    if ([bool]$failureMarkerAfter.active -or
        [bool]$failureMarkerAfter.cleanup_eligible -or
        [string]$failureMarkerAfter.retention_class -cne "SCRATCH" -or
        [string]$failureMarkerAfter.cleanup_condition -cne "failed_validation_evidence_preserved" -or
        [string]$failureMarkerAfter.lifecycle_outcome -cne "failed" -or
        (Get-Content -LiteralPath (Join-Path $finalizedFailure "failure-evidence.txt") -Raw).Trim() -cne "retain until classified") {
        throw "Failed generated-root completion did not preserve the failure evidence in a protected terminal state."
    }

    $runScopedContainer = Join-Path $testRoot "run-scoped-container"
    $failedRun = Join-Path $runScopedContainer "runtime-failed"
    $passedRun = Join-Path $runScopedContainer "runtime-passed"
    $null = New-HenkaLocalDirectory -RepositoryRoot $repoRoot -Path $runScopedContainer
    $null = New-HenkaLocalDirectory -RepositoryRoot $repoRoot -Path $failedRun
    $null = New-HenkaLocalDirectory -RepositoryRoot $repoRoot -Path $passedRun
    Set-Content -LiteralPath (Join-Path $failedRun "failure-evidence.txt") -Value "preserve this run"
    $containerMarkerPath = Write-HenkaGeneratedRootMarker `
        -RepoRoot $repoRoot -Path $runScopedContainer `
        -Purpose "run-scoped lifecycle container regression" -RetentionClass "SCRATCH" `
        -Active $false -CleanupEligible $false `
        -CleanupCondition "run_scoped_children_own_lifecycle" -Configuration "Debug"
    $failedRunMarkerPath = Write-HenkaGeneratedRootMarker `
        -RepoRoot $repoRoot -Path $failedRun `
        -Purpose "failed sibling run regression" -RetentionClass "SCRATCH" `
        -Active $true -CleanupEligible $false -CleanupCondition "validation_in_progress" `
        -Configuration "Debug"
    $passedRunMarkerPath = Write-HenkaGeneratedRootMarker `
        -RepoRoot $repoRoot -Path $passedRun `
        -Purpose "successful sibling run regression" -RetentionClass "SCRATCH" `
        -Active $true -CleanupEligible $false -CleanupCondition "validation_in_progress" `
        -Configuration "Debug"
    $null = Complete-HenkaGeneratedRootMarker -RepoRoot $repoRoot -Path $failedRun `
        -Outcome "FAILED" -OwningProcessTerminated
    $null = Complete-HenkaGeneratedRootMarker -RepoRoot $repoRoot -Path $passedRun `
        -Outcome "PASSED" -OwningProcessTerminated
    $containerState = Get-Content -LiteralPath $containerMarkerPath -Raw | ConvertFrom-Json
    $failedRunState = Get-Content -LiteralPath $failedRunMarkerPath -Raw | ConvertFrom-Json
    $passedRunState = Get-Content -LiteralPath $passedRunMarkerPath -Raw | ConvertFrom-Json
    if ([bool]$containerState.active -or [bool]$containerState.cleanup_eligible -or
        [string]$containerState.cleanup_condition -cne "run_scoped_children_own_lifecycle" -or
        [bool]$failedRunState.cleanup_eligible -or
        [string]$failedRunState.cleanup_condition -cne "failed_validation_evidence_preserved" -or
        -not [bool]$passedRunState.cleanup_eligible -or
        [string]$passedRunState.lifecycle_outcome -cne "passed") {
        throw "A successful run did not remain isolated from a failed sibling's lifecycle state."
    }
    Assert-ManagerFailure -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $runScopedContainer) -ExpectedText "not cleanup-eligible"
    Assert-ManagerFailure -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $failedRun) -ExpectedText "not cleanup-eligible"
    $passedRunCleanup = Invoke-Manager -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $passedRun)
    if ($passedRunCleanup.ExitCode -ne 0 -or
        (Test-Path -LiteralPath $passedRun) -or
        -not (Test-Path -LiteralPath $failedRun -PathType Container) -or
        (Get-Content -LiteralPath (Join-Path $failedRun "failure-evidence.txt") -Raw).Trim() -cne "preserve this run") {
        throw "Cleaning a successful run removed or damaged the failed sibling's retained evidence. Output: $($passedRunCleanup.Output)"
    }

    $runScopedWorkflows = @(
        "test_editor_native_authoring_windows.ps1",
        "author_showcase_assets_windows.ps1",
        "test_visible_native_modeling_windows.ps1"
    )
    foreach ($workflowName in $runScopedWorkflows) {
        $workflowPath = Join-Path $PSScriptRoot $workflowName
        $workflowSource = Get-Content -LiteralPath $workflowPath -Raw
        $sharedContainerPattern = '(?s)Write-HenkaGeneratedRootMarker.*?-Path \$outputRoot(?:(?!Write-HenkaGeneratedRootMarker).)*?-Active \$false(?:(?!Write-HenkaGeneratedRootMarker).)*?-CleanupEligible \$false(?:(?!Write-HenkaGeneratedRootMarker).)*?-CleanupCondition "run_scoped_children_own_lifecycle"'
        $runMarkerPattern = '(?s)Write-HenkaGeneratedRootMarker.*?-Path \$runtimeDirectory(?:(?!Write-HenkaGeneratedRootMarker).)*?-Active \$true(?:(?!Write-HenkaGeneratedRootMarker).)*?-CleanupEligible \$false(?:(?!Write-HenkaGeneratedRootMarker).)*?-CleanupCondition "validation_in_progress"'
        if (-not [regex]::IsMatch($workflowSource, $sharedContainerPattern) -or
            -not [regex]::IsMatch($workflowSource, $runMarkerPattern) -or
            -not [regex]::IsMatch($workflowSource, '(?s)Complete-HenkaGeneratedRootMarker.*?-Path \$runtimeDirectory') -or
            [regex]::IsMatch($workflowSource, '(?s)Complete-HenkaGeneratedRootMarker.*?-Path \$outputRoot')) {
            throw "Validation caller '$workflowName' does not keep shared output protected and finalize only its run-scoped runtime directory."
        }
    }
    Write-Output "[pass] Shared validation containers remain protected; completed sibling runs retain independent cleanup lifecycles."

    $reviewPendingMarker = Write-HenkaGeneratedRootMarker `
        -RepoRoot $repoRoot -Path $reviewPending `
        -Purpose "visual evidence awaiting classification regression" `
        -RetentionClass "SCRATCH" -Active $true -CleanupEligible $false `
        -CleanupCondition "validation_in_progress" -Configuration "Debug"
    $null = Complete-HenkaGeneratedRootMarker -RepoRoot $repoRoot -Path $reviewPending `
        -Outcome "REVIEW_PENDING" -OwningProcessTerminated
    $reviewPendingState = Get-Content -LiteralPath $reviewPendingMarker -Raw | ConvertFrom-Json
    if ([bool]$reviewPendingState.active -or [bool]$reviewPendingState.cleanup_eligible -or
        [string]$reviewPendingState.retention_class -cne "SCRATCH" -or
        [string]$reviewPendingState.cleanup_condition -cne "visual_classification_pending" -or
        [string]$reviewPendingState.lifecycle_outcome -cne "review_pending") {
        throw "Visual evidence awaiting review was incorrectly made disposable."
    }

    Write-TestMarker -Path $eligible -RetentionClass "PROOF_CONSUMED" -Active $false -CleanupEligible $true
    Write-TestMarker -Path $active -RetentionClass "ACTIVE_CANDIDATE" -Active $true -CleanupEligible $false
    Write-TestMarker -Path $legacyBuild -RetentionClass "REBUILDABLE" -Active $false -CleanupEligible $true `
        -CleanupCondition "source inputs are preserved and no validation process is using this build root"
    Write-TestMarker -Path $unknownCondition -RetentionClass "REBUILDABLE" -Active $false -CleanupEligible $true `
        -CleanupCondition "old directory; assume it can be deleted"

    Write-TestMarker -Path $legacyActive -RetentionClass "SCRATCH" -Active $true -CleanupEligible $true `
        -CleanupCondition "the owning authoring validation is terminal and any required output has been classified" `
        -Purpose "editor native authoring test output"
    Assert-ManagerFailure -Arguments @("-Mode", "DryRun", "-CandidatePath", $legacyActive) -ExpectedText "marked active"
    Assert-ManagerFailure -Arguments @("-Mode", "DryRun", "-ConfirmTerminalLifecycle", "-CandidatePath", $legacyActive) -ExpectedText "requires -ConfirmNoActiveProcess"
    Assert-ManagerFailure -Arguments @("-Mode", "DryRun", "-ConfirmNoActiveProcess", "-CandidatePath", $legacyActive) -ExpectedText "marked active"
    $legacyActivePlan = Invoke-Manager -Arguments @(
        "-Mode", "DryRun", "-ConfirmNoActiveProcess", "-ConfirmTerminalLifecycle", "-CandidatePath", $legacyActive
    )
    if ($legacyActivePlan.ExitCode -ne 0 -or $legacyActivePlan.Output -notmatch "stale_active_marker=True") {
        throw "The explicit legacy terminal-state plan did not identify its stale active marker. Output: $($legacyActivePlan.Output)"
    }
    $legacyActiveCleanup = Invoke-Manager -Arguments @(
        "-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-ConfirmTerminalLifecycle", "-CandidatePath", $legacyActive
    )
    if ($legacyActiveCleanup.ExitCode -ne 0 -or (Test-Path -LiteralPath $legacyActive)) {
        throw "The explicitly confirmed exact legacy test output was not retired. Output: $($legacyActiveCleanup.Output)"
    }

    if ($SkipFetchContentCleanupRegressions) {
        Write-Output "[skip] FetchContent cleanup contracts require the pinned dependency mirrors used by the configured build."
    }
    else {
    $enetPins = Get-HenkaCMakeDependencyPins -RepositoryRoot $repoRoot -Providers @("ENET")
    $enetPin = [string]$enetPins.ENET
    if ($enetPin -notmatch "^[0-9a-f]{40}$") {
        throw "The lifecycle regression could not read Henka's pinned ENet revision."
    }
    $fetchContentPins = Get-HenkaCMakeFetchContentPins -PinSourceRoot $repoRoot
    $missingMirrorDependencyResolution = Resolve-HenkaBuildDependencyRoot `
        -RepositoryRoot $repoRoot -BuildRoot $buildRoot -Providers @("ENET")
    if ($null -eq $missingMirrorDependencyResolution) {
        throw "The canonical Henka dependency resolver found no exact pinned ENet source for the missing-mirror regression."
    }
    $missingMirrorDependencyRoot = switch ([string]$missingMirrorDependencyResolution.Mode) {
        "build-local" { [string]$missingMirrorDependencyResolution.Root; break }
        "shared" { Get-HenkaCMakeSharedDependencyRoot -RepositoryRoot $repoRoot; break }
        default { "" }
    }
    if ([string]::IsNullOrWhiteSpace($missingMirrorDependencyRoot)) {
        throw "The ENet dependency resolver returned unsupported mode '$($missingMirrorDependencyResolution.Mode)'."
    }
    $missingMirrorEnetSource = Join-Path $missingMirrorDependencyRoot "enet-src"
    if (-not (Test-Path -LiteralPath $missingMirrorEnetSource -PathType Container)) {
        throw "The resolved pinned ENet source is unavailable: $missingMirrorEnetSource"
    }
    $missingSharedMirror = New-MissingSharedMirrorCleanupFixture `
        -PinnedRevision $enetPin `
        -PinnedRepository ([string]$fetchContentPins["ENET"].Repository) `
        -DependencySource $missingMirrorEnetSource
    Assert-ManagerFailure -ManagerScript $missingSharedMirror.ManagerScript -Arguments @(
        "-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $missingSharedMirror.Candidate
    ) -ExpectedText "Canonical shared pinned dependency is missing for provider ENET"
    $fetchContentCleanup = New-CMakeFetchContentCleanupCandidate -Name "cmfc-good" -PinnedRevision $enetPin
    $fetchContentDryRun = Invoke-Manager -Arguments @("-Mode", "DryRun", "-CandidatePath", $fetchContentCleanup.Candidate)
    if ($fetchContentDryRun.ExitCode -ne 0 -or
        $fetchContentDryRun.Output -notmatch "git_metadata_entries=1" -or
        $fetchContentDryRun.Output -notmatch "bytes=") {
        throw "A CMake build with an exact clean dependency mirror was not accepted for cleanup. Output: $($fetchContentDryRun.Output)"
    }
    if (-not (Test-Path -LiteralPath $fetchContentCleanup.Candidate -PathType Container)) {
        throw "CMake dependency cleanup dry-run altered its candidate."
    }
    $fetchContentCleanupResult = Invoke-Manager -Arguments @(
        "-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $fetchContentCleanup.Candidate
    )
    if ($fetchContentCleanupResult.ExitCode -ne 0 -or (Test-Path -LiteralPath $fetchContentCleanup.Candidate)) {
        throw "A safe CMake build dependency clone was not retired by exact cleanup. Output: $($fetchContentCleanupResult.Output)"
    }
    $sharedDependencyRoot = Get-HenkaCMakeSharedDependencyRoot -RepositoryRoot $repoRoot
    $fetchContentDefinitions = Get-HenkaCMakeFetchContentDefinitions
    $sharedEnetSource = Join-Path $sharedDependencyRoot ([string]$fetchContentDefinitions["ENET"].RelativePath)
    $sharedEnetValidation = Test-HenkaPinnedFetchContentSource `
        -RepositoryRoot $repoRoot `
        -SourceRoot $sharedEnetSource `
        -Marker "CMakeLists.txt" `
        -PinnedCommit $enetPin `
        -PinnedRepository ([string]$fetchContentPins["ENET"].Repository)
    if (-not $sharedEnetValidation.Available) {
        throw "CMake build cleanup removed or damaged the canonical shared dependency source at ${sharedEnetSource}: $($sharedEnetValidation.RejectionReason)"
    }

    $wrongOriginFetchContent = New-CMakeFetchContentCleanupCandidate -Name "cmfc-wrong-origin" `
        -PinnedRevision $enetPin -WrongOrigin
    Assert-ManagerFailure -Arguments @(
        "-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $wrongOriginFetchContent.Candidate
    ) -ExpectedText "origin does not match its pinned source declaration"

    $dirtyFetchContent = New-CMakeFetchContentCleanupCandidate -Name "cmfc-dirty" -PinnedRevision $enetPin -DirtyDependency
    Assert-ManagerFailure -Arguments @(
        "-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $dirtyFetchContent.Candidate
    ) -ExpectedText "dependency checkout is not a clean pinned source"

    $mismatchedFetchContent = New-CMakeFetchContentCleanupCandidate -Name "cmfc-mismatch" `
        -PinnedRevision $enetPin -MismatchedDependency
    Assert-ManagerFailure -Arguments @(
        "-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $mismatchedFetchContent.Candidate
    ) -ExpectedText "dependency checkout is not a clean pinned source"

    $unexpectedFetchContent = New-CMakeFetchContentCleanupCandidate -Name "cmfc-stray" `
        -PinnedRevision $enetPin -UnexpectedGitPath
    Assert-ManagerFailure -Arguments @(
        "-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $unexpectedFetchContent.Candidate
    ) -ExpectedText "Git metadata is outside a recognized CMake FetchContent source"
    }

    if ($SkipVisualCaptureRuntimeCleanupRegression) {
        Write-Output "[skip] Visual capture cleanup negative control requires a built Debug Sandbox3D and assets."
    }
    else {
        if (-not (Test-Path -LiteralPath $captureExecutable -PathType Leaf) -or
            -not (Test-Path -LiteralPath (Join-Path (Split-Path -Parent $captureExecutable) "assets") -PathType Container)) {
            throw "The capture-runtime cleanup regression requires the built Debug Sandbox3D and its assets."
        }
        $captureBefore = @(Get-VisualCaptureRuntimePaths)
        $captureErrorActionPreference = $ErrorActionPreference
        try {
            # This subprocess is expected to fail its deliberate FULL_SHOWCASE
            # precondition. Keep the nonzero result inspectable on hosted Windows
            # PowerShell instead of promoting it to a terminating native-command
            # exception before the assertions below can run.
            $ErrorActionPreference = "Continue"
            $captureOutput = @(& powershell.exe -NoProfile -NonInteractive -File $captureScript `
                -ExecutablePath $captureExecutable `
                -EvidenceProfile "FULL_SHOWCASE" `
                -OutputDirectory $testRoot 2>&1)
            $captureExitCode = $LASTEXITCODE
        }
        finally {
            $ErrorActionPreference = $captureErrorActionPreference
        }
        $captureAfter = @(Get-VisualCaptureRuntimePaths)
        $captureProbeNewPaths = @($captureAfter | Where-Object { $captureBefore -notcontains $_ })
        $captureOutputText = (($captureOutput | ForEach-Object { [string]$_ }) -join "`n")
        if ($captureExitCode -eq 0 -or
            $captureOutputText -notmatch "FULL_SHOWCASE evidence requires" -or
            $captureProbeNewPaths.Count -ne 0) {
            throw "Visual capture runtime cleanup regression failed. Exit=$captureExitCode; NewPaths=$($captureProbeNewPaths -join ', '); Output=$captureOutputText"
        }
        Write-Output "[pass] Visual capture cleanup negative control rejected invalid evidence without creating a runtime root."
    }

    $dryRun = Invoke-Manager -Arguments @("-Mode", "DryRun", "-CandidatePath", $eligible)
    if ($dryRun.ExitCode -ne 0 -or $dryRun.Output -notmatch "cleanup_eligible=True" -or $dryRun.Output -notmatch "bytes=") {
        throw "Eligible generated artifact was not accepted by dry-run. Output: $($dryRun.Output)"
    }
    if (-not (Test-Path -LiteralPath $eligible -PathType Container)) {
        throw "Dry-run altered the eligible generated artifact."
    }
    $legacyDryRun = Invoke-Manager -Arguments @("-Mode", "DryRun", "-CandidatePath", $legacyBuild)
    if ($legacyDryRun.ExitCode -ne 0 -or $legacyDryRun.Output -notmatch "cleanup_eligible=True") {
        throw "The recognized legacy rebuildable marker was not accepted. Output: $($legacyDryRun.Output)"
    }
    $report = Invoke-Manager -Arguments @("-Mode", "Report", "-RootPath", $testRoot)
    if ($report.ExitCode -ne 0 -or $report.Output -notmatch "class=CACHE" -or $report.Output -notmatch "class=UNMARKED") {
        throw "The lifecycle report did not expose marked and unmarked roots. Output: $($report.Output)"
    }

    Assert-ManagerFailure -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $active) -ExpectedText "active"
    Assert-ManagerFailure -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $unmarked) -ExpectedText "unmarked"
    Assert-ManagerFailure -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $commonMarkerRoot) -ExpectedText "retention class 'CACHE' is not cleanup-eligible"
    Assert-ManagerFailure -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $unknownCondition) -ExpectedText "not an approved retirement condition"
    Assert-ManagerFailure -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $outside) -ExpectedText "canonical local or cleanup-only legacy generated roots"
    Assert-ManagerFailure -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", (Join-Path $localRoot "bld")) -ExpectedText "approved generated root itself"

    $cleanup = Invoke-Manager -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $eligible)
    if ($cleanup.ExitCode -ne 0 -or (Test-Path -LiteralPath $eligible)) {
        throw "Eligible generated artifact was not removed by exact cleanup. Output: $($cleanup.Output)"
    }
    $legacyCleanup = Invoke-Manager -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $legacyBuild)
    if ($legacyCleanup.ExitCode -ne 0 -or (Test-Path -LiteralPath $legacyBuild)) {
        throw "Recognized legacy rebuildable output was not retired by exact cleanup. Output: $($legacyCleanup.Output)"
    }

    $passDryRun = Invoke-Manager -Arguments @("-Mode", "DryRun", "-CandidatePath", $finalizedPass)
    if ($passDryRun.ExitCode -ne 0 -or $passDryRun.Output -notmatch "cleanup_eligible=True") {
        throw "A completed successful generated root was not eligible for exact cleanup. Output: $($passDryRun.Output)"
    }
    $passCleanup = Invoke-Manager -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $finalizedPass)
    if ($passCleanup.ExitCode -ne 0 -or (Test-Path -LiteralPath $finalizedPass)) {
        throw "A completed successful generated root was not retired by exact cleanup. Output: $($passCleanup.Output)"
    }
    Assert-ManagerFailure -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $finalizedFailure) -ExpectedText "not cleanup-eligible"

    $null = New-HenkaLocalDirectory -RepositoryRoot $repoRoot -Path $legacyTestTemporaryRoot
    $null = New-HenkaLocalDirectory -RepositoryRoot $repoRoot -Path $legacyTestCandidate
    Set-Content -LiteralPath (Join-Path $legacyTestCandidate "owned-fixture.txt") -Value "legacy cleanup root regression"
    $null = Write-HenkaGeneratedRootMarker `
        -RepoRoot $repoRoot `
        -Path $legacyTestCandidate `
        -Purpose "legacy test temporary root cleanup regression" `
        -RetentionClass "SCRATCH" `
        -Active $true `
        -CleanupEligible $false `
        -CleanupCondition "validation_in_progress" `
        -Configuration "Debug"
    $null = Complete-HenkaGeneratedRootMarker `
        -RepoRoot $repoRoot `
        -Path $legacyTestCandidate `
        -Outcome "PASSED" `
        -OwningProcessTerminated
    $legacyTemporaryDryRun = Invoke-Manager -Arguments @("-Mode", "DryRun", "-CandidatePath", $legacyTestCandidate)
    if ($legacyTemporaryDryRun.ExitCode -ne 0 -or $legacyTemporaryDryRun.Output -notmatch "cleanup_eligible=True") {
        throw "A marked child under the legacy _local/test_tmp root was not accepted. Output: $($legacyTemporaryDryRun.Output)"
    }
    $legacyTemporaryCleanup = Invoke-Manager -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $legacyTestCandidate)
    if ($legacyTemporaryCleanup.ExitCode -ne 0 -or
        (Test-Path -LiteralPath $legacyTestCandidate) -or
        -not (Test-Path -LiteralPath $legacyTestTemporaryRoot -PathType Container)) {
        throw "Exact legacy test_tmp child cleanup failed or removed its protected parent. Output: $($legacyTemporaryCleanup.Output)"
    }

    if (-not (Test-Path -LiteralPath $active -PathType Container) -or
        -not (Test-Path -LiteralPath $unmarked -PathType Container) -or
        -not (Test-Path -LiteralPath $unknownCondition -PathType Container) -or
        -not (Test-Path -LiteralPath $outside -PathType Container)) {
        throw "Cleanup removed a protected, unmarked, or outside artifact."
    }

    $junctionTarget = Join-Path $testRoot "junction-target"
    New-Item -ItemType Directory -Path $junctionTarget -Force | Out-Null
    $junctionCreated = $false
    try {
        New-Item -ItemType Junction -Path $junction -Target $junctionTarget -ErrorAction Stop | Out-Null
        $junctionCreated = $true
    }
    catch {
        Write-Host "[skip] Reparse-point creation is unavailable in this environment; path rejection remains covered by the manager's safe-path contract."
    }
    if ($junctionCreated) {
        Write-TestMarker -Path $junctionTarget -RetentionClass "PROOF_CONSUMED" -Active $false -CleanupEligible $true
        Assert-ManagerFailure -Arguments @("-Mode", "Cleanup", "-ConfirmNoActiveProcess", "-CandidatePath", $junction) -ExpectedText "reparse"
    }

}
finally {
    $previousErrorActionPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = "Continue"
        if (Test-Path -LiteralPath $junction) {
            $junctionItem = Get-Item -LiteralPath $junction -Force -ErrorAction SilentlyContinue
            if ($null -ne $junctionItem -and
                ($junctionItem.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0) {
                [System.IO.Directory]::Delete($junction, $false)
            }
        }
        foreach ($capturePath in @($captureProbeNewPaths)) {
            if (Test-Path -LiteralPath $capturePath -PathType Container) {
                $captureItem = Get-Item -LiteralPath $capturePath -Force -ErrorAction SilentlyContinue
                if ($null -ne $captureItem -and
                    ($captureItem.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -eq 0) {
                    [System.IO.Directory]::Delete($capturePath, $true)
                }
            }
        }
        try {
            if (Test-Path -LiteralPath $testRoot) {
                $testRootItem = Get-Item -LiteralPath $testRoot -Force
                $testRootDescendants = @(Get-ChildItem -LiteralPath $testRoot -Force -Recurse -ErrorAction Stop)
                $ownedTestGitMetadata = @($ownedTestRepositories | ForEach-Object { Join-Path $_ ".git" })
                $unsafeTestRootDescendant = @($testRootDescendants | Where-Object {
                    ($_.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0 -or
                    $_.Name -eq ".gitworktree" -or
                    ($_.Name -eq ".git" -and $ownedTestGitMetadata -notcontains $_.FullName)
                })
                if (($testRootItem.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0 -or
                    $unsafeTestRootDescendant.Count -ne 0) {
                    throw "Generated lifecycle test root contains a reparse point or repository descendant."
                }
                foreach ($ownedFile in @($testRootDescendants | Where-Object { -not $_.PSIsContainer })) {
                    if (($ownedFile.Attributes -band [System.IO.FileAttributes]::ReadOnly) -ne 0) {
                        [System.IO.File]::SetAttributes(
                            $ownedFile.FullName,
                            $ownedFile.Attributes -band (-bnot [System.IO.FileAttributes]::ReadOnly)
                        )
                    }
                }
                [System.IO.Directory]::Delete($testRoot, $true)
            }
        }
        catch {
            $cleanupFailures.Add("test root $testRoot : $($_.Exception.Message)")
        }
        try {
            if (Test-Path -LiteralPath $outside) {
                $outsideFullPath = [System.IO.Path]::GetFullPath($outside)
                $localRootFullPath = [System.IO.Path]::GetFullPath($localRoot).TrimEnd("\")
                $localRootPrefix = $localRootFullPath + [System.IO.Path]::DirectorySeparatorChar
                if (-not $outsideFullPath.StartsWith($localRootPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
                    throw "Negative-control cleanup path is outside the exact local-root child boundary."
                }
                $outsideItem = Get-Item -LiteralPath $outsideFullPath -Force
                $outsideDescendants = @(Get-ChildItem -LiteralPath $outsideFullPath -Force -Recurse -ErrorAction Stop)
                $unsafeOutsideDescendant = @($outsideDescendants | Where-Object {
                    ($_.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0 -or
                    $_.Name -eq ".git" -or $_.Name -eq ".gitworktree"
                })
                if (($outsideItem.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0 -or
                    $unsafeOutsideDescendant.Count -ne 0) {
                    throw "Negative-control cleanup target contains a reparse point or repository descendant."
                }
                [System.IO.Directory]::Delete($outsideFullPath, $true)
            }
        }
        catch {
            $cleanupFailures.Add("negative-control output $outside : $($_.Exception.Message)")
        }
        if (Test-Path -LiteralPath $legacyTestCandidate -PathType Container) {
            $legacyCandidateItem = Get-Item -LiteralPath $legacyTestCandidate -Force
            $legacyCandidateDescendants = @(Get-ChildItem -LiteralPath $legacyTestCandidate -Force -Recurse -ErrorAction Stop)
            $legacyUnsafeDescendant = @($legacyCandidateDescendants | Where-Object {
                ($_.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0 -or
                $_.Name -eq ".git" -or $_.Name -eq ".gitworktree"
            })
            if (($legacyCandidateItem.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -eq 0 -and
                $legacyUnsafeDescendant.Count -eq 0) {
                [System.IO.Directory]::Delete($legacyTestCandidate, $true)
            }
            else {
                Write-Warning "Preserved legacy lifecycle test output because its descendant boundary changed: $legacyTestCandidate"
            }
        }
    }
    finally {
        $ErrorActionPreference = $previousErrorActionPreference
    }
}

if ($cleanupFailures.Count -gt 0) {
    throw "Generated artifact lifecycle regression cleanup failed: $($cleanupFailures -join '; ')"
}
Write-Output "Generated artifact lifecycle regression tests passed."

# Expected negative-control subprocesses leave a non-zero LASTEXITCODE in the
# hosting PowerShell session.  The regression itself is green only after its
# scoped cleanup has completed, so make that result explicit to CI callers.
exit 0
