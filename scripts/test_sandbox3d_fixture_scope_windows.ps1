param(
    [string]$RepositoryRoot = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($RepositoryRoot)) {
    $RepositoryRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
} else {
    $RepositoryRoot = [System.IO.Path]::GetFullPath($RepositoryRoot)
}

$sandboxCMakePath = Join-Path $RepositoryRoot "examples\sandbox3d\CMakeLists.txt"
$packageScriptPath = Join-Path $RepositoryRoot "scripts\package_sandbox3d_windows.ps1"
$packageValidationPath = Join-Path $RepositoryRoot "scripts\check_packaged_sandbox3d_windows.ps1"
$generatorScriptPath = Join-Path $RepositoryRoot "scripts\generate_residency_fixtures_windows.ps1"
$genericModelingScriptPath = Join-Path $RepositoryRoot "scripts\test_visible_native_modeling_windows.ps1"
$windowsCiWorkflowPath = Join-Path $RepositoryRoot ".github\workflows\windows-ci.yml"

foreach ($path in @($sandboxCMakePath, $packageScriptPath, $packageValidationPath, $generatorScriptPath, $genericModelingScriptPath, $windowsCiWorkflowPath)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Fixture-scope contract input is missing: $path"
    }
}

$sandboxLines = Get-Content -LiteralPath $sandboxCMakePath
$sandboxText = $sandboxLines -join "`n"
$packageText = Get-Content -LiteralPath $packageScriptPath -Raw
$packageValidationText = Get-Content -LiteralPath $packageValidationPath -Raw
$genericModelingText = Get-Content -LiteralPath $genericModelingScriptPath -Raw
$windowsCiWorkflowText = Get-Content -LiteralPath $windowsCiWorkflowPath -Raw

function Test-UsesExactArgument {
    param(
        [Parameter(Mandatory = $true)][string]$ScriptText,
        [Parameter(Mandatory = $true)][string]$Argument
    )

    $argumentLists = [System.Text.RegularExpressions.Regex]::Matches(
        $ScriptText,
        '(?is)-Arguments\s+@\((?<arguments>[^)]*)\)')
    foreach ($argumentList in $argumentLists) {
        $arguments = $argumentList.Groups['arguments'].Value
        if ($arguments.Contains("'" + $Argument + "'") -or
            $arguments.Contains('"' + $Argument + '"')) {
            return $true
        }
    }
    return $false
}

function Test-UsesPrimitiveGalleryArgument {
    param([Parameter(Mandatory = $true)][string]$ScriptText)
    return Test-UsesExactArgument -ScriptText $ScriptText -Argument "--primitive-gallery"
}

# Keep the validator independent of PowerShell string-literal quote style and
# prove it rejects a neighboring, non-matching switch as well.
$galleryArgumentCases = @(
    [pscustomobject]@{ Text = "-Arguments @('--primitive-gallery')"; Expected = $true },
    [pscustomobject]@{ Text = '-Arguments @("--primitive-gallery")'; Expected = $true },
    [pscustomobject]@{ Text = "-Arguments @('--other', '--primitive-gallery')"; Expected = $true },
    [pscustomobject]@{ Text = "-Arguments @('--primitive-gallery-extra')"; Expected = $false },
    [pscustomobject]@{ Text = "-Arguments @('--other')"; Expected = $false }
)
foreach ($case in $galleryArgumentCases) {
    if ((Test-UsesPrimitiveGalleryArgument -ScriptText $case.Text) -ne $case.Expected) {
        throw "Primitive-gallery argument parser regression for: $($case.Text)"
    }
}

