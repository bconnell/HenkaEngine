param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug",

    [string]$DependencyRoot = "",

    [string]$TestFilter = "",

    [string]$BuildTarget = "",

    [string]$BuildRoot = "",

    [ValidateRange(30, 3600)]
    [int]$PerTestTimeoutSeconds = 300,

    [ValidateRange(60, 3600)]
    [int]$CommandTimeoutSeconds = 1200,

    [switch]$SkipBuild,

    [switch]$RequireExactPreparedBuild,

    [string]$CTestEvidenceDirectory = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")
. (Join-Path $PSScriptRoot "henka_prepared_validation.ps1")

$totalStopwatch = [System.Diagnostics.Stopwatch]::StartNew()
$configureSeconds = 0.0
$buildSeconds = 0.0
$testSeconds = 0.0
$repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$buildRoot = if ([string]::IsNullOrWhiteSpace($BuildRoot)) {
    Get-HenkaBuildRoot -RepositoryRoot $repoRoot
} else {
    Resolve-HenkaLocalPath -RepositoryRoot $repoRoot -Path $BuildRoot
}
$resolvedDependencyRoot = $DependencyRoot
$cmake = Get-HenkaCMakePath
$ctest = Get-HenkaCTestPath -CMakePath $cmake
$provenanceScript = Join-Path $PSScriptRoot "write_build_provenance.ps1"
$commandTimeoutMilliseconds = $CommandTimeoutSeconds * 1000

