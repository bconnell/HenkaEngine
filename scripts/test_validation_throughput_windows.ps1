param()

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$fixture = New-HenkaTemporaryDirectory -RepositoryRoot $repoRoot -Purpose "validation-throughput"
$buildRoot = Join-Path $fixture "build"
$testsRoot = Join-Path $buildRoot "tests"
$debugTestsRoot = Join-Path $testsRoot "Debug"
$cachePath = Join-Path $buildRoot "CMakeCache.txt"

function Assert-Condition {
    param(
        [Parameter(Mandatory = $true)][bool]$Condition,
        [Parameter(Mandatory = $true)][string]$Message
    )

    if (-not $Condition) {
        throw $Message
    }
}

try {
    & (Join-Path $PSScriptRoot "test_ctest_progress.ps1")

    $nameOnlyCTestJson = '{"kind":"ctestInfo","tests":[{"name":"henka_tests","config":"Debug"}]}'
    $nameOnlyRecords = @(ConvertFrom-HenkaCTestJsonListing -JsonText $nameOnlyCTestJson)
    Assert-Condition ($nameOnlyRecords.Count -eq 1 -and
            $nameOnlyRecords[0].Name -eq "henka_tests" -and
            [string]::IsNullOrWhiteSpace([string]$nameOnlyRecords[0].Command)) `
        "A valid CTest listing with an omitted optional command was not preserved as a name-only record."
    $missingCommandResolution = Get-HenkaCTestCommandResolution `
        -Command ([string]$nameOnlyRecords[0].Command) `
        -Configuration Debug
    Assert-Condition ($missingCommandResolution -eq "aggregate-or-unresolved") `
        "A name-only CTest record did not select the safe aggregate-build fallback."

    $fixtureHenkaTestExecutable = Join-Path $buildRoot "tests\Debug\henka_tests.exe"
    $commandCTestJson = ConvertTo-Json -Compress -Depth 5 -InputObject @{
        kind = "ctestInfo"
        tests = @(@{
            name = "henka_tests"
            command = @($fixtureHenkaTestExecutable.Replace('\', '/'))
        })
    }
    $commandRecords = @(ConvertFrom-HenkaCTestJsonListing -JsonText $commandCTestJson)
    $expectedCommand = $fixtureHenkaTestExecutable.Replace('\', '/')
    Assert-Condition ($commandRecords.Count -eq 1 -and
            $commandRecords[0].Command -eq $expectedCommand) `
        "A CTest listing with an executable command did not retain its command."

    $missingNameRejected = $false
    try {
        ConvertFrom-HenkaCTestJsonListing `
            -JsonText '{"kind":"ctestInfo","tests":[{"command":["C:/build/tests/Debug/henka_tests.exe"]}]}'
    }
    catch {
        $missingNameRejected = $_.Exception.Message -match 'without a test name'
    }
    Assert-Condition $missingNameRejected `
        "A CTest record without its required test name was accepted."

    [System.IO.Directory]::CreateDirectory($debugTestsRoot) | Out-Null
    $henkaTestExecutable = Join-Path $debugTestsRoot "henka_tests.exe"
    $audioTestExecutable = Join-Path $debugTestsRoot "henka_audio_tests.exe"
    [System.IO.File]::WriteAllBytes($henkaTestExecutable, [byte[]]@())
    [System.IO.File]::WriteAllBytes($audioTestExecutable, [byte[]]@())
    $henkaTestExecutableCMake = $henkaTestExecutable.Replace('\', '/')
    $audioTestExecutableCMake = $audioTestExecutable.Replace('\', '/')
    [System.IO.File]::WriteAllText(
        (Join-Path $buildRoot "CTestTestfile.cmake"),
        'subdirs("tests")' + [Environment]::NewLine,
        [System.Text.UTF8Encoding]::new($false))
    $ctestFile = Join-Path $testsRoot "CTestTestfile.cmake"
    $ctestText = @(
        ('add_test([=[henka_tests]=] "' + $henkaTestExecutableCMake + '")'),
        ('add_test([=[henka_audio_tests]=] "' + $audioTestExecutableCMake + '")'),
        'add_test([=[henka_fullscreen_presentation_mapping_tests]=] "powershell.exe" "-NoProfile")'
    ) -join [Environment]::NewLine
    [System.IO.File]::WriteAllText(
        $ctestFile,
        $ctestText + [Environment]::NewLine,
        [System.Text.UTF8Encoding]::new($false))

    $emptyFilterAccepted = $false
    try {
        Assert-HenkaCTestFilterMatchesRegisteredTests `
            -BuildRoot $buildRoot `
            -TestFilter "" `
            -Configuration Debug
        $emptyFilterAccepted = $true
    }
    catch {
        $emptyFilterAccepted = $false
    }
    Assert-Condition $emptyFilterAccepted `
        "An empty test filter should preserve the full-suite selection without failing parameter binding."

    Assert-HenkaCTestFilterMatchesRegisteredTests `
        -BuildRoot $buildRoot `
        -TestFilter '^henka_tests$' `
        -Configuration Debug
    $unmatchedFilterRejected = $false
    try {
        Assert-HenkaCTestFilterMatchesRegisteredTests `
            -BuildRoot $buildRoot `
            -TestFilter '^henka_missing_tests$' `
            -Configuration Debug
    }
    catch {
        $unmatchedFilterRejected = $_.Exception.Message -match 'matched no registered CTest tests'
    }
    Assert-Condition $unmatchedFilterRejected `
        "A test filter that matches no registered CTest test was not rejected."
    $invalidPlanRejected = $false
    try {
        Resolve-HenkaValidationPlan `
            -BuildRoot $buildRoot `
            -Configuration Debug `
            -TestFilter '(?=henka)henka_tests'
    }
    catch {
        $invalidPlanRejected = $_.Exception.Message -match 'CTest|matched no registered CTest tests'
    }
    Assert-Condition $invalidPlanRejected `
        "Validation-plan resolution accepted a CTest-invalid filter because .NET accepts it."
    $invalidCtestRegexRejected = $false
    try {
        Assert-HenkaCTestFilterMatchesRegisteredTests `
            -BuildRoot $buildRoot `
            -TestFilter '(?=henka)henka_tests' `
            -Configuration Debug
    }
    catch {
        $invalidCtestRegexRejected =
            $_.Exception.Message -match 'CTest|matched no registered CTest tests'
    }
    Assert-Condition $invalidCtestRegexRejected `
        "A .NET-valid but CTest-invalid lookahead expression was accepted as a successful selection."
    $wrapperRejectedUnmatchedFilter = $false
    try {
        & (Join-Path $repoRoot "scripts\test_windows.ps1") `
            -Configuration Debug `
            -TestFilter '^henka_no_such_registered_test$' `
            -SkipBuild
    }
    catch {
        $wrapperRejectedUnmatchedFilter =
            $_.Exception.Message -match 'matched no registered CTest tests'
    }
    Assert-Condition $wrapperRejectedUnmatchedFilter `
        "The Windows test wrapper accepted an unmatched CTest filter as a successful empty run."

    $plan = Resolve-HenkaValidationPlan `
        -BuildRoot $buildRoot `
        -Configuration Debug `
        -TestFilter '^henka_tests$'
    Assert-Condition ($plan.BuildTarget -eq "henka_tests") `
        "An exact executable CTest selection did not resolve to henka_tests."
    $expectedArtifactPath = [System.IO.Path]::GetFullPath($henkaTestExecutable)
    $resolvedArtifactPath = [System.IO.Path]::GetFullPath([string]$plan.Artifact.Path)
    Assert-Condition ($resolvedArtifactPath.Equals($expectedArtifactPath, [System.StringComparison]::OrdinalIgnoreCase) -and
        $resolvedArtifactPath.StartsWith($buildRoot.TrimEnd("\") + [System.IO.Path]::DirectorySeparatorChar,
            [System.StringComparison]::OrdinalIgnoreCase)) `
        "The resolved Debug artifact did not match the selected executable inside its fixture build root."

    $ambiguousPlan = Resolve-HenkaValidationPlan `
        -BuildRoot $buildRoot `
        -Configuration Debug `
        -TestFilter '^henka_(tests|audio_tests)$'
    Assert-Condition ([string]::IsNullOrWhiteSpace($ambiguousPlan.BuildTarget)) `
        "An ambiguous CTest selection was incorrectly narrowed to one target."

    $scriptPlan = Resolve-HenkaValidationPlan `
        -BuildRoot $buildRoot `
        -Configuration Debug `
        -TestFilter '^henka_fullscreen_presentation_mapping_tests$'
    Assert-Condition ([string]::IsNullOrWhiteSpace($scriptPlan.BuildTarget)) `
        "A PowerShell CTest command was incorrectly treated as a CMake target."

    $dependencySelection = Resolve-HenkaBuildDependencyRoot `
        -RepositoryRoot $repoRoot `
        -BuildRoot $buildRoot
    $fetchContent = Get-HenkaCMakeFetchContentArguments `
        -DependencyRoot $dependencySelection.Root `
        -PinnedRevisions (Get-HenkaCMakeDependencyPins -RepositoryRoot $repoRoot)
    $configureArguments = @("-DCMAKE_VS_GLOBALS=TrackFileAccess=true") +
        @($fetchContent.Arguments)
    $cacheLines = @("CMAKE_HOME_DIRECTORY:INTERNAL=$repoRoot")
    foreach ($argument in @($configureArguments)) {
        if ($argument -match '^-D(?<name>[^=]+)=(?<value>.*)$') {
            $cacheLines += ("$($Matches.name):PATH=$($Matches.value)")
        }
    }
    [System.IO.File]::WriteAllText(
        $cachePath,
        ($cacheLines -join [Environment]::NewLine) + [Environment]::NewLine,
        [System.Text.UTF8Encoding]::new($false))
    Assert-Condition (Test-HenkaCMakeConfigurationReady `
            -BuildRoot $buildRoot `
            -RepositoryRoot $repoRoot `
            -ConfigureArguments $configureArguments) `
        "A matching CMake cache was not recognized as reusable."

    $cacheLines[1] = $cacheLines[1] + "-changed"
    [System.IO.File]::WriteAllText(
        $cachePath,
        ($cacheLines -join [Environment]::NewLine) + [Environment]::NewLine,
        [System.Text.UTF8Encoding]::new($false))
    Assert-Condition (-not (Test-HenkaCMakeConfigurationReady `
            -BuildRoot $buildRoot `
            -RepositoryRoot $repoRoot `
            -ConfigureArguments $configureArguments)) `
        "A changed dependency source was incorrectly treated as reusable."

    Write-Host "[pass] Validation throughput resolver and CMake-state regression passed."
}
finally {
    if (Test-Path -LiteralPath $fixture -PathType Container) {
        [System.IO.Directory]::Delete($fixture, $true)
    }
}