$insideNormalPostBuild = $false
$normalPostBuildLines = New-Object System.Collections.Generic.List[string]
foreach ($line in $sandboxLines) {
    if ($line -match 'add_custom_command\s*\(\s*TARGET\s+henka_sandbox3d\s+POST_BUILD') {
        $insideNormalPostBuild = $true
        $normalPostBuildLines.Clear()
        $normalPostBuildLines.Add([string]$line)
        continue
    }
    if ($insideNormalPostBuild) {
        $normalPostBuildLines.Add([string]$line)
        if ($line.Trim() -eq ')') {
            $normalPostBuildText = $normalPostBuildLines -join "`n"
            if ($normalPostBuildText -match '(?i)residency' -and
                $normalPostBuildText -notmatch '(?i)remove_directory') {
                throw "Normal Sandbox3D POST_BUILD commands must not generate residency stress fixtures."
            }
            $insideNormalPostBuild = $false
        }
    }
}

if ($insideNormalPostBuild) {
    throw "The normal Sandbox3D POST_BUILD command is not structurally closed."
}
if ($sandboxText -notmatch '(?s)add_custom_target\(\s*henka_sandbox3d_residency_fixtures') {
    throw "The residency fixture generation target is not explicit and opt-in."
}
if ($sandboxText -notmatch '(?s)remove_directory\s+\$<TARGET_FILE_DIR:henka_sandbox3d>/assets/textures/residency') {
    throw "Normal Sandbox3D builds must remove stale opt-in residency output."
}
if ($sandboxText -notmatch 'generate_residency_fixtures_windows\.ps1') {
    throw "The opt-in residency target does not use the bounded fixture generator."
}
if ($packageText -match '"henka_sandbox3d_residency_fixtures"') {
    throw "Packaging must not rebuild the validated executable through the residency custom target."
}
if ($packageText -notmatch 'generate_residency_fixtures_windows\.ps1') {
    throw "Packaging must generate opt-in residency fixtures directly after executable validation."
}
if ($packageText -match '(?is)"-ExecutionPolicy"\s*,\s*"Bypass"') {
    throw "Packaging must honor the configured PowerShell execution policy for its local residency generator."
}
if ($packageText -match '(?s)\$residencyFixtureSource\s+-Destination.*?-Recurse') {
    throw "Packaging must copy only the bounded named residency fixtures, not the whole output directory."
}
if (-not (Test-UsesPrimitiveGalleryArgument -ScriptText $genericModelingText)) {
    throw "The visible native modeling workflow must explicitly identify its bounded primitive-gallery fixture."
}
if ($packageValidationText -notmatch 'DEFAULT_SCENE_READY ground=1 ground_editable=1 camera=1 showcase_assets=0 diagnostic_entities=0 scene_content=product_native') {
    throw "The packaged normal-startup validator must retain the clean product-native default-scene assertion."
}
$materialStressArguments = 'Arguments = @("--material-stress")'
$materialStressHandoff = '-Arguments $stressCase.Arguments'
if (-not $packageValidationText.Contains($materialStressArguments) -or
    -not $packageValidationText.Contains($materialStressHandoff)) {
    throw "The packaged non-interactive validator must declare the material stress case and execute stress-case arguments through the shared capture loop."
}
$materialStressPattern = 'Pattern = "Material stress: typed-overrides=all-supported invalid-edit=retained entity-commit=valid refresh=valid reset=valid\."'
if (-not $packageValidationText.Contains($materialStressPattern)) {
    throw "The packaged material stress gate must verify the complete material-instance success marker."
}
# The real runtime profile actions independently continue after a sibling
# fails, but only once the exact package and renderer admissions succeeded.
# A failed step still fails the job; no continue-on-error is permitted.
$runtimeAdmission = 'if: ${{ !cancelled() && steps.runtime_contract.outcome == ''success'' && steps.runtime_renderer.outcome == ''success'' }}'
function Test-RequiredPackagedProfiles([string]$Workflow) {
    $blocks = [regex]::Split($Workflow, '(?m)^      - name: ')
    $smoke = @($blocks | Where-Object { $_ -match '^Verify packaged native smoke\r?\n' })
    $stress = @($blocks | Where-Object { $_ -match '^Verify packaged native presentation stress\r?\n' })
    $startup = @($blocks | Where-Object { $_ -match '^Verify packaged product-startup Add Cube and Game Authoring\r?\n' })
    $lifecycle = @($blocks | Where-Object { $_ -match '^Check independent runtime generated output lifecycle\r?\n' })
    if ($smoke.Count -ne 1 -or $stress.Count -ne 1 -or $startup.Count -ne 1 -or $lifecycle.Count -ne 1) { return $false }
    foreach ($block in @($smoke[0],$stress[0],$lifecycle[0])) {
        if ($block -match '(?m)^        continue-on-error:' -or
            $block -notmatch ('(?m)^        ' + [regex]::Escape($runtimeAdmission) + '\r?$')) { return $false }
    }
    $contract = @($blocks | Where-Object { $_ -match '^Check independent runtime package contract\r?\n' })
    $renderer = @($blocks | Where-Object { $_ -match '^Prepare pinned software OpenGL for runtime profiles\r?\n' })
    if ($contract.Count -ne 1 -or $renderer.Count -ne 1 -or
        $contract[0] -notmatch '(?m)^        id: runtime_contract\r?$' -or
        $renderer[0] -notmatch '(?m)^        id: runtime_renderer\r?$' -or
        $contract[0] -match '(?m)^        (if|continue-on-error):' -or
        $renderer[0] -match '(?m)^        (if|continue-on-error):' -or
        $lifecycle[0] -notmatch '(?m)^        run: \.\\scripts\\check_generated_output_lifecycle_windows\.ps1\r?$') { return $false }
    if ($startup[0] -notmatch '(?m)^        timeout-minutes: 12\r?$' -or
        $startup[0] -match '(?m)^        (if|continue-on-error):') { return $false }
    return $smoke[0] -match '(?m)^        timeout-minutes: 24\r?$' -and
        $stress[0] -match '(?m)^        timeout-minutes: 15\r?$' -and
        $smoke[0] -match '(?m)^        run: \.\\scripts\\check_packaged_sandbox3d_windows\.ps1 -NonInteractive -RuntimeSmokeOnly\r?$' -and
        $stress[0] -match '(?m)^        run: \.\\scripts\\check_packaged_sandbox3d_windows\.ps1 -NonInteractive -RuntimeStressOnly\r?$' -and
        $startup[0] -match '(?m)^        run: \.\\scripts\\check_packaged_sandbox3d_windows\.ps1 -ProductStartupPrimitiveOnly\r?$'
}
if (-not (Test-RequiredPackagedProfiles $windowsCiWorkflowText) -or
    (Test-RequiredPackagedProfiles ($windowsCiWorkflowText.Replace('-ProductStartupPrimitiveOnly','-NonInteractive -ProductStartupPrimitiveOnly'))) -or
    (Test-RequiredPackagedProfiles ($windowsCiWorkflowText.Replace('Verify packaged native smoke','Skipped runtime smoke'))) -or
    (Test-RequiredPackagedProfiles ($windowsCiWorkflowText.Replace('-NonInteractive -RuntimeStressOnly','-NonInteractive -RuntimeSmokeOnly'))) -or
    (Test-RequiredPackagedProfiles ($windowsCiWorkflowText.Replace($runtimeAdmission,'if: false'))) -or
    (Test-RequiredPackagedProfiles ($windowsCiWorkflowText.Replace('id: runtime_contract','id: wrong_contract'))) -or
    (Test-RequiredPackagedProfiles ($windowsCiWorkflowText.Replace('Check independent runtime generated output lifecycle','Skipped runtime lifecycle'))) -or
    (Test-RequiredPackagedProfiles ($windowsCiWorkflowText.Replace('        timeout-minutes: 24','        continue-on-error: true'))) -or
    (Test-RequiredPackagedProfiles ($windowsCiWorkflowText.Replace('        timeout-minutes: 15','        timeout-minutes: 12')))) {
    throw "Hosted Windows must run independent exact smoke/stress profiles and actual clean-startup editor interaction."
}
# Exercise the real script dispatch before any package, filesystem or UI work.
foreach ($profile in @('TerrainStartupOnly','ProductStartupPrimitiveOnly','ScaleGizmoOnly')) {
    $options = @{ NonInteractive = $true }
    $options[$profile] = $true
    try {
        & $packageValidationPath @options
        throw "An incompatible packaged profile was silently accepted."
    } catch {
        if ($_.Exception.Message -ne "Packaged UI interaction profiles cannot run NonInteractive.") { throw }
    }
}
foreach ($case in @(
    @{ Args = @{ RuntimeSmokeOnly = $true }; Expected = 'Runtime smoke/stress profiles require NonInteractive without ContractOnly.' },
    @{ Args = @{ RuntimeStressOnly = $true }; Expected = 'Runtime smoke/stress profiles require NonInteractive without ContractOnly.' },
    @{ Args = @{ NonInteractive = $true; ContractOnly = $true; RuntimeSmokeOnly = $true }; Expected = 'Runtime smoke/stress profiles require NonInteractive without ContractOnly.' },
    @{ Args = @{ NonInteractive = $true; RuntimeSmokeOnly = $true; RuntimeStressOnly = $true }; Expected = 'Choose one packaged runtime smoke/stress profile.' }
)) {
    $options = $case.Args
    try {
        & $packageValidationPath @options
        throw "An incompatible runtime profile was silently accepted."
    } catch { if ($_.Exception.Message -ne $case.Expected) { throw } }
}
# Verify the actual runtime dispatch AST and exact native argument inventory,
# not a fabricated test-count summary. The two predicates preserve the
# default NonInteractive execution of every original native child.
$runtimeTokens = $null
$runtimeErrors = $null
$runtimeAst = [System.Management.Automation.Language.Parser]::ParseFile(
    $packageValidationPath, [ref]$runtimeTokens, [ref]$runtimeErrors)