if ($RequireExactPreparedBuild -and (!$SkipBuild -or
    ![string]::IsNullOrWhiteSpace($TestFilter) -or ![string]::IsNullOrWhiteSpace($BuildTarget))) {
    throw "Exact prepared CI mode requires SkipBuild and the complete unfiltered test inventory."
}
if (![string]::IsNullOrWhiteSpace($CTestEvidenceDirectory)) {
    if (!$RequireExactPreparedBuild -or !(Test-Path -LiteralPath $CTestEvidenceDirectory -PathType Container)) {
        throw "CTest evidence requires an existing directory and exact prepared CI mode."
    }
    $CTestEvidenceDirectory = (Resolve-Path -LiteralPath $CTestEvidenceDirectory).Path
    if (@(Get-ChildItem -LiteralPath $CTestEvidenceDirectory -Filter 'ctest-output.log.tmp*').Count -ne 0) {
        throw "CTest evidence destination already contains partial output."
    }
    foreach ($name in 'ctest-output.log','LastTest.log','LastTest.log.tmp','LastTestsFailed.log','CTestCostData.txt','CTestCheckpoint.txt') {
        if (Test-Path -LiteralPath (Join-Path $CTestEvidenceDirectory $name)) {
            throw "CTest evidence destination already contains $name."
        }
    }
}
if ($SkipBuild) {
    $prepared = $null
    if ($RequireExactPreparedBuild) {
        $prepared = Get-HenkaPreparedValidationSnapshot -RepoRoot $repoRoot -BuildRoot $buildRoot -Configuration $Configuration
        Write-Host "Prepared exact CI inventory: $($prepared.TestCount) registered tests."
    }
    Assert-HenkaCTestFilterMatchesRegisteredTests `
        -BuildRoot $buildRoot `
        -TestFilter $TestFilter `
        -Configuration $Configuration
    $ctestArguments = @(
    "--test-dir", $buildRoot,
    "--output-on-failure",
    "--timeout", [string]$PerTestTimeoutSeconds,
    "-C", $Configuration)
    if (-not [string]::IsNullOrWhiteSpace($TestFilter)) {
        $ctestArguments += @("-R", $TestFilter)
    }
    if ($RequireExactPreparedBuild) { $ctestArguments += "--no-tests=error" }
    Write-Host "Build: skipped; executing tests against the already-proven candidate outputs"
    Write-Host "ctest: $ctest"
    if (![string]::IsNullOrWhiteSpace($CTestEvidenceDirectory)) {
        $ctestArguments += @('--output-log', (Join-Path $CTestEvidenceDirectory 'ctest-output.log'))
    }
    $ctestStartedUtc = [DateTime]::UtcNow
    $ctestSucceeded = $false
    try {
        Invoke-HenkaNative `
            -FilePath $ctest `
            -Arguments $ctestArguments `
            -WorkingDirectory $repoRoot `
            -Label "Run Henka Engine tests without rebuild" `
            -TimeoutMilliseconds $commandTimeoutMilliseconds
        $ctestSucceeded = $true
    } finally {
        if (![string]::IsNullOrWhiteSpace($CTestEvidenceDirectory)) {
            try {
                $retained = @(Copy-HenkaCTestAttemptEvidence -BuildRoot $buildRoot `
                    -EvidenceDirectory $CTestEvidenceDirectory -StartedUtc $ctestStartedUtc)
                # CTest itself may leave its atomic --output-log temporary
                # directly in the evidence directory; the upload includes it.
                $partialOutput = @(Get-ChildItem -LiteralPath $CTestEvidenceDirectory -Filter 'ctest-output.log.tmp*' -File |
                    ForEach-Object { $_.Name })
                Write-Host "CTest attempt evidence: $((@($retained) + $partialOutput) -join ', ')"
                if ($ctestSucceeded -and ('LastTest.log' -notin $retained -or
                    !(Test-Path -LiteralPath (Join-Path $CTestEvidenceDirectory 'ctest-output.log') -PathType Leaf))) {
                    throw "Successful CTest attempt is missing required logs."
                }
            } catch {
                if ($ctestSucceeded) { throw }
                # Do not replace the original failed-test/timeout exception.
                Write-Warning "Could not preserve all CTest evidence: $($_.Exception.Message)"
            }
        }
    }
    if ($RequireExactPreparedBuild) {
        $after = Get-HenkaPreparedValidationSnapshot -RepoRoot $repoRoot -BuildRoot $buildRoot -Configuration $Configuration
        if ($after.Identity -cne $prepared.Identity) {
            throw "Prepared source, executable or complete CTest inventory changed during validation."
        }
        $lastLog = Join-Path $buildRoot 'Testing\Temporary\LastTest.log'
        if (Test-Path -LiteralPath $lastLog -PathType Leaf) {
            Select-String -LiteralPath $lastLog -Pattern '^HENKA_MODEL_SAMPLE [a-z0-9_=. ]+$' |
                ForEach-Object { Write-Host $_.Line }
        }
        # Re-record current runtime DLL inventory for subsequent packaging,
        # retaining the original exact source/executable attestation.
        $artifact = Get-HenkaBuildArtifact -BuildRoot $buildRoot -Configuration $Configuration
        $buildStateLock = Enter-HenkaBuildStateLock
        try {
            Invoke-HenkaNative -FilePath "powershell.exe" -Arguments @(
                "-NoProfile","-File",$provenanceScript,"-RepoRoot",$repoRoot,
                "-BuildRoot",$buildRoot,"-Configuration",$Configuration,
                "-ExecutablePath",$artifact.Path,"-CMakePath",$cmake) `
                -WorkingDirectory $repoRoot -Label "Record validated build provenance" -TimeoutMilliseconds $commandTimeoutMilliseconds
        } finally { Exit-HenkaBuildStateLock -Lock $buildStateLock }
        Write-Host "Prepared exact CI inventory and source unchanged after all tests."
    }
    exit 0
}

$dependencySelection = Resolve-HenkaBuildDependencyRoot `
    -RepositoryRoot $repoRoot `
    -BuildRoot $buildRoot `
    -DependencyRoot $DependencyRoot
$resolvedDependencyRoot = $dependencySelection.Root

# Reject invalid dependency storage before creating or marking the build root.
$null = New-HenkaLocalDirectory -RepositoryRoot $repoRoot -Path $buildRoot
$null = Write-HenkaGeneratedRootMarker `
    -RepoRoot $repoRoot `
    -Path $buildRoot `
    -Purpose "CTest build and runtime output" `
    -RetentionClass "REBUILDABLE" `
    -Active $false `
    -CleanupEligible $true `
    -CleanupCondition "rebuildable" `
    -Configuration "multi-configuration"

$fetchContent = Get-HenkaCMakeFetchContentArguments `
    -DependencyRoot $resolvedDependencyRoot `
    -NoSharedDependencyCache:($dependencySelection.Mode -eq "explicit") `
    -Providers @("SDL3", "KTXSOFTWARE", "ENET", "LUA", "MINIAUDIO", "STB") `
    -PinnedRevisions (Get-HenkaCMakeDependencyPins -RepositoryRoot $repoRoot)
$configureArguments = @(
    "-S", $repoRoot,
    "-B", $buildRoot,
    "-DCMAKE_VS_GLOBALS=TrackFileAccess=true") + @($fetchContent.Arguments)
$validationPlan = Resolve-HenkaValidationPlan `
    -BuildRoot $buildRoot `
    -Configuration $Configuration `
    -TestFilter $TestFilter `
    -BuildTarget $BuildTarget
$configurationReady = Test-HenkaCMakeConfigurationReady `
    -BuildRoot $buildRoot `
    -RepositoryRoot $repoRoot `
    -ConfigureArguments $configureArguments
if ($configurationReady -and
    -not [string]::IsNullOrWhiteSpace($TestFilter) -and
    $validationPlan.Resolution -eq "aggregate-or-unresolved") {
    $registeredCount = @(Get-HenkaCTestCommandRecords `
        -BuildRoot $buildRoot `
        -Configuration $Configuration `
        -TestFilter $TestFilter).Count
    if ($registeredCount -eq 0) {
        $configurationReady = $false
        Write-Host "Configure: required to refresh missing CTest metadata for the requested filter."
    }
}
Write-HenkaCMakeFetchContentStatus -Resolution $fetchContent

Write-Host "cmake: $cmake"
Write-Host "ctest: $ctest"
Write-Host "repo: $repoRoot"
Write-Host "dependency selection: $($dependencySelection.Mode) ($($dependencySelection.AvailableProviders) pinned provider(s))"
$dependencyDescription = if ([string]::IsNullOrWhiteSpace($resolvedDependencyRoot)) {
    "<none; shared source cache checked, FetchContent fallback for missing pins>"
} else {
    $resolvedDependencyRoot
}
Write-Host "build-local dependency root: $dependencyDescription"
Write-Host "validation plan: $($validationPlan.Resolution)"
if (-not [string]::IsNullOrWhiteSpace($validationPlan.BuildTarget)) {
    Write-Host "validation target: $($validationPlan.BuildTarget)"
}
Write-Host "validation artifact: $($validationPlan.Artifact.Path)"

$buildStateLock = Enter-HenkaBuildStateLock
try {
    if ($configurationReady) {
        Write-Host "Configure: skipped; matching CMake cache is reusable."
    } else {
        $configureStopwatch = [System.Diagnostics.Stopwatch]::StartNew()
        Invoke-HenkaNative `
            -FilePath $cmake `
            -Arguments $configureArguments `
            -WorkingDirectory $repoRoot `
            -Label "Configure Henka Engine for tests" `
            -TimeoutMilliseconds $commandTimeoutMilliseconds
        $configureStopwatch.Stop()
        $configureSeconds = $configureStopwatch.Elapsed.TotalSeconds
        $validationPlan = Resolve-HenkaValidationPlan `
            -BuildRoot $buildRoot `
            -Configuration $Configuration `
            -TestFilter $TestFilter `
            -BuildTarget $BuildTarget
    }

    Assert-HenkaCTestFilterMatchesRegisteredTests `
        -BuildRoot $buildRoot `
        -TestFilter $TestFilter `
        -Configuration $Configuration

    $buildArguments = @("--build", $buildRoot, "--config", $Configuration)
    if (-not [string]::IsNullOrWhiteSpace($validationPlan.BuildTarget)) {
        $buildArguments += @("--target", $validationPlan.BuildTarget)
    }
    # Use the hosted runner's available processors for independent build
    # targets. Leave explicit build settings and sequential CTest intact.
    if ($env:GITHUB_ACTIONS -eq 'true' -and $env:RUNNER_ENVIRONMENT -eq 'github-hosted' -and
        $Configuration -eq 'Release' -and !$env:CMAKE_BUILD_PARALLEL_LEVEL) {
        $buildArguments += @('--parallel', [string][Environment]::ProcessorCount)
    }
    $buildStopwatch = [System.Diagnostics.Stopwatch]::StartNew()
    Invoke-HenkaNative `
        -FilePath $cmake `
        -Arguments $buildArguments `
        -WorkingDirectory $repoRoot `
        -Label "Build Henka Engine tests" `
        -TimeoutMilliseconds $commandTimeoutMilliseconds
    $buildStopwatch.Stop()
    $buildSeconds = $buildStopwatch.Elapsed.TotalSeconds

    $softwareOpenGLRoot = [string]$env:HENKA_CI_SOFTWARE_OPENGL_ROOT
    if (-not [string]::IsNullOrWhiteSpace($softwareOpenGLRoot)) {
        $softwareOpenGLInstaller = Join-Path $PSScriptRoot "install_windows_software_opengl.ps1"
        $softwareOpenGLTargets = @(
            (Join-Path $buildRoot "tests\$Configuration")
        )
        $sandboxDirectory = Join-Path $buildRoot "examples\sandbox3d\$Configuration"
        if (Test-Path -LiteralPath $sandboxDirectory -PathType Container) {
            $softwareOpenGLTargets += $sandboxDirectory
        }
        foreach ($targetDirectory in $softwareOpenGLTargets) {
            Invoke-HenkaNative `
                -FilePath "powershell.exe" `
                -Arguments @(
                    "-NoProfile",
                    "-File", $softwareOpenGLInstaller,
                    "-SourceDirectory", $softwareOpenGLRoot,
                    "-TargetDirectory", $targetDirectory) `
                -WorkingDirectory $repoRoot `
                -Label "Install CI-only OpenGL runtime for $Configuration tests and Sandbox3D" `
                -TimeoutMilliseconds $commandTimeoutMilliseconds
        }
    }

} finally {
    Exit-HenkaBuildStateLock -Lock $buildStateLock
}

$ctestArguments = @(
    "--test-dir", $buildRoot,
    "--output-on-failure",
    "--timeout", [string]$PerTestTimeoutSeconds,
    "-C", $Configuration)
Assert-HenkaCTestFilterMatchesRegisteredTests `
    -BuildRoot $buildRoot `
    -TestFilter $TestFilter `
    -Configuration $Configuration
if (-not [string]::IsNullOrWhiteSpace($TestFilter)) {
    $ctestArguments += @("-R", $TestFilter)
}

$testStopwatch = [System.Diagnostics.Stopwatch]::StartNew()
Invoke-HenkaNative `
    -FilePath $ctest `
    -Arguments $ctestArguments `
    -WorkingDirectory $repoRoot `
    -Label "Run Henka Engine tests" `
    -TimeoutMilliseconds $commandTimeoutMilliseconds
$testStopwatch.Stop()
if ($env:GITHUB_ACTIONS -eq 'true') {
    $lastLog = Join-Path $buildRoot 'Testing\Temporary\LastTest.log'
    if (Test-Path -LiteralPath $lastLog -PathType Leaf) {
        Select-String -LiteralPath $lastLog -Pattern '^HENKA_MODEL_SAMPLE [a-z0-9_=. ]+$' |
            ForEach-Object { Write-Host $_.Line }
    }
}
$testSeconds = $testStopwatch.Elapsed.TotalSeconds

$totalStopwatch.Stop()
Write-Host ("VALIDATION_TIMING_SECONDS configure={0:N3} build={1:N3} test={2:N3} total={3:N3}" -f `
    $configureSeconds, $buildSeconds, $testSeconds, $totalStopwatch.Elapsed.TotalSeconds)

$buildStateLock = Enter-HenkaBuildStateLock
try {
    $executablePath = $validationPlan.Artifact.Path
    Invoke-HenkaNative `
        -FilePath "powershell.exe" `
        -Arguments @(
            "-NoProfile",
            "-File", $provenanceScript,
            "-RepoRoot", $repoRoot,
            "-BuildRoot", $buildRoot,
            "-Configuration", $Configuration,
            "-ExecutablePath", $executablePath,
            "-CMakePath", $cmake) `
        -WorkingDirectory $repoRoot `
        -Label "Record build provenance" `
        -TimeoutMilliseconds $commandTimeoutMilliseconds
} finally {
    Exit-HenkaBuildStateLock -Lock $buildStateLock
}