if ($runtimeErrors.Count) { throw "Packaged runtime parser errors: $runtimeErrors" }
$profileDefinitions = @(
    @{ Condition = '-not $RuntimeStressOnly'; Inventory = @('--smoke-test','--physics-smoke-test','--capture-physics-view','--audio-smoke-test','--prefab-smoke-test','--prefab-authoring-smoke-test','--terrain-stream-stress') },
    @{ Condition = '-not $RuntimeSmokeOnly'; Inventory = @('--residency-stress','--temporal-stress','--material-stress','--environment-stress') }
)
$profilePredicates = @()
foreach ($definition in $profileDefinitions) {
    $condition = $definition.Condition
    $matchesForProfile = @($runtimeAst.FindAll({
        param($node)
        $node -is [System.Management.Automation.Language.IfStatementAst] -and
        $node.Clauses.Count -eq 1 -and $node.Clauses[0].Item1.Extent.Text -eq $condition
    },$true))
    if ($matchesForProfile.Count -ne 1) { throw "Missing unique runtime profile dispatch $condition." }
    $block = $matchesForProfile[0].Clauses[0].Item2
    $arguments = @($block.FindAll({
        param($node)
        $node -is [System.Management.Automation.Language.StringConstantExpressionAst] -and
        $node.Value.StartsWith('--')
    },$true) | ForEach-Object { $_.Value })
    if (($arguments -join '|') -ne ($definition.Inventory -join '|')) { throw "Native profile inventory differs: $condition." }
    $profilePredicates += [scriptblock]::Create($condition)
}
foreach ($case in @(
    @{ Smoke = $false; Stress = $false; RunSmoke = $true; RunStress = $true },
    @{ Smoke = $true; Stress = $false; RunSmoke = $true; RunStress = $false },
    @{ Smoke = $false; Stress = $true; RunSmoke = $false; RunStress = $true }
)) {
    $RuntimeSmokeOnly = $case.Smoke
    $RuntimeStressOnly = $case.Stress
    if ((& $profilePredicates[0]) -ne $case.RunSmoke -or (& $profilePredicates[1]) -ne $case.RunStress) {
        throw "Runtime profile dispatch regression."
    }
}
Write-Output "[pass] Seven native smoke launches and four stress launches retained with independent admission-aware deadlines."

# Both existing editor processes have independent deadlines in CI. The
# default direct invocation must still run both; splitting cannot skip either.
$tokens = $null
$errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile(
    $genericModelingScriptPath, [ref]$tokens, [ref]$errors)
if ($errors.Count) { throw "Visible modeling script parser errors: $errors" }
$last = $ast.EndBlock.Statements[-1]
if ($last -isnot [System.Management.Automation.Language.IfStatementAst]) {
    throw "Missing modeling dispatch guard."
}
$dispatch = $last.Clauses[0].Item1.Extent.Text
$evaluate = [scriptblock]::Create($dispatch)
foreach ($case in @(
    @{ Focused = $false; Baseline = $false; Expected = $true },
    @{ Focused = $true; Baseline = $false; Expected = $false },
    @{ Focused = $false; Baseline = $true; Expected = $false }
)) {
    $FocusedModeling = $case.Focused
    $BaselineOnly = $case.Baseline
    if ((& $evaluate) -ne $case.Expected) { throw "Modeling process dispatch regression." }
}
try {
    & $genericModelingScriptPath -FocusedModeling -BaselineOnly
    throw "Conflicting modeling modes were not rejected."
} catch {
    if ($_.Exception.Message -ne "Choose either focused modeling or baseline-only mode.") { throw }
}
function Test-ModelingWorkflowSplit([string]$Workflow) {
    $blocks = [regex]::Split($Workflow, '(?m)^      - name: ')
    $baseline = @($blocks | Where-Object { $_ -match '^Verify visible native modeling baseline\r?\n' })
    $focused = @($blocks | Where-Object { $_ -match '^Verify focused native modeling workflow\r?\n' })
    if ($baseline.Count -ne 1 -or $focused.Count -ne 1) { return $false }
    foreach ($block in @($baseline[0],$focused[0])) {
        if ($block -notmatch '(?m)^        timeout-minutes: [1-9][0-9]*\r?$' -or
            $block -match '(?m)^        (if|continue-on-error):') { return $false }
    }
    return $baseline[0] -match 'test_visible_native_modeling_windows\.ps1 -OutputDirectory \$output -BaselineOnly' -and
        $focused[0] -match 'test_visible_native_modeling_windows\.ps1 -OutputDirectory \$output -FocusedModeling' -and
        $focused[0] -match "'region-quads','region-preview','viewport-inflate','projected-ink','material-overlay','rig-reload'"
}
if (-not (Test-ModelingWorkflowSplit $windowsCiWorkflowText) -or
    (Test-ModelingWorkflowSplit ($windowsCiWorkflowText.Replace('-OutputDirectory $output -FocusedModeling','-OutputDirectory $output -BaselineOnly'))) -or
    (Test-ModelingWorkflowSplit ($windowsCiWorkflowText.Replace('        timeout-minutes: 12','        continue-on-error: true')))) {
    throw "Independent required native modeling workflow regression."
}
# Keep independently executable long-haul suites out of the aggregate Debug
# job. Their own runner must build or configure the exact checked-out source,
# admit the pinned renderer and fail closed; moving a gate must not drop it.
function Test-IndependentValidationLanes([string]$Workflow) {
    $names = @('build-test-package','packaged-modeling-soak','packaged-runtime-smoke-stress','external-consumer-templates')
    $bodies = @{}
    foreach ($name in $names) {
        $pattern = '(?ms)^  ' + [regex]::Escape($name) + ':\r?\n(?<body>.*?)(?=^  [\w-]+:\r?$|\z)'
        $matchesForJob = [regex]::Matches($Workflow, $pattern)
        if ($matchesForJob.Count -ne 1) { return $false }
        $body = $matchesForJob[0].Groups['body'].Value
        if ($body -notmatch '(?m)^    runs-on: windows-2022\r?$' -or
            $body -notmatch '(?m)^    timeout-minutes: [1-9][0-9]*\r?$' -or
            $body -match '(?m)^    (if|needs|continue-on-error):' -or
            $body -notmatch 'uses: actions/checkout@de0fac2e4500dabe0009e67214ff5f5447ce83dd') { return $false }
        $bodies[$name] = $body
    }
    $main = $bodies['build-test-package']
    $model = $bodies['packaged-modeling-soak']
    $runtime = $bodies['packaged-runtime-smoke-stress']
    $external = $bodies['external-consumer-templates']
    # Keep the measured Debug suite watchdog and its enclosing step aligned.
    # The exact-prepared inventory and the overall job deadline are unchanged.
    $debugTestSteps = @([regex]::Split($main, '(?m)^      - name: ') |
        Where-Object { $_ -match '^Run tests\r?\n' })
    if ($debugTestSteps.Count -ne 1 -or
        $main -notmatch '(?m)^    timeout-minutes: 75\r?$' -or
        $debugTestSteps[0] -notmatch '(?m)^        timeout-minutes: 42\r?$' -or
        $debugTestSteps[0] -match '(?m)^        (if|continue-on-error):' -or
        $debugTestSteps[0] -notmatch '(?m)^        id: debug_ctest\r?$' -or
        $debugTestSteps[0] -notmatch '(?m)^          \.\\scripts\\test_windows\.ps1 -SkipBuild -RequireExactPreparedBuild -CommandTimeoutSeconds 2400 -CTestEvidenceDirectory \$evidence\r?$') {
        return $false
    }
    $debugEvidence = @([regex]::Split($main, '(?m)^      - name: ') |
        Where-Object { $_ -match '^Preserve Debug CTest attempt evidence\r?\n' })
    if ($debugEvidence.Count -ne 1 -or
        $debugEvidence[0] -notmatch '(?m)^        if: \(success\(\) \|\| failure\(\)\) && steps\.debug_ctest\.outputs\.root != ''''\r?$' -or
        !$debugEvidence[0].Contains('path: ${{ steps.debug_ctest.outputs.root }}/*') -or
        !$debugEvidence[0].Contains('if-no-files-found: error')) { return $false }
    $required = @(
        @{ Body = $main; Text = 'check_packaged_sandbox3d_windows.ps1 -NonInteractive -ContractOnly' },
        @{ Body = $main; Text = 'check_packaged_sandbox3d_windows.ps1 -ProductStartupPrimitiveOnly' },
        @{ Body = $main; Text = 'check_packaged_dedicated_server_windows.ps1' },
        @{ Body = $main; Text = 'test_generated_artifact_lifecycle_windows.ps1' },
        @{ Body = $model; Text = 'build_windows.ps1 -Configuration Debug -BuildTarget henka_sandbox3d -ValidationBuild' },
        @{ Body = $model; Text = 'package_sandbox3d_windows.ps1 -ResetUserData -Configuration Debug' },
        @{ Body = $model; Text = 'check_packaged_sandbox3d_windows.ps1 -NonInteractive -ContractOnly' },
        @{ Body = $model; Text = 'setup_windows_software_opengl.ps1 -TargetDirectory' },
        @{ Body = $model; Text = 'test_visible_native_modeling_windows.ps1 -OutputDirectory $output -BaselineOnly' },
        @{ Body = $model; Text = 'test_visible_native_modeling_windows.ps1 -OutputDirectory $output -FocusedModeling' },
        @{ Body = $model; Text = 'runtime-*/*.png' },
        @{ Body = $model; Text = 'runtime-*/stdout.log' },
        @{ Body = $model; Text = 'runtime-*/stderr.log' },
        @{ Body = $model; Text = 'runtime-*/automation-input.events' },
        @{ Body = $model; Text = 'test_packaged_smoke_progress_windows.ps1' },
        @{ Body = $model; Text = 'soak_packaged_sandbox3d_windows.ps1 -Iterations 10 -NoProgressTimeoutMilliseconds 90000 -HardTimeoutMilliseconds 120000' },
        @{ Body = $runtime; Text = 'build_windows.ps1 -Configuration Debug -BuildTarget henka_sandbox3d -ValidationBuild' },
        @{ Body = $runtime; Text = 'package_sandbox3d_windows.ps1 -ResetUserData -Configuration Debug' },
        @{ Body = $runtime; Text = 'check_packaged_sandbox3d_windows.ps1 -NonInteractive -ContractOnly' },
        @{ Body = $runtime; Text = 'id: runtime_contract' },
        @{ Body = $runtime; Text = 'id: runtime_renderer' },
        @{ Body = $runtime; Text = 'setup_windows_software_opengl.ps1 -TargetDirectory $packageRoot' },
        @{ Body = $runtime; Text = 'check_packaged_sandbox3d_windows.ps1 -NonInteractive -RuntimeSmokeOnly' },
        @{ Body = $runtime; Text = 'check_packaged_sandbox3d_windows.ps1 -NonInteractive -RuntimeStressOnly' },
        @{ Body = $external; Text = 'setup_windows_software_opengl.ps1' },
        @{ Body = $external; Text = 'test_external_game_template_windows.ps1 -NoLocalProviders' },
        @{ Body = $external; Text = 'test_external_server_template_windows.ps1 -NoLocalProviders' }
    )
    foreach ($item in $required) {
        if (-not $item.Body.Contains($item.Text)) { return $false }
    }
    foreach ($body in @($main,$model,$runtime,$external)) {
        if (-not $body.Contains('check_generated_output_lifecycle_windows.ps1')) { return $false }
    }
    # These are required, not optional steps; the existing artifact upload
    # conditions are allowed only on evidence-preservation steps.
    foreach ($body in @($model,$external)) {
        $steps = [regex]::Split($body, '(?m)^      - name: ')
        foreach ($step in $steps) {
            if ($step -match '(?m)^        (if|continue-on-error):' -and
                $step -notmatch '^Preserve native modeling framebuffers\r?\n') { return $false }
        }
    }
    if ($main -match 'test_visible_native_modeling_windows\.ps1|soak_packaged_sandbox3d_windows\.ps1|test_external_(game|server)_template_windows\.ps1|RuntimeSmokeOnly|RuntimeStressOnly' -or
        $runtime -match 'ProductStartupPrimitiveOnly|test_visible_native_modeling_windows\.ps1|soak_packaged_sandbox3d_windows\.ps1|test_external_(game|server)_template_windows\.ps1' -or
        $model -match 'test_external_(game|server)_template_windows\.ps1' -or
        $external -match 'test_visible_native_modeling_windows\.ps1|soak_packaged_sandbox3d_windows\.ps1') { return $false }
    return $true
}
if (-not (Test-IndependentValidationLanes $windowsCiWorkflowText) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('-CommandTimeoutSeconds 2400','-CommandTimeoutSeconds 1680'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('-SkipBuild -RequireExactPreparedBuild -CommandTimeoutSeconds 2400','-SkipBuild -CommandTimeoutSeconds 2400'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('-CommandTimeoutSeconds 2400','-CommandTimeoutSeconds 2400 -PerTestTimeoutSeconds 600'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('-CommandTimeoutSeconds 2400','-CommandTimeoutSeconds 2400 -TestFilter renderer'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('        timeout-minutes: 42','        timeout-minutes: 35'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace(' -CTestEvidenceDirectory $evidence',''))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('Preserve Debug CTest attempt evidence','Discard Debug CTest attempt evidence'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('    timeout-minutes: 75','    timeout-minutes: 76'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('  packaged-modeling-soak:', '  optional-modeling:'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('  packaged-runtime-smoke-stress:', '  optional-runtime:'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('runtime-*/stdout.log', 'runtime-*/missing.log'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('runtime-*/automation-input.events', 'runtime-*/missing.events'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('-Iterations 10 -NoProgressTimeoutMilliseconds', '-Iterations 1 -NoProgressTimeoutMilliseconds'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('test_external_game_template_windows.ps1 -NoLocalProviders', 'test_external_game_template_windows.ps1'))) -or
    (Test-IndependentValidationLanes ($windowsCiWorkflowText.Replace('  external-consumer-templates:', "  external-consumer-templates:`n    if: false")))) {
    throw "Independent Windows validation lane placement or required contract regression."
}
Write-Output "[pass] Independent exact-source Windows modeling/soak and external consumer lanes retain required gates and lifecycle checks."

function Test-ReleaseSuiteBudget([string]$Workflow) {
    $jobs = [regex]::Matches($Workflow, '(?ms)^  release-tests:\r?\n(?<body>.*?)(?=^  [\w-]+:\r?$|\z)')
    if ($jobs.Count -ne 1) { return $false }
    $body = $jobs[0].Groups['body'].Value
    $steps = @([regex]::Split($body, '(?m)^      - name: ') |
        Where-Object { $_ -match '^Run Release tests\r?\n' })
    if ($steps.Count -ne 1 -or
        $body -notmatch '(?m)^    timeout-minutes: 70\r?$' -or
        $body -match '(?m)^    (if|continue-on-error):' -or
        $steps[0] -match '(?m)^        (if|continue-on-error):' -or
        $steps[0] -notmatch '(?m)^        timeout-minutes: 32\r?$' -or
        $steps[0] -notmatch '(?m)^        run: \.\\scripts\\test_windows\.ps1 -Configuration Release -SkipBuild -RequireExactPreparedBuild -CommandTimeoutSeconds 1800\r?$') {
        return $false
    }
    return $body.Contains('delivery_candidate_windows.ps1 -Mode Create') -and
        $body.Contains('delivery_candidate_windows.ps1 -Mode Verify')
}
if (-not (Test-ReleaseSuiteBudget $windowsCiWorkflowText) -or
    (Test-ReleaseSuiteBudget ($windowsCiWorkflowText.Replace('-CommandTimeoutSeconds 1800','-CommandTimeoutSeconds 1500'))) -or
    (Test-ReleaseSuiteBudget ($windowsCiWorkflowText.Replace('-RequireExactPreparedBuild -CommandTimeoutSeconds 1800','-CommandTimeoutSeconds 1800'))) -or
    (Test-ReleaseSuiteBudget ($windowsCiWorkflowText.Replace('        timeout-minutes: 32','        timeout-minutes: 27'))) -or
    (Test-ReleaseSuiteBudget ($windowsCiWorkflowText.Replace('    timeout-minutes: 70','    timeout-minutes: 60'))) -or
    (Test-ReleaseSuiteBudget ($windowsCiWorkflowText.Replace('-CommandTimeoutSeconds 1800','-CommandTimeoutSeconds 1800 -PerTestTimeoutSeconds 600'))) -or
    (Test-ReleaseSuiteBudget ($windowsCiWorkflowText.Replace('-CommandTimeoutSeconds 1800','-CommandTimeoutSeconds 1800 -TestFilter renderer'))) -or
    (Test-ReleaseSuiteBudget ($windowsCiWorkflowText.Replace('delivery_candidate_windows.ps1 -Mode Verify','delivery_candidate_windows.ps1 -Mode Inspect')))) {
    throw "Independent exact Release suite budget or delivery contract regression."
}
Write-Output "[pass] Release retains complete exact tests, per-test defaults and bounded suite/delivery budgets."


Write-Output "[pass] Native modeling baseline and focused lanes have independent required deadlines; dispatch and negative controls passed."

Write-Output "[pass] Sandbox3D residency fixtures are excluded from normal builds and generated only by the explicit stress target."
Write-Output "[pass] Visible native modeling explicitly uses the bounded primitive gallery; quote-style parser controls passed."
Write-Output "[pass] Hosted packaged startup retains an independent clean product-native default-scene gate."
Write-Output "[pass] Packaged validation executes and verifies the bounded material-instance stress path."
