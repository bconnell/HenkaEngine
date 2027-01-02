param(
    [string]$RepositoryRoot = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")
. (Join-Path $PSScriptRoot "henka_ui_automation_helpers.ps1")

if ([string]::IsNullOrWhiteSpace($RepositoryRoot)) {
    $RepositoryRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
} else {
    $RepositoryRoot = (Resolve-Path -LiteralPath $RepositoryRoot).Path
}

$checkerPath = Join-Path $RepositoryRoot "scripts\check_packaged_sandbox3d_windows.ps1"
if (-not (Test-Path -LiteralPath $checkerPath -PathType Leaf)) {
    throw "Packaged Sandbox checker was not found: $checkerPath"
}
$sceneObjectsHelperPath = Join-Path $RepositoryRoot "scripts\henka_packaged_scene_objects.ps1"
if (-not (Test-Path -LiteralPath $sceneObjectsHelperPath -PathType Leaf)) {
    throw "Packaged Scene Objects validation helper was not found: $sceneObjectsHelperPath"
}

$tokens = $null
$parseErrors = $null
$checkerAst = [System.Management.Automation.Language.Parser]::ParseFile(
    $checkerPath,
    [ref]$tokens,
    [ref]$parseErrors)
if ($parseErrors.Count -ne 0) {
    throw "Packaged Sandbox checker has PowerShell parse errors: $($parseErrors[0].Message)"
}
$automationHelpersPath = Join-Path $RepositoryRoot "scripts\henka_ui_automation_helpers.ps1"
if (-not (Test-Path -LiteralPath $automationHelpersPath -PathType Leaf)) {
    throw "The shared UI automation helper file was not found: $automationHelpersPath"
}
$automationTokens = $null
$automationParseErrors = $null
$automationHelpersAst = [System.Management.Automation.Language.Parser]::ParseFile(
    $automationHelpersPath,
    [ref]$automationTokens,
    [ref]$automationParseErrors)
if ($automationParseErrors.Count -ne 0) {
    throw "The shared UI automation helper file has PowerShell parse errors: $($automationParseErrors[0].Message)"
}
$sceneTokens = $null
$sceneParseErrors = $null
$sceneObjectsAst = [System.Management.Automation.Language.Parser]::ParseFile(
    $sceneObjectsHelperPath,
    [ref]$sceneTokens,
    [ref]$sceneParseErrors)
if ($sceneParseErrors.Count -ne 0) {
    throw "Packaged Scene Objects helper has PowerShell parse errors: $($sceneParseErrors[0].Message)"
}
$scaleGizmoHelperPath = Join-Path $RepositoryRoot "scripts\henka_packaged_scale_gizmo.ps1"
if (-not (Test-Path -LiteralPath $scaleGizmoHelperPath -PathType Leaf)) {
    throw "Packaged Scale gizmo validation helper was not found: $scaleGizmoHelperPath"
}
$scaleTokens = $null
$scaleParseErrors = $null
$scaleGizmoAst = [System.Management.Automation.Language.Parser]::ParseFile(
    $scaleGizmoHelperPath,
    [ref]$scaleTokens,
    [ref]$scaleParseErrors)
if ($scaleParseErrors.Count -ne 0) {
    throw "Packaged Scale gizmo helper has PowerShell parse errors: $($scaleParseErrors[0].Message)"
}
$transformInspectorHelperPath = Join-Path $RepositoryRoot "scripts\henka_packaged_transform_inspector.ps1"
if (-not (Test-Path -LiteralPath $transformInspectorHelperPath -PathType Leaf)) {
    throw "Packaged Transform Inspector validation helper was not found: $transformInspectorHelperPath"
}
$transformTokens = $null
$transformParseErrors = $null
$transformInspectorAst = [System.Management.Automation.Language.Parser]::ParseFile(
    $transformInspectorHelperPath,
    [ref]$transformTokens,
    [ref]$transformParseErrors)
if ($transformParseErrors.Count -ne 0) {
    throw "Packaged Transform Inspector helper has PowerShell parse errors: $($transformParseErrors[0].Message)"
}
$transformInspectorSource = Get-Content -LiteralPath $transformInspectorHelperPath -Raw

$waitFunction = $automationHelpersAst.Find({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
        $node.Name -eq "Wait-FileContainsAfterOffset"
}, $true)
if ($null -eq $waitFunction) {
    throw "The shared UI automation helpers do not define their log-wait helper."
}
$logMatchFunction = $automationHelpersAst.Find({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
        $node.Name -eq "Get-LastLogRegexMatch"
}, $true)
if ($null -eq $logMatchFunction) {
    throw "The shared UI automation helpers do not define their last-log match helper."
}
foreach ($sharedHelperName in @(
        "Wait-FileContainsAfterOffset",
        "Get-FileLengthSafe",
        "Normalize-HenkaLogLineEndings")) {
    $duplicateCheckerFunction = $checkerAst.Find({
        param($node)
        $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
            $node.Name -eq $sharedHelperName
    }, $true)
    if ($null -ne $duplicateCheckerFunction) {
        throw "The packaged checker duplicates shared helper '$sharedHelperName' instead of using the canonical helper."
    }
}
$requiredSceneFunctions = @(
    "Wait-HenkaSceneObjectsRowDrawAfterOffset",
    "Get-HenkaSceneObjectsPagerReport",
    "Get-HenkaSceneObjectsControlReport",
    "Get-HenkaSceneObjectsControlClickPoint",
    "Move-HenkaSceneObjectsPagerThroughUi",
    "Test-HenkaSceneObjectsRowAuthorityCurrent",
    "Get-HenkaSceneObjectsOneLinePanelHeightFromRow",
    "Find-HenkaSceneObjectsRowAuthorityThroughPager")
foreach ($functionName in $requiredSceneFunctions) {
    $sceneFunction = $sceneObjectsAst.Find({
        param($node)
        $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
            $node.Name -eq $functionName
    }, $true)
    if ($null -eq $sceneFunction) {
        throw "The packaged Scene Objects helper is missing $functionName."
    }
}
$checkerSource = [System.IO.File]::ReadAllText($checkerPath)
$genericAuthoringStart = $checkerSource.IndexOf(
    'Write-Step "Checking generic engine-native asset authoring"',
    [StringComparison]::Ordinal)
if ($genericAuthoringStart -lt 0) {
    throw "The packaged checker generic-authoring boundary could not be identified for geometry-authority review."
}
$genericAuthoringEnd = $checkerSource.IndexOf(
    'Write-Step "Checking clean close-window shutdown"',
    $genericAuthoringStart,
    [StringComparison]::Ordinal)
if ($genericAuthoringEnd -le $genericAuthoringStart) {
    throw "The packaged checker generic-authoring boundary could not be identified for geometry-authority review."
}
$genericAuthoringSource = $checkerSource.Substring(
    $genericAuthoringStart,
    $genericAuthoringEnd - $genericAuthoringStart)
foreach ($controlId in @(
        'asset_name', 'new_asset', 'add_cube', 'save_asset', 'close_asset', 'open_asset')) {
    if ($genericAuthoringSource -notmatch "Get-GenericSceneObjectsControlTarget -Id '$controlId'") {
        throw "The packaged checker does not resolve $controlId from product-owned control geometry."
    }
}
if (-not $genericAuthoringSource.Contains("`$genericPrimitiveIds = @('cylinder', 'cone', 'quad_sphere')") -or
    -not $genericAuthoringSource.Contains('Get-GenericSceneObjectsControlTarget -Id $primitiveId')) {
    throw "The packaged checker primitive loop does not resolve Cylinder, Cone, and Quad Sphere through product-owned geometry."
}
if ($genericAuthoringSource -match 'genericActionWidth|genericPrimitiveActionWidth|genericPrimitiveX|genericOpenAssetX') {
    throw "The packaged generic-authoring path still duplicates measured production control geometry."
}
$fileLengthFunction = $automationHelpersAst.Find({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
        $node.Name -eq "Get-FileLengthSafe"
}, $true)
$framebufferRectFunction = $checkerAst.Find({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
        $node.Name -eq "Assert-FramebufferRect"
}, $true)
if ($null -eq $fileLengthFunction -or $null -eq $framebufferRectFunction) {
    throw "The packaged checker is missing the path-length or framebuffer-geometry authority required by pager tests."
}
$normalizerFunction = $automationHelpersAst.Find({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
        $node.Name -eq "Normalize-HenkaLogLineEndings"
}, $true)
if ($null -eq $normalizerFunction) {
    throw "The shared UI automation helpers do not define the canonical log line normalizer."
}
. ([ScriptBlock]::Create($normalizerFunction.Extent.Text))
. ([ScriptBlock]::Create($waitFunction.Extent.Text))
. ([ScriptBlock]::Create($logMatchFunction.Extent.Text))
. ([ScriptBlock]::Create($fileLengthFunction.Extent.Text))
. ([ScriptBlock]::Create($framebufferRectFunction.Extent.Text))
$scaleEventFunction = $scaleGizmoAst.Find({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
        $node.Name -eq "Send-PackagedScaleEventAndWaitConsumed"
}, $true)
if ($null -eq $scaleEventFunction) {
    throw "The packaged Scale gizmo helper is missing its consumed-event boundary."
}
$scaleFacePickPatternFunction = $scaleGizmoAst.Find({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
        $node.Name -eq "Get-PackagedScaleFacePickPattern"
}, $true)
if ($null -eq $scaleFacePickPatternFunction) {
    throw "The packaged Scale gizmo helper is missing its product-identity face-pick contract."
}
. ([ScriptBlock]::Create($scaleEventFunction.Extent.Text))
. ([ScriptBlock]::Create($scaleFacePickPatternFunction.Extent.Text))
foreach ($componentFunctionName in @('Get-PackagedComponentScaleState','Assert-PackagedComponentScaleState','Get-PackagedScaleGizmoReport','Test-PackagedScaleUniformTarget')) {
    $componentFunction=$scaleGizmoAst.Find({
        param($node)
        $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
            $node.Name -eq $componentFunctionName
    },$true)
    if ($null -eq $componentFunction) { throw "Missing component Scale evidence contract: $componentFunctionName" }
    . ([ScriptBlock]::Create($componentFunction.Extent.Text))
}
$scaleToolbarPatternFunction = $scaleGizmoAst.Find({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
        $node.Name -eq 'Get-PackagedScaleToolbarSelectionPattern'
}, $true)
if ($null -eq $scaleToolbarPatternFunction) {
    throw 'Scale toolbar selection checks must use the shared current-schema state pattern.'
}
. ([ScriptBlock]::Create($scaleToolbarPatternFunction.Extent.Text))
. $sceneObjectsHelperPath

$temporaryRoot = New-HenkaTemporaryDirectory `
    -RepositoryRoot $RepositoryRoot `
    -Purpose "packaged-log-crlf-regression"
$logPath = Join-Path $temporaryRoot "windows-crlf.log"

try {
    $encoding = [System.Text.UTF8Encoding]::new($false)
    # The new primitive controls can reflow the selected Cube onto a
    # different hierarchy page. Exercise the real pager resolver with a
    # transport-boundary fixture, never a fabricated selected-row receipt.
    & {
        $scaleFacePickLogPath = Join-Path $temporaryRoot "scale-face-pick-identity.log"
        $layout0 = 'HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready panel_x=0.0 panel_y=0.0 panel_width=320.0 panel_height=400.0 row_start_y=20.0 footer_y=366.0 available_row_height=30.0 line_height=20.0 requested_page=0 page=0 page_count=2 first_visible=0 visible_count=1 hierarchy_rows=2 ground_index_valid=1 ground_index=0 ground_measured_lines=1.'
        $layout1 = $layout0 -replace 'requested_page=0 page=0','requested_page=1 page=1' -replace 'first_visible=0','first_visible=1'
        $groundRow = 'HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=111 name=Ground display=Ground label_lines=1 hidden=0 selected=0 page=0 page_count=2 row_index=0 first_visible=0 visible_count=1 available_row_height=30.0 line_height=20.0 natural_height=28.0 row_x=10.0 row_y=20.0 row_width=100.0 row_height=28.0 visible_line_capacity=1 formatter=bounded-text text_x=18.0 text_y=25.0 hitbox_uses_same_row_rect=1 clicked=0.'
        $cubeRow = $groundRow -replace 'entity=111 name=Ground display=Ground','entity=2097165 name=New Cube display=New Cube' -replace 'selected=0 page=0','selected=1 page=1' -replace 'row_index=0 first_visible=0','row_index=1 first_visible=1'
        $pager0 = 'HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=0 page_count=2 can_previous=0 can_next=1 previous_rect=30.0,305.0,74.0,24.0 next_rect=184.0,305.0,74.0,24.0.'
        $pager1 = $pager0 -replace 'page=0','page=1' -replace 'can_previous=0 can_next=1','can_previous=1 can_next=0'
        $state = [pscustomobject]@{ Clicks = 0; Selected = $true }
        function Send-HenkaBackgroundFramebufferClickAndWait {
            param($Handle,$FramebufferWidth,$FramebufferHeight,$FramebufferX,$FramebufferY,$StdoutPath,$Description)
            if ($Description -notmatch 'Navigating to Scene Objects page 2' -or
                [Math]::Abs($FramebufferX-221.0) -gt 0.1 -or [Math]::Abs($FramebufferY-317.0) -gt 0.1) {
                throw 'Face pick sought stale or incorrect live pager geometry.'
            }
            $state.Clicks++
            $row = if ($state.Selected) { $cubeRow } else { $cubeRow.Replace('selected=1','selected=0') }
            [IO.File]::AppendAllText($StdoutPath, (@($layout1,$row,$pager1) -join "`r`n") + "`r`n",$encoding)
        }
        [IO.File]::WriteAllText($scaleFacePickLogPath,(@($layout0,$groundRow,$pager0) -join "`r`n")+"`r`n",$encoding)
        $pickArgs = @{ StdoutPath=$scaleFacePickLogPath; EntityId=2097165; FaceId=1;
            Handle=[IntPtr]::Zero; FramebufferWidth=1280; FramebufferHeight=720 }
        $scaleFacePickPattern = Get-PackagedScaleFacePickPattern @pickArgs
        $scaleFacePickRecord = 'Native authoring component picked: name=New Cube visual=New Cube mode=face active=1 selected=1 source_state=HENKA_NATIVE_EDITABLE_SOURCE.'
        if ($state.Clicks -ne 1 -or -not [Regex]::IsMatch($scaleFacePickRecord,$scaleFacePickPattern) -or
            [Regex]::IsMatch($scaleFacePickRecord.Replace('active=1','active=2'),$scaleFacePickPattern) -or
            [Regex]::IsMatch($scaleFacePickRecord.Replace('name=New Cube visual=New Cube','name=Cube visual=Cube'),$scaleFacePickPattern)) {
            throw 'Scale face pick did not establish the exact current paged object and face.'
        }
        # A historical selected row and a current unselected row must never
        # authorize a pick, even if a stale legacy selected log is present.
        $state.Selected = $false
        $legacy = 'HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row entity=2097165 name=New Cube display=New Cube lines=1 hidden=0 selected=1 x=30.0 y=20.0 width=100.0 height=28.0.'
        [IO.File]::WriteAllText($scaleFacePickLogPath,(@($layout1,$cubeRow,$legacy,$pager1,$layout0,$groundRow,$pager0) -join "`r`n")+"`r`n",$encoding)
        $unselectedRejected = $false
        try { $null = Get-PackagedScaleFacePickPattern @pickArgs }
        catch {
            $unselectedRejected = $_.Exception.Message -like '*selected product object row*'
            if (-not $unselectedRejected) { throw }
        }
        if (-not $unselectedRejected -or $state.Clicks -ne 2) {
            throw 'Scale face pick accepted stale selected identity instead of the current unselected row.'
        }
        Write-Output '[pass] Scale face-pick validation seeks actual current page and rejects wrong face, name, and stale selected identity'
    }

    # Producer's current modeling_toolbar schema includes options_only after
    # selected. Fixture is based on the exact hosted diagnostic line, with
    # changed authority/mode/count values to exercise both expected states.
    $toolbarRecord = 'HENKA_AUTOMATION_DIAGNOSTIC modeling_toolbar scene_frame=536.0x688.0 compact=1 authoring=0 options_expanded=0 hidden_controls_zero=1 bounds=294.0,92.0,516.0,52.0 options=0.0,0.0,0.0,0.0 selection=0.0,0.0,0.0,0.0 orientation_rect=0.0,0.0,0.0,0.0 pivot_rect=0.0,0.0,0.0,0.0 select=0.0,0.0,0.0,0.0 move=0.0,0.0,0.0,0.0 rotate=0.0,0.0,0.0,0.0 scale=0.0,0.0,0.0,0.0 snap=0.0,0.0,0.0,0.0 xray=0.0,0.0,0.0,0.0 mode=Face transform=Select orientation=World pivot=Median snap_enabled=1 xray_enabled=0 selected=0 options_only=0'
    $faceRecord = $toolbarRecord.Replace('authoring=0','authoring=1').Replace('selected=0','selected=1')
    $vertexRecord = $faceRecord.Replace('mode=Face transform=Select','mode=Vertex transform=Scale').Replace('selected=1','selected=0')
    $facePattern = Get-PackagedScaleToolbarSelectionPattern -Mode Face -Selected 1
    $vertexPattern = Get-PackagedScaleToolbarSelectionPattern -Mode Vertex -Transform Scale -Selected 0
    foreach ($case in @(
        @{ Record=$faceRecord; Pattern=$facePattern; Expected=$true },
        @{ Record=$faceRecord.Replace('options_only=0','options_only=1'); Pattern=$facePattern; Expected=$true },
        @{ Record=$faceRecord + ' future_field=7'; Pattern=$facePattern; Expected=$true },
        @{ Record=$faceRecord.Replace('selected=1 options_only=0','options_only=0 selected=1'); Pattern=$facePattern; Expected=$true },
        @{ Record=$faceRecord + ' selected=0'; Pattern=$facePattern; Expected=$false },
        @{ Record=$faceRecord + ' mode=Vertex'; Pattern=$facePattern; Expected=$false },
        @{ Record=$vertexRecord; Pattern=$vertexPattern; Expected=$true },
        @{ Record=$faceRecord.Replace('selected=1','selected=10'); Pattern=$facePattern; Expected=$false },
        @{ Record=$faceRecord.Replace('selected=1','selected=0'); Pattern=$facePattern; Expected=$false },
        @{ Record=$faceRecord.Replace('authoring=1','authoring=0'); Pattern=$facePattern; Expected=$false },
        @{ Record=$faceRecord.Replace('mode=Face','mode=Edge'); Pattern=$facePattern; Expected=$false },
        @{ Record=$faceRecord.Replace('options_only=0','options_only=2'); Pattern=$facePattern; Expected=$false },
        @{ Record=$faceRecord.Replace(' options_only=0',''); Pattern=$facePattern; Expected=$false },
        @{ Record=$vertexRecord.Replace('transform=Scale','transform=Move'); Pattern=$vertexPattern; Expected=$false },
        @{ Record=$vertexRecord.Replace('selected=0','selected=1'); Pattern=$vertexPattern; Expected=$false }
    )) {
        if ([Regex]::IsMatch($case.Record,$case.Pattern) -ne $case.Expected) {
            throw 'Scale toolbar current-schema selection boundary regression.'
        }
    }
    $toolbarLog = Join-Path $temporaryRoot 'scale-toolbar-current-schema.log'
    [IO.File]::WriteAllText($toolbarLog,$faceRecord + "`r`n",$encoding)
    $faceOffset = Get-FileLengthSafe -Path $toolbarLog
    [IO.File]::AppendAllText($toolbarLog,$vertexRecord + "`r`n",$encoding)
    if ((Wait-FileContainsAfterOffset -Path $toolbarLog -Pattern $facePattern -StartingOffset $faceOffset -TimeoutMilliseconds 200) -or
        -not (Wait-FileContainsAfterOffset -Path $toolbarLog -Pattern $vertexPattern -StartingOffset $faceOffset -TimeoutMilliseconds 500)) {
        throw 'Scale toolbar accepted stale Face state or rejected fresh Vertex clear with options_only suffix.'
    }
    # Both actual callers must consume the same schema pattern rather than
    # independently reintroduce a selected-at-end assumption.
    $workflowFunction = $scaleGizmoAst.Find({
        param($node)
        $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
            $node.Name -eq 'Invoke-PackagedScaleGizmoWorkflow'
    }, $true)
    $patterns = @($workflowFunction.FindAll({
        param($node)
        $node -is [System.Management.Automation.Language.CommandAst] -and
            $node.GetCommandName() -eq 'Get-PackagedScaleToolbarSelectionPattern'
    },$true) | ForEach-Object { $_.Extent.Text })
    if ($patterns.Count -ne 2 -or
        ($patterns -join '|') -notmatch 'Mode Face -Selected 1' -or
        ($patterns -join '|') -notmatch 'Mode Vertex -Transform Scale -Selected 0') {
        throw 'Scale workflow does not retain both authoritative selection state checks.'
    }
    Write-Output '[pass] Native toolbar current schema and both fresh Scale selection states; exact counts, mode, transform, authority and stale controls verified'

    # The projected pivot is not an actual, pointer-available uniform
    # handle. Preserve the native offscreen failure and framed control.
    $uniformLog = Join-Path $temporaryRoot 'scale-uniform-visibility.log'
    $uniformPrefix = 'HENKA_AUTOMATION_DIAGNOSTIC component_scale_gizmo entity=7 mode=Scale space=World viewport=302,84,612,620 center=608,474.8 dead_zone=41.6 scale=1,1,1 axis_x=1,653.6,474.8,805,474.8 axis_y=1,608,429.2,608,279.1 axis_z=1,608,520.5,608,642.7 uniform='
    [IO.File]::WriteAllText($uniformLog, ($uniformPrefix + '1,608,474.8,8,8' + [Environment]::NewLine))
    $uniformReport = Get-PackagedScaleGizmoReport -StdoutPath $uniformLog -EntityId 7 -Component
    if ($null -eq $uniformReport -or -not (Test-PackagedScaleUniformTarget -Report $uniformReport)) {
        throw 'An actual visible and in-viewport uniform box was rejected.'
    }
    foreach ($unavailableBox in @('0,608,474.8,8,8','1,1037.5,394,8,8','1,913,474.8,8,8','1,608,474.8,0,8')) {
        [IO.File]::WriteAllText($uniformLog, ($uniformPrefix + $unavailableBox + [Environment]::NewLine))
        $unavailableReport = Get-PackagedScaleGizmoReport -StdoutPath $uniformLog -EntityId 7 -Component
        if ($null -eq $unavailableReport -or (Test-PackagedScaleUniformTarget -Report $unavailableReport)) {
            throw "The Scale target accepted a hidden, clipped or degenerate handle: $unavailableBox."
        }
    }
    [IO.File]::WriteAllText($uniformLog, ($uniformPrefix.TrimEnd('=') + [Environment]::NewLine))
    if ($null -ne (Get-PackagedScaleGizmoReport -StdoutPath $uniformLog -EntityId 7 -Component)) {
        throw 'The Scale target accepted an incomplete actual uniform visibility receipt.'
    }
    Write-Output '[pass] Visible actual uniform box accepted; hidden, offscreen, clipped, degenerate and incomplete receipts rejected.'

    # Component-scale receipts prove actual committed versus displayed
    # geometry, not a requested transform or an object-scale success.
    $componentLog=Join-Path $temporaryRoot 'scale-component-geometry.log'
    $ownerBits='1'*80
    $initial='HENKA_AUTOMATION_DIAGNOSTIC component_scale_state status=started entity=7 axis=X active=1 selected=1 revision=2 source=1111111111111111 display=1111111111111111 owner='+$ownerBits+' extent=1,1,0'
    $previewRecord=$initial.Replace('status=started','status=preview').Replace('display=1111111111111111','display=2222222222222222').Replace('extent=1,1,0','extent=1.5,1,0')
    $commitRecord=$previewRecord.Replace('status=preview','status=committed').Replace('revision=2','revision=3').Replace('source=1111111111111111','source=2222222222222222')
    $unchangedRecord=$initial.Replace('status=started','status=unchanged').Replace('axis=X','axis=Uniform')
    [IO.File]::WriteAllText($componentLog,(@($initial,$previewRecord,$commitRecord,$unchangedRecord) -join [Environment]::NewLine)+[Environment]::NewLine,$encoding)
    $before=Get-PackagedComponentScaleState -StdoutPath $componentLog -EntityId 7 -Status started -Axis X -StartingOffset 0
    $preview=Get-PackagedComponentScaleState -StdoutPath $componentLog -EntityId 7 -Status preview -Axis X -StartingOffset 0
    $commit=Get-PackagedComponentScaleState -StdoutPath $componentLog -EntityId 7 -Status committed -Axis X -StartingOffset 0
    $unchanged=Get-PackagedComponentScaleState -StdoutPath $componentLog -EntityId 7 -Status unchanged -Axis Uniform -StartingOffset 0
    Assert-PackagedComponentScaleState -Before $before -After $preview -FaceId 1 -Axis X -Stage preview
    Assert-PackagedComponentScaleState -Before $before -After $commit -FaceId 1 -Axis X -Stage committed
    Assert-PackagedComponentScaleState -Before $before -After $unchanged -FaceId 1 -Axis Uniform -Stage unchanged
    foreach ($case in @(
        @{Property='Owner';Value=('2'*80);Stage='preview';Record=$preview},
        @{Property='Active';Value=2;Stage='preview';Record=$preview},
        @{Property='ExtentY';Value=2.0;Stage='preview';Record=$preview},
        @{Property='Revision';Value=3;Stage='preview';Record=$preview},
        @{Property='Display';Value=$before.Source;Stage='preview';Record=$preview},
        @{Property='Revision';Value=4;Stage='committed';Record=$commit},
        @{Property='Source';Value=$before.Source;Stage='committed';Record=$commit},
        @{Property='Revision';Value=3;Stage='unchanged';Record=$unchanged})) {
        $copy=$case.Record.PSObject.Copy()
        $copy.($case.Property)=$case.Value
        $axis=if ($case.Stage -eq 'unchanged') {'Uniform'} else {'X'}
        $rejected=$false
        try { Assert-PackagedComponentScaleState -Before $before -After $copy -FaceId 1 -Axis $axis -Stage $case.Stage }
        catch { $rejected=$true }
        if (-not $rejected) { throw "Component Scale accepted invalid $($case.Property) at $($case.Stage)." }
    }
    Write-Output '[pass] Component Scale receipt parser and zero-motion/preview/commit state contracts rejected wrong owner, selection, axis, revision and actual geometry'

    $scaleFaceIdDefinitionPattern = '(?m)^\s*\$scaleGizmoFaceId\s*=\s*\[uint32\]1\s*$'
    $startupFaceRoutePattern = '(?s)\$diagnosticFaceId\s*=\s*if\s*\(\$ProductStartupPrimitiveOnly\)\s*\{\s*\$scaleGizmoFaceId\s*\}\s*else\s*\{\s*\$nativeFaceMoveCollapseTargetId\s*\}'
    if ($checkerSource -notmatch $scaleFaceIdDefinitionPattern -or
        $checkerSource -notmatch $startupFaceRoutePattern) {
        throw "Product-startup Scale validation must request its own projected face instead of the unrelated Giraffe face."
    }
    $scaleWorkflowStart = $checkerSource.IndexOf('Invoke-PackagedScaleGizmoWorkflow', [StringComparison]::Ordinal)
    $scaleWorkflowEnd = $checkerSource.IndexOf('Invoke-PackagedProductGameAuthoringWorkflow', $scaleWorkflowStart, [StringComparison]::Ordinal)
    if ($scaleWorkflowStart -lt 0 -or $scaleWorkflowEnd -le $scaleWorkflowStart) {
        throw "The packaged Scale workflow call could not be isolated for face-ID authority validation."
    }
    $scaleWorkflowSource = $checkerSource.Substring($scaleWorkflowStart, $scaleWorkflowEnd - $scaleWorkflowStart)
    if ($scaleWorkflowSource -notmatch '(?m)^\s*-FaceId\s+\$scaleGizmoFaceId\s*`?\s*$') {
        throw "The Scale workflow must consume the same canonical face ID requested from product diagnostics."
    }
    $revertedFaceRoute = $checkerSource.Replace(
        '$diagnosticFaceId = if ($ProductStartupPrimitiveOnly) { $scaleGizmoFaceId } else { $nativeFaceMoveCollapseTargetId }',
        '$diagnosticFaceId = if ($ScaleGizmoOnly) { $scaleGizmoFaceId } else { $nativeFaceMoveCollapseTargetId }')
    if ($revertedFaceRoute -match $startupFaceRoutePattern) {
        throw "The face-ID regression did not reject a route that excludes ProductStartupPrimitiveOnly."
    }
    Write-Output "[pass] Product-startup and Scale-only profiles request the exact face consumed by the packaged Scale workflow; the profile-mismatch negative control is rejected"

    function Test-PackagedTransformActionScrollContract {
        param([Parameter(Mandatory = $true)][string]$Source)

        $textIndex = $Source.IndexOf(
            "Send-HenkaAutomationText -EventPath `$EventPath -Text '1.25'",
            [StringComparison]::Ordinal)
        if ($textIndex -lt 0) {
            return $false
        }
        $loopIndex = $Source.IndexOf(
            'for (; $null -eq $actions -and $actionScrollAttempt -lt 8; ++$actionScrollAttempt)',
            $textIndex,
            [StringComparison]::Ordinal)
        if ($loopIndex -le $textIndex) {
            return $false
        }
        $loopEndIndex = $Source.IndexOf(
            'if ($null -eq $actions)',
            $loopIndex,
            [StringComparison]::Ordinal)
        if ($loopEndIndex -le $loopIndex) {
            return $false
        }
        $loopSource = $Source.Substring($loopIndex, $loopEndIndex - $loopIndex)
        $scrollIndex = $loopSource.IndexOf(
            'Scroll-FramebufferPointAndWaitForConsumption',
            [StringComparison]::Ordinal)
        if ($scrollIndex -lt 0) {
            return $false
        }
        $dirtyWaitIndex = $Source.IndexOf(
            '-Pattern $actionsAnyStatePattern',
            $loopIndex + $scrollIndex,
            [StringComparison]::Ordinal)
        if ($dirtyWaitIndex -le ($loopIndex + $scrollIndex)) {
            return $false
        }
        $scrollContract = $Source.Substring($loopIndex + $scrollIndex, $dirtyWaitIndex - ($loopIndex + $scrollIndex))
        return $scrollContract.Contains('-FramebufferX $detailsScrollX') -and
            $scrollContract.Contains('-FramebufferY $detailsScrollY') -and
            $scrollContract.Contains('-WheelDelta -1') -and
            $scrollContract.Contains('-TimeoutMilliseconds 3000') -and
            $loopSource.Contains('continue') -and
            $loopSource.Contains('Get-LastLogRegexMatch -Path $StdoutPath -Pattern $actionsAnyStatePattern')
    }

    if (-not (Test-PackagedTransformActionScrollContract -Source $transformInspectorSource)) {
        throw "The packaged Transform Inspector must scroll the real Object Details panel before waiting for its pending Apply state."
    }
    $missingActionScroll = $transformInspectorSource.Replace(
        'Scroll-FramebufferPointAndWaitForConsumption',
        'Missing-Action-Scroll')
    if (Test-PackagedTransformActionScrollContract -Source $missingActionScroll) {
        throw "The Transform Inspector scroll regression accepted a workflow with the required action-row scroll removed."
    }
    $singleActionScroll = $transformInspectorSource.Replace(
        'for (; $null -eq $actions -and $actionScrollAttempt -lt 8; ++$actionScrollAttempt)',
        'if ($null -eq $actions)')
    if (Test-PackagedTransformActionScrollContract -Source $singleActionScroll) {
        throw "The Transform Inspector scroll regression accepted a single-scroll action-row probe without bounded progress observation."
    }
    Write-Output "[pass] Transform Inspector reaches the lower action row through bounded, consumption-confirmed Object Details scrolling; missing-scroll and single-scroll negative controls are rejected"

    function Test-PackagedTransformRevertCommitContract {
        param([Parameter(Mandatory = $true)][string]$Source)

        if ($Source -match '\[(?:System\.)?IO\.File\]::ReadAllText\s*\(\s*\$StdoutPath\s*\)') {
            return $false
        }
        $revertOffsetIndex = $Source.IndexOf(
            '$revertOffset = Get-FileLengthSafe -Path $StdoutPath',
            [StringComparison]::Ordinal)
        if ($revertOffsetIndex -lt 0) {
            return $false
        }
        $revertEndIndex = $Source.IndexOf(
            'Assert-HenkaAutomationBackground -Handle $Handle',
            $revertOffsetIndex,
            [StringComparison]::Ordinal)
        if ($revertEndIndex -le $revertOffsetIndex) {
            return $false
        }
        $revertSource = $Source.Substring($revertOffsetIndex, $revertEndIndex - $revertOffsetIndex)
        return $revertSource.Contains('$revertCommitPattern =') -and
            $revertSource.Contains('transform_commit entity=') -and
            $revertSource.Contains('Wait-FileContainsAfterOffset') -and
            $revertSource.Contains('-Pattern $revertCommitPattern') -and
            $revertSource.Contains('-StartingOffset $revertOffset') -and
            $revertSource.Contains('-TimeoutMilliseconds 1000') -and
            $revertSource.Contains('Revert unexpectedly published a new canonical transform commit.')
    }

    if (-not (Test-PackagedTransformRevertCommitContract -Source $transformInspectorSource)) {
        throw "The packaged Transform Inspector must verify Revert through the bounded shared log reader, without exclusive whole-file reads while Sandbox is writing."
    }
    $missingRevertCommitWait = $transformInspectorSource.Replace(
        'Wait-FileContainsAfterOffset',
        'Missing-Revert-Commit-Wait')
    if (Test-PackagedTransformRevertCommitContract -Source $missingRevertCommitWait) {
        throw "The Transform Inspector revert-log regression accepted a workflow with the concurrent-safe commit check removed."
    }
    Write-Output "[pass] Transform Inspector verifies Revert without exclusive whole-log reads; missing-check negative control is rejected"

    $prefix = "earlier product output`r`n"
    [System.IO.File]::WriteAllText($logPath, $prefix, $encoding)
    $startingOffset = (Get-Item -LiteralPath $logPath).Length
    $record = "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready panel_height=291.0.`r`n"
    [System.IO.File]::AppendAllText($logPath, $record, $encoding)

    $recordPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready panel_height=291\.0\.$'
    if (-not (Wait-FileContainsAfterOffset `
            -Path $logPath `
            -Pattern $recordPattern `
            -StartingOffset $startingOffset `
            -TimeoutMilliseconds 1000)) {
        throw "The packaged checker missed a new CRLF-terminated product record after the captured byte offset."
    }
    Write-Output "[pass] Packaged checker observes CRLF product records after an exact byte offset"

    $absentPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=error panel_height=291\.0\.$'
    if (Wait-FileContainsAfterOffset `
            -Path $logPath `
            -Pattern $absentPattern `
            -StartingOffset $startingOffset `
            -TimeoutMilliseconds 250) {
        throw "An absent product record incorrectly satisfied the packaged checker wait."
    }
    Write-Output "[pass] Packaged checker rejects an absent CRLF product record"

    $lastMatch = Get-LastLogRegexMatch -Path $logPath -Pattern $recordPattern
    if ($null -eq $lastMatch -or $lastMatch.Value -ne $record.TrimEnd("`r", "`n")) {
        throw "The packaged checker did not extract a CRLF-terminated product record."
    }
    Write-Output "[pass] Packaged checker extracts CRLF product records with anchored patterns"

    $missingMatch = Get-LastLogRegexMatch -Path $logPath -Pattern $absentPattern
    if ($null -ne $missingMatch) {
        throw "An absent CRLF product record incorrectly produced a last-log match."
    }
    Write-Output "[pass] Packaged checker returns no match for absent CRLF product records"

    $boundedFramePrefix = (1..256 | ForEach-Object {
        "HENKA_AUTOMATION_DIAGNOSTIC frame seq=$_ phase=render-complete`r`n"
    }) -join ""
    $saturatedLogPath = Join-Path $temporaryRoot "bounded-frame-sampling.log"
    $layoutRecord = "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready panel_height=291.0.`r`n"
    [System.IO.File]::WriteAllText($saturatedLogPath, $boundedFramePrefix + $layoutRecord, $encoding)
    $postLayoutOffset = (Get-Item -LiteralPath $saturatedLogPath).Length
    $drawRecord = "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=2097153 name=Ground display=Ground [Hidden] label_lines=1.`r`n"
    [System.IO.File]::AppendAllText($saturatedLogPath, $drawRecord, $encoding)
    if (-not (Wait-HenkaSceneObjectsRowDrawAfterOffset `
            -Path $saturatedLogPath `
            -StartingOffset $postLayoutOffset `
            -TimeoutMilliseconds 1000)) {
        throw "A product-owned row draw after layout was missed when the bounded generic frame-report budget was exhausted."
    }
    Write-Output "[pass] Stage-specific Scene Objects draw evidence remains observable after the 256-frame diagnostic budget"

    $noDrawLogPath = Join-Path $temporaryRoot "bounded-frame-no-draw.log"
    [System.IO.File]::WriteAllText($noDrawLogPath, $boundedFramePrefix + $layoutRecord, $encoding)
    $noDrawOffset = (Get-Item -LiteralPath $noDrawLogPath).Length
    if (Wait-HenkaSceneObjectsRowDrawAfterOffset `
            -Path $noDrawLogPath `
            -StartingOffset $noDrawOffset `
            -TimeoutMilliseconds 250) {
        throw "A saturated generic frame log without a Scene Objects row draw incorrectly satisfied the stage-specific wait."
    }
    Write-Output "[pass] Saturated generic frame telemetry cannot substitute for a missing Scene Objects row draw"

    $pagerLogPath = Join-Path $temporaryRoot "scene-objects-pager.log"
    $pagerRecord = "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=0 page_count=2 can_previous=0 can_next=1 previous_rect=30.0,305.0,74.0,24.0 next_rect=184.0,305.0,74.0,24.0.`r`n"
    [System.IO.File]::WriteAllText($pagerLogPath, $pagerRecord, $encoding)
    $pager = Get-HenkaSceneObjectsPagerReport -Path $pagerLogPath
    if ($null -eq $pager -or $pager.Page -ne 0 -or $pager.PageCount -ne 2 -or
        $pager.CanPrevious -or -not $pager.CanNext -or
        $pager.NextRect.X -ne 184.0 -or $pager.NextRect.Y -ne 305.0 -or
        $pager.NextRect.Width -ne 74.0 -or $pager.NextRect.Height -ne 24.0) {
        throw "The packaged checker did not parse the real Next-page rectangle and page state from product telemetry."
    }
    Write-Output "[pass] Product pager telemetry resolves the page state and real Next-button hit rectangle"

    $malformedPagerPath = Join-Path $temporaryRoot "scene-objects-pager-malformed.log"
    [System.IO.File]::WriteAllText(
        $malformedPagerPath,
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=0 page_count=2 can_previous=0 can_next=1 next_rect=184.0,305.0,74.0,24.0.`r`n",
        $encoding)
    if ($null -ne (Get-HenkaSceneObjectsPagerReport -Path $malformedPagerPath)) {
        throw "A pager record without the product-owned previous-button geometry was accepted as complete."
    }
    Write-Output "[pass] Incomplete pager telemetry cannot authorize a synthetic page click"

    $overlappingPagerPath = Join-Path $temporaryRoot "scene-objects-pager-overlapping.log"
    [System.IO.File]::WriteAllText(
        $overlappingPagerPath,
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=0 page_count=49 can_previous=0 can_next=1 previous_rect=26.0,314.0,74.0,24.0 next_rect=62.0,314.0,74.0,24.0.`r`n",
        $encoding)
    if ($null -ne (Get-HenkaSceneObjectsPagerReport -Path $overlappingPagerPath)) {
        throw "Overlapping Scene Objects pager hit targets were accepted."
    }
    Write-Output "[pass] Overlapping pager hit targets cannot authorize a synthetic page click"

    $controlReportPath = Join-Path $temporaryRoot "scene-objects-control-geometry.log"
    $controlRecords = @(
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_control id=cone available=1 asset_open=1 rect=123.0,81.0,62.0,24.0.",
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_control id=save_asset available=0 asset_open=0 rect=0.0,0.0,0.0,0.0."
    ) -join "`r`n"
    [System.IO.File]::WriteAllText($controlReportPath, $controlRecords + "`r`n", $encoding)
    $coneControl = Get-HenkaSceneObjectsControlReport -Path $controlReportPath -Id "cone"
    if ($null -eq $coneControl -or -not $coneControl.Available -or
        $coneControl.Rect.X -ne 123.0 -or $coneControl.Rect.Y -ne 81.0 -or
        $coneControl.Rect.Width -ne 62.0 -or $coneControl.Rect.Height -ne 24.0 -or
        -not $coneControl.AssetOpen -or
        [Math]::Abs(($coneControl.Rect.X + $coneControl.Rect.Width / 2.0) - 154.0) -gt 0.001) {
        throw "The packaged checker did not preserve and center the product-owned unequal-width Cone rectangle."
    }
    $coneTarget = Get-HenkaSceneObjectsControlClickPoint `
        -Path $controlReportPath -Id "cone" -ExpectedAssetOpen $true `
        -SceneObjects ([PSCustomObject]@{ X = 100.0; Y = 50.0; Width = 200.0; Height = 100.0 }) `
        -FramebufferWidth 1280 -FramebufferHeight 720
    if ($coneTarget.X -ne 154.0 -or $coneTarget.Y -ne 93.0 -or
        $coneTarget.X -eq 202.5) {
        throw "The packaged target resolver did not use the actual product Cone hit rectangle instead of the equal-cell guess."
    }
    $unavailableControl = Get-HenkaSceneObjectsControlReport -Path $controlReportPath -Id "save_asset"
    if ($null -eq $unavailableControl -or $unavailableControl.Available -or
        $unavailableControl.Rect.Width -ne 0.0 -or $unavailableControl.Rect.Height -ne 0.0) {
        throw "An unavailable Scene Objects control incorrectly produced an actionable hit rectangle."
    }
    $unavailableRejected = $false
    try {
        $null = Get-HenkaSceneObjectsControlClickPoint `
            -Path $controlReportPath -Id "save_asset" -ExpectedAssetOpen $true `
            -SceneObjects ([PSCustomObject]@{ X = 100.0; Y = 50.0; Width = 200.0; Height = 100.0 }) `
            -FramebufferWidth 1280 -FramebufferHeight 720
    }
    catch {
        $unavailableRejected = $true
    }
    if (-not $unavailableRejected) {
        throw "The packaged click-target resolver authorized an unavailable button."
    }
    Write-Output "[pass] Unequal text-measured control geometry is parsed from product telemetry; unavailable controls cannot authorize clicks"

    $nativeControlRecords = @(
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_control id=asset_name available=1 asset_open=0 rect=30.0,219.0,216.0,24.0.",
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_control id=new_asset available=1 asset_open=0 rect=30.0,249.0,84.0,24.0."
    ) -join "`r`n"
    [System.IO.File]::WriteAllText($controlReportPath, $nativeControlRecords + "`r`n", $encoding)
    $scenePanel = [PSCustomObject]@{ X = 16.0; Y = 16.0; Width = 256.0; Height = 688.0 }
    $assetNameTarget = Get-HenkaSceneObjectsControlClickPoint `
        -Path $controlReportPath -Id "asset_name" -ExpectedAssetOpen $false `
        -SceneObjects $scenePanel -FramebufferWidth 1280 -FramebufferHeight 720
    $newAssetTarget = Get-HenkaSceneObjectsControlClickPoint `
        -Path $controlReportPath -Id "new_asset" -ExpectedAssetOpen $false `
        -SceneObjects $scenePanel -FramebufferWidth 1280 -FramebufferHeight 720
    $staleNameClickIntersectsField =
        144.0 -ge $assetNameTarget.Rect.X -and
        144.0 -lt ($assetNameTarget.Rect.X + $assetNameTarget.Rect.Width) -and
        191.0 -ge $assetNameTarget.Rect.Y -and
        191.0 -lt ($assetNameTarget.Rect.Y + $assetNameTarget.Rect.Height)
    $staleNewAssetClickIntersectsButton =
        71.0 -ge $newAssetTarget.Rect.X -and
        71.0 -lt ($newAssetTarget.Rect.X + $newAssetTarget.Rect.Width) -and
        221.0 -ge $newAssetTarget.Rect.Y -and
        221.0 -lt ($newAssetTarget.Rect.Y + $newAssetTarget.Rect.Height)
    if ($assetNameTarget.X -ne 138.0 -or $assetNameTarget.Y -ne 231.0 -or
        $newAssetTarget.X -ne 72.0 -or $newAssetTarget.Y -ne 261.0 -or
        $staleNameClickIntersectsField -or $staleNewAssetClickIntersectsButton) {
        throw "Native authoring targets did not use the product-reported name-field and New Asset rectangles."
    }
    Write-Output "[pass] Native asset name and New Asset clicks resolve from their product-reported rectangles, not stale panel-relative guesses"

    $controlTransitionLogPath = Join-Path $temporaryRoot "scene-objects-control-transition.log"
    $createdTransition = "Native asset document: name=FreshAsset action=created parts=0."
    $staleQuadSphereControl = "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_control id=quad_sphere available=1 asset_open=0 rect=36.0,279.0,72.0,24.0."
    [System.IO.File]::WriteAllText(
        $controlTransitionLogPath,
        $staleQuadSphereControl + "`r`n" + $createdTransition + "`r`n",
        $encoding)
    $createdTransitionMatch = Get-LastLogRegexMatch `
        -Path $controlTransitionLogPath `
        -Pattern ([Regex]::Escape($createdTransition))
    if ($null -eq $createdTransitionMatch) {
        throw "The synthetic asset-created transition could not be located in the focused state-wait regression."
    }
    $staleControlFailure = $null
    try {
        $null = Get-HenkaSceneObjectsControlClickPoint `
            -Path $controlTransitionLogPath -Id "quad_sphere" -ExpectedAssetOpen $true `
            -AfterLogIndex $createdTransitionMatch.Index `
            -StateWaitTimeoutMilliseconds 100 -StatePollIntervalMilliseconds 10 `
            -SceneObjects $scenePanel -FramebufferWidth 1280 -FramebufferHeight 720
    }
    catch {
        $staleControlFailure = $_.Exception.Message
    }
    if ($staleControlFailure -notmatch 'fresh.*after log index') {
        throw "A pre-creation Quad Sphere report did not fail the bounded post-transition state wait with a stale-authority diagnostic."
    }
    $freshQuadSphereControl = "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_control id=quad_sphere available=1 asset_open=1 rect=36.0,279.0,72.0,24.0."
    [System.IO.File]::AppendAllText(
        $controlTransitionLogPath,
        $freshQuadSphereControl + "`r`n",
        $encoding)
    $freshQuadSphereTarget = Get-HenkaSceneObjectsControlClickPoint `
        -Path $controlTransitionLogPath -Id "quad_sphere" -ExpectedAssetOpen $true `
        -AfterLogIndex $createdTransitionMatch.Index `
        -StateWaitTimeoutMilliseconds 100 -StatePollIntervalMilliseconds 10 `
        -SceneObjects $scenePanel -FramebufferWidth 1280 -FramebufferHeight 720
    if (-not $freshQuadSphereTarget.Report.Available -or
        -not $freshQuadSphereTarget.Report.AssetOpen -or
        $freshQuadSphereTarget.Report.LogIndex -le $createdTransitionMatch.Index -or
        $freshQuadSphereTarget.X -ne 72.0 -or $freshQuadSphereTarget.Y -ne 291.0) {
        throw "A fresh post-creation Quad Sphere report did not authorize its product-reported click center."
    }
    Write-Output "[pass] Pre-creation control telemetry cannot authorize a post-creation click; a fresh product report after the transition can"

    $malformedControlPath = Join-Path $temporaryRoot "scene-objects-control-geometry-malformed.log"
    [System.IO.File]::WriteAllText(
        $malformedControlPath,
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_control id=cone available=1 asset_open=1 rect=0.0,0.0,0.0,0.0.`r`n",
        $encoding)
    if ($null -ne (Get-HenkaSceneObjectsControlReport -Path $malformedControlPath -Id "cone")) {
        throw "Invalid available-control geometry was accepted as a real Scene Objects hit target."
    }
    Write-Output "[pass] Invalid product control geometry cannot authorize a packaged click"
    Write-Output "[pass] Packaged authoring consumes product rectangles for every interaction and rejects equal-cell geometry guesses"

    function Send-HenkaBackgroundFramebufferClickAndWait {
        param(
            [System.IntPtr]$Handle,
            [int]$FramebufferWidth,
            [int]$FramebufferHeight,
            [double]$FramebufferX,
            [double]$FramebufferY,
            [string]$StdoutPath,
            [string]$Description
        )
        $script:observedPagerClick = [PSCustomObject]@{ X = $FramebufferX; Y = $FramebufferY }
        $pageChange = @(
            "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready panel_x=0.0 panel_y=0.0 panel_width=320.0 panel_height=400.0 row_start_y=20.0 footer_y=366.0 available_row_height=346.0 line_height=20.0 requested_page=1 page=1 page_count=2 first_visible=1 visible_count=1 hierarchy_rows=2 ground_index_valid=1 ground_index=0 ground_measured_lines=2.",
            "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=2097153 name=New Cube display=New Cube [Hidden] label_lines=1 hidden=1 selected=0 page=1 page_count=2 row_index=1 first_visible=1 visible_count=1 available_row_height=30.0 line_height=20.0 natural_height=40.0 row_x=10.0 row_y=20.0 row_width=100.0 row_height=30.0 visible_line_capacity=1 formatter=hidden-one-line text_x=18.0 text_y=25.0 hitbox_uses_same_row_rect=1 clicked=0.",
            "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=1 page_count=2 can_previous=1 can_next=0 previous_rect=30.0,305.0,74.0,24.0 next_rect=184.0,305.0,74.0,24.0."
        ) -join "`r`n"
        [System.IO.File]::AppendAllText($StdoutPath, $pageChange + "`r`n", [System.Text.UTF8Encoding]::new($false))
    }

    # Actual hidden-row failure chain: the last legacy New Cube row was
    # selected on page 2, but the live page 1 now selects hidden Ground.
    # Invoke the real packaged hide workflow up to its Details seek, with
    # only the external window actions replaced by recorded native events.
    & {
        $hiddenFunction = $checkerAst.Find({
            param($node)
            $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
                $node.Name -eq 'Assert-HenkaPackagedHiddenNamedObjectSelectable'
        }, $true)
        if ($null -eq $hiddenFunction) { throw 'Hidden-object workflow missing.' }
        . ([scriptblock]::Create($hiddenFunction.Extent.Text))
        $fixtureLog = Join-Path $temporaryRoot 'hidden-seek-stale-selection.log'
        $automationInputPath = Join-Path $temporaryRoot 'hidden-seek-stale-input.txt'
        [IO.File]::WriteAllText($automationInputPath, "move 1 1  `r`n", $encoding)
        $oldRow = 'HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row entity=2097154 name=New Cube display=New Cube lines=1 hidden=0 selected=1 x=10.0 y=20.0 width=100.0 height=28.0.'
        $layout0 = 'HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready panel_x=0.0 panel_y=0.0 panel_width=320.0 panel_height=400.0 row_start_y=20.0 footer_y=366.0 available_row_height=346.0 line_height=20.0 requested_page=0 page=0 page_count=2 first_visible=0 visible_count=1 hierarchy_rows=2 ground_index_valid=1 ground_index=0 ground_measured_lines=2.'
        $layout1 = $layout0 -replace 'requested_page=0 page=0','requested_page=1 page=1' -replace 'first_visible=0','first_visible=1'
        $row1 = 'HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=2097154 name=New Cube display=New Cube label_lines=1 hidden=0 selected=0 page=1 page_count=2 row_index=1 first_visible=1 visible_count=1 available_row_height=30.0 line_height=20.0 natural_height=28.0 row_x=10.0 row_y=20.0 row_width=100.0 row_height=28.0 visible_line_capacity=1 formatter=bounded-text text_x=18.0 text_y=25.0 hitbox_uses_same_row_rect=1 clicked=0.'
        $pager0 = 'HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=0 page_count=2 can_previous=0 can_next=1 previous_rect=30.0,305.0,74.0,24.0 next_rect=184.0,305.0,74.0,24.0.'
        $pager1 = $pager0 -replace 'page=0','page=1' -replace 'can_previous=0 can_next=1','can_previous=1 can_next=0'
        $groundRow = 'HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=2097153 name=Ground display=Ground [Hidden] label_lines=1 hidden=1 selected=1 page=0 page_count=2 row_index=0 first_visible=0 visible_count=1 available_row_height=30.0 line_height=20.0 natural_height=28.0 row_x=10.0 row_y=20.0 row_width=100.0 row_height=28.0 visible_line_capacity=1 formatter=hidden-one-line text_x=18.0 text_y=25.0 hitbox_uses_same_row_rect=1 clicked=0.'
        [IO.File]::WriteAllText($fixtureLog, (@($layout1,($row1 -replace 'selected=0','selected=1'),$oldRow,$pager1,$layout0,$groundRow,$pager0) -join "`r`n") + "`r`n", $encoding)
        $steps = [Collections.Generic.List[string]]::new()
        function Get-HenkaWorkspaceTopologyReport {
            param($StdoutPath,$FramebufferWidth,$FramebufferHeight,[switch]$RequireToolsVisible,[switch]$RequireDivider)
            [pscustomobject]@{SceneObjects=[pscustomobject]@{X=0.0;Y=0.0;Width=320.0;Height=400.0}}
        }
        function Send-HenkaBackgroundFramebufferClickAndWait {
            param($Handle,$FramebufferWidth,$FramebufferHeight,$FramebufferX,$FramebufferY,$StdoutPath,$Description)
            if ($Description -match 'Navigating to Scene Objects page 2') {
                if ([Math]::Abs($FramebufferX-221.0) -gt 0.1 -or [Math]::Abs($FramebufferY-317.0) -gt 0.1) { throw 'Fixture pager click not based on current geometry.' }
                $steps.Add('page')
                [IO.File]::AppendAllText($StdoutPath,(@($layout1,$row1,$pager1) -join "`r`n") + "`r`n",$encoding)
            } elseif ($Description -eq 'Selecting New Cube before Details seek') {
                if ([Math]::Abs($FramebufferX-60.0) -gt 0.1 -or [Math]::Abs($FramebufferY-34.0) -gt 0.1) { throw 'Fixture object click not based on current geometry.' }
                $steps.Add('select')
                [IO.File]::AppendAllText($automationInputPath,"button left up 60 34`r`n",$encoding)
                [IO.File]::AppendAllText($StdoutPath,"HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_click entity=2097154 name=New Cube hidden=0 selected_entity=2097154 selected=1.`r`nHENKA_AUTOMATION_DIAGNOSTIC input_frame_complete record=2 frame=20`r`n",$encoding)
            } else { throw "Unexpected fixture click: $Description" }
        }
        function Find-HenkaPackagedDetailsControl {
            param($Handle,$FramebufferWidth,$FramebufferHeight,$DetailsX,$DetailsY,$DetailsWidth,$DetailsHeight,$StdoutPath,$Pattern,$StartingOffset,$Description,[switch]$Rewind)
            if (($steps -join ',') -cne 'page,select' -or $Rewind) { throw 'STALE_SELECTION: Details sought before current New Cube page and canonical selection.' }
            throw 'FIXTURE_REACHED_DETAILS'
        }
        try {
            Assert-HenkaPackagedHiddenNamedObjectSelectable -Name 'New Cube' -AlternateName 'Ground' -Handle ([IntPtr]::Zero) -FramebufferWidth 1280 -FramebufferHeight 720 -SceneObjectsX 0 -SceneObjectsY 0 -SceneObjectsWidth 320 -SceneObjectsHeight 400 -DetailsX 900 -DetailsY 0 -DetailsWidth 380 -DetailsHeight 400 -StdoutPath $fixtureLog
            throw 'Fixture should stop after real selection authority is obtained.'
        } catch {
            if ($_.Exception.Message -ne 'FIXTURE_REACHED_DETAILS') { throw }
        }
        Write-Output '[pass] Hidden-object workflow navigates to the current target page and clicks its unselected row before seeking Details, despite stale selected legacy telemetry'
    }


    # Actual observed two-hidden-row reflow: 44 + 44 cannot share 72 px.
    # Old telemetry still names visible New Cube, page 0 draws only Ground;
    # canonical hidden Cube is found only after clicking the real page 1.
    & {
        $fixture = Join-Path $temporaryRoot 'two-hidden-rows-reflow.log'
        $before = @('HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row entity=2097165 name=New Cube display=New Cube lines=1 hidden=0 selected=1 x=22.0 y=418.0 width=252.0 height=28.0.')
        [IO.File]::WriteAllText($fixture, ($before -join "`r`n")+"`r`n", $encoding)
        $offset = (Get-Item -LiteralPath $fixture).Length
        $pageZero = @('HENKA_AUTOMATION_DIAGNOSTIC object_visibility_changed entity=2097165 name=New Cube visible=0.','HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready panel_x=8.0 panel_y=8.0 panel_width=280.0 panel_height=478.0 actions_viewport=22.0,104.0,240.0,264.0 actions_content_height=287.0 actions_scroll_offset=0.0 hierarchy_viewport=22.0,374.0,252.0,72.0 row_start_y=374.0 footer_y=452.0 available_row_height=72.00 line_height=16.00 requested_page=0 page=0 page_count=2 first_visible=0 visible_count=1 hierarchy_rows=2 ground_index_valid=1 ground_index=0 ground_measured_lines=2.','HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=2097153 name=Ground display=Ground|[Hidden] label_lines=2 hidden=1 selected=0 page=0 page_count=2 row_index=0 first_visible=0 visible_count=1 available_row_height=72.00 line_height=16.00 natural_height=44.00 row_x=22.0 row_y=374.0 row_width=252.0 row_height=44.0 visible_line_capacity=2 formatter=bounded-text text_x=30.0 text_y=380.0 hitbox_uses_same_row_rect=1 clicked=0.','HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=0 page_count=2 can_previous=0 can_next=1 previous_rect=22.0,452.0,74.0,24.0 next_rect=200.0,452.0,74.0,24.0.')
        $pageOne = @('HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready panel_x=8.0 panel_y=8.0 panel_width=280.0 panel_height=478.0 actions_viewport=22.0,104.0,240.0,264.0 actions_content_height=287.0 actions_scroll_offset=0.0 hierarchy_viewport=22.0,374.0,252.0,72.0 row_start_y=374.0 footer_y=452.0 available_row_height=72.00 line_height=16.00 requested_page=1 page=1 page_count=2 first_visible=1 visible_count=1 hierarchy_rows=2 ground_index_valid=1 ground_index=0 ground_measured_lines=2.','HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=2097165 name=New Cube display=New Cube|[Hidden] label_lines=2 hidden=1 selected=0 page=1 page_count=2 row_index=1 first_visible=1 visible_count=1 available_row_height=72.00 line_height=16.00 natural_height=44.00 row_x=22.0 row_y=374.0 row_width=252.0 row_height=44.0 visible_line_capacity=2 formatter=bounded-text text_x=30.0 text_y=380.0 hitbox_uses_same_row_rect=1 clicked=0.','HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=1 page_count=2 can_previous=1 can_next=0 previous_rect=22.0,452.0,74.0,24.0 next_rect=200.0,452.0,74.0,24.0.')
        [IO.File]::AppendAllText($fixture,($pageZero -join "`r`n")+"`r`n",$encoding)
        $clicks = [Collections.Generic.List[string]]::new()
        function Send-HenkaBackgroundFramebufferClickAndWait {
            param($Handle,$FramebufferWidth,$FramebufferHeight,$FramebufferX,$FramebufferY,$StdoutPath,$Description)
            if ($Description -notmatch 'Navigating to Scene Objects page 2' -or
                [Math]::Abs($FramebufferX-237.0) -gt 0.01 -or [Math]::Abs($FramebufferY-464.0) -gt 0.01) {
                throw 'Reflow fixture pager must click the current product rectangle.'
            }
            $clicks.Add('next')
            [IO.File]::AppendAllText($StdoutPath,($pageOne -join "`r`n")+"`r`n",$encoding)
        }
        $argsForRow = @{
            Name='New Cube'; Entity='2097165'; Handle=[System.IntPtr]::Zero
            FramebufferWidth=1280; FramebufferHeight=720
            SceneObjects=[pscustomobject]@{X=8.0;Y=8.0;Width=280.0;Height=478.0}
            StdoutPath=$fixture; StartingOffset=$offset; TimeoutMilliseconds=100
        }
        $resolved = Find-HenkaSceneObjectsHiddenRowAfterHide @argsForRow
        if ($null -eq $resolved -or $resolved.Groups['entity'].Value -ne '2097165' -or
            $resolved.Groups['hidden'].Value -ne '1' -or $resolved.Groups['page'].Value -ne '1' -or
            $clicks.Count -ne 1) {
            throw 'Two-hidden-row reflow did not reach the actual hidden canonical Cube through the fresh pager.'
        }
        # Historical hidden row must not be accepted without fresh draw.
        $argsForRow.StartingOffset = (Get-Item -LiteralPath $fixture).Length
        if ($null -ne (Find-HenkaSceneObjectsHiddenRowAfterHide @argsForRow) -or $clicks.Count -ne 1) {
            throw 'Stale hidden row authorized selection without a post-hide draw.'
        }
        Write-Output '[pass] Hide-induced two-row reflow resolves the same hidden canonical entity on its fresh page and rejects stale evidence'
    }

    $rowAuthorityLogPath = Join-Path $temporaryRoot "scene-objects-row-authority.log"
    $rowAuthorityLog = @(
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready panel_x=0.0 panel_y=0.0 panel_width=320.0 panel_height=400.0 row_start_y=20.0 footer_y=366.0 available_row_height=346.0 line_height=20.0 requested_page=0 page=0 page_count=2 first_visible=0 visible_count=1 hierarchy_rows=2 ground_index_valid=1 ground_index=0 ground_measured_lines=2.",
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=2097153 name=New Cube display=New Cube [Hidden] label_lines=1 hidden=1 selected=0 page=0 page_count=2 row_index=0 first_visible=0 visible_count=1 available_row_height=30.0 line_height=20.0 natural_height=40.0 row_x=10.0 row_y=20.0 row_width=100.0 row_height=30.0 visible_line_capacity=1 formatter=hidden-one-line text_x=18.0 text_y=25.0 hitbox_uses_same_row_rect=1 clicked=0.",
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=0 page_count=2 can_previous=0 can_next=1 previous_rect=30.0,305.0,74.0,24.0 next_rect=184.0,305.0,74.0,24.0."
    ) -join "`r`n"
    [System.IO.File]::WriteAllText($rowAuthorityLogPath, $rowAuthorityLog + "`r`n", $encoding)
    $visibleRow = Find-HenkaSceneObjectsRowAuthorityThroughPager `
        -Name "New Cube" `
        -Entity "2097153" `
        -Handle ([System.IntPtr]::Zero) `
        -FramebufferWidth 1280 `
        -FramebufferHeight 720 `
        -SceneObjects ([PSCustomObject]@{ X = 0.0; Y = 0.0; Width = 320.0; Height = 400.0 }) `
        -StdoutPath $rowAuthorityLogPath
    if ($null -eq $visibleRow -or $visibleRow.Groups['entity'].Value -ne '2097153' -or
        $visibleRow.Groups['display'].Value -cne 'New Cube [Hidden]' -or
        $visibleRow.Groups['lines'].Value -ne '1' -or
        $visibleRow.Groups['sameRect'].Value -ne '1' -or
        $visibleRow.Groups['x'].Value -ne '10.0') {
        throw "The checker failed to correlate product row geometry with its layout when the pager record follows the row draw."
    }
    Write-Output "[pass] Visible row identity, hidden state, line count, and hitbox geometry are correlated to the current product page despite draw-order telemetry"

    # Single-page reflow can follow a previously paged list. The current
    # layout and row, not the historical pager, establish authority.
    $singlePagePath = Join-Path $temporaryRoot "scene-objects-single-after-paging.log"
    $singlePageLines = ($rowAuthorityLog -split "\r?\n") |
        Where-Object { $_ -notmatch 'scene_objects_pager' } |
        ForEach-Object { $_ -replace 'page_count=2','page_count=1' }
    $singlePageText = $rowAuthorityLog + [Environment]::NewLine +
        ($singlePageLines -join [Environment]::NewLine) + [Environment]::NewLine
    [System.IO.File]::WriteAllText($singlePagePath, $singlePageText, $encoding)
    $singlePageRow = Find-HenkaSceneObjectsRowAuthorityThroughPager -Name "New Cube" -Entity "2097153" `
        -Handle ([System.IntPtr]::Zero) -FramebufferWidth 1280 -FramebufferHeight 720 `
        -SceneObjects ([PSCustomObject]@{ X = 0.0; Y = 0.0; Width = 320.0; Height = 400.0 }) `
        -StdoutPath $singlePagePath
    if ($null -eq $singlePageRow -or $singlePageRow.Groups['pageCount'].Value -ne '1') {
        throw "A stale multipage pager prevented use of the current single-page row."
    }
    [System.IO.File]::WriteAllText($singlePagePath, $rowAuthorityLog + [Environment]::NewLine +
        $singlePageLines[0] + [Environment]::NewLine, $encoding)
    if ($null -ne (Find-HenkaSceneObjectsRowAuthorityThroughPager -Name "New Cube" -Entity "2097153" `
            -Handle ([System.IntPtr]::Zero) -FramebufferWidth 1280 -FramebufferHeight 720 `
            -SceneObjects ([PSCustomObject]@{ X = 0.0; Y = 0.0; Width = 320.0; Height = 400.0 }) `
            -StdoutPath $singlePagePath)) {
        throw "A stale row incorrectly authorized a selection after single-page reflow without a current draw."
    }
    Write-Output "[pass] Current single-page authority ignores historical pager and rejects pre-reflow rows"

    # Windows package logs are CRLF and may contain thousands of prior
    # diagnostics before the current layout. All LogIndex comparisons must
    # use the same normalized character coordinate system, not file-byte
    # offsets or raw CRLF character positions.
    $longPrefix = "Prior native diagnostic.`r`n" * 2400
    $longPagerPath = Join-Path $temporaryRoot "scene-objects-long-crlf-pager.log"
    [System.IO.File]::WriteAllText($longPagerPath, $longPrefix + $rowAuthorityLog + "`r`n", $encoding)
    $longLayout = Get-HenkaSceneObjectsLayoutReport -Path $longPagerPath
    $longLayoutMatch = Get-LastLogRegexMatch -Path $longPagerPath -Pattern '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready .+\.$'
    $longPager = Get-HenkaSceneObjectsPagerReport -Path $longPagerPath
    $longRow = Find-HenkaSceneObjectsRowAuthorityThroughPager -Name "New Cube" -Entity "2097153" `
        -Handle ([System.IntPtr]::Zero) -FramebufferWidth 1280 -FramebufferHeight 720 `
        -SceneObjects ([PSCustomObject]@{ X = 0.0; Y = 0.0; Width = 320.0; Height = 400.0 }) `
        -StdoutPath $longPagerPath
    if ($null -eq $longRow -or $longLayout.LogIndex -ne $longLayoutMatch.Index -or
        $longRow.Index -le $longLayout.LogIndex -or $longRow.Index -ge $longPager.LogIndex) {
        throw "A genuine current paged row was rejected after a long CRLF log prefix; layout and pager must share normalized indices."
    }
    [System.IO.File]::WriteAllText($longPagerPath, $longPrefix + $singlePageText.Replace("`r`n", "`n").Replace("`n", "`r`n"), $encoding)
    $longSingle = Find-HenkaSceneObjectsRowAuthorityThroughPager -Name "New Cube" -Entity "2097153" `
        -Handle ([System.IntPtr]::Zero) -FramebufferWidth 1280 -FramebufferHeight 720 `
        -SceneObjects ([PSCustomObject]@{ X = 0.0; Y = 0.0; Width = 320.0; Height = 400.0 }) `
        -StdoutPath $longPagerPath
    if ($null -eq $longSingle -or $longSingle.Groups['pageCount'].Value -ne '1') {
        throw "Long CRLF log rejected a fresh current single-page row."
    }
    $longUnselected = Get-HenkaSceneObjectsUnselectedVisibleRow -Path $longPagerPath `
        -ExcludedEntity "999" -AfterLogIndex ($longSingle.Index - 1)
    if ($null -eq $longUnselected -or $longUnselected.LogIndex -ne $longSingle.Index -or
        $null -ne (Get-HenkaSceneObjectsUnselectedVisibleRow -Path $longPagerPath `
            -ExcludedEntity "999" -AfterLogIndex $longSingle.Index)) {
        throw "A normalized current-row index was not honored by the unselected-row helper."
    }
    [System.IO.File]::AppendAllText($longPagerPath, "`r`n" + $singlePageLines[0] + "`r`n", $encoding)
    if ($null -ne (Find-HenkaSceneObjectsRowAuthorityThroughPager -Name "New Cube" -Entity "2097153" `
        -Handle ([System.IntPtr]::Zero) -FramebufferWidth 1280 -FramebufferHeight 720 `
        -SceneObjects ([PSCustomObject]@{ X = 0.0; Y = 0.0; Width = 320.0; Height = 400.0 }) `
        -StdoutPath $longPagerPath) -or
        $null -ne (Get-HenkaSceneObjectsUnselectedVisibleRow -Path $longPagerPath -ExcludedEntity "999")) {
        throw "A pre-reflow row authorized a click in a long CRLF log after the layout changed."
    }
    Write-Output "[pass] Long CRLF paged/single-page and unselected-row authority use normalized indices and reject stale draws"
    [System.IO.File]::WriteAllText($longPagerPath, "", $encoding)
    if ($null -ne (Get-HenkaSceneObjectsLayoutReport -Path $longPagerPath) -or
        $null -ne (Get-HenkaSceneObjectsUnselectedVisibleRow -Path $longPagerPath -ExcludedEntity "999")) {
        throw "An empty live log incorrectly supplied Scene Objects authority."
    }

    $staleRowLogPath = Join-Path $temporaryRoot "scene-objects-row-authority-stale.log"
    $staleRowLog = @(
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=2097153 name=New Cube display=New Cube [Hidden] label_lines=1 hidden=1 selected=0 page=0 page_count=2 row_index=0 first_visible=0 visible_count=1 available_row_height=30.0 line_height=20.0 natural_height=40.0 row_x=10.0 row_y=20.0 row_width=100.0 row_height=30.0 visible_line_capacity=1 formatter=hidden-one-line text_x=18.0 text_y=25.0 hitbox_uses_same_row_rect=1 clicked=0.",
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready panel_x=0.0 panel_y=0.0 panel_width=320.0 panel_height=400.0 row_start_y=20.0 footer_y=366.0 available_row_height=346.0 line_height=20.0 requested_page=0 page=0 page_count=2 first_visible=0 visible_count=1 hierarchy_rows=2 ground_index_valid=1 ground_index=0 ground_measured_lines=2.",
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=0 page_count=2 can_previous=0 can_next=1 previous_rect=30.0,305.0,74.0,24.0 next_rect=184.0,305.0,74.0,24.0."
    ) -join "`r`n"
    [System.IO.File]::WriteAllText($staleRowLogPath, $staleRowLog + "`r`n", $encoding)
    $staleRowPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=2097153 name=New Cube display=(?<display>[^\r\n]*) label_lines=(?<lines>\d+) hidden=(?<hidden>[01]) selected=(?<selected>[01]) page=(?<page>\d+) page_count=(?<pageCount>\d+) .+\.$'
    $staleRow = Get-LastLogRegexMatch -Path $staleRowLogPath -Pattern $staleRowPattern
    $stalePager = Get-HenkaSceneObjectsPagerReport -Path $staleRowLogPath
    if ($null -eq $staleRow -or $null -eq $stalePager -or
        (Test-HenkaSceneObjectsRowAuthorityCurrent -Path $staleRowLogPath -Row $staleRow -Pager $stalePager)) {
        throw "A prior row-draw record incorrectly satisfied a later Scene Objects layout generation."
    }
    Write-Output "[pass] A row report emitted before the latest layout is rejected as stale authority"

    $postResizeRowPath = Join-Path $temporaryRoot "scene-objects-post-resize-row.log"
    $postResizeRowRecord = "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=2097153 name=New Cube display=New Cube|- Hidden label_lines=2 hidden=1 selected=0 page=1 page_count=2 row_index=1 first_visible=1 visible_count=1 available_row_height=61.96 line_height=10.00 natural_height=32.00 row_x=30.0 row_y=243.0 row_width=228.0 row_height=32.0 visible_line_capacity=2 formatter=bounded-text text_x=38.0 text_y=249.0 hitbox_uses_same_row_rect=1 clicked=0."
    $postResizeRows = @(
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready panel_x=16.0 panel_y=16.0 panel_width=256.0 panel_height=323.0 row_start_y=243.0 footer_y=305.0 available_row_height=61.96 line_height=10.00 requested_page=1 page=1 page_count=2 first_visible=1 visible_count=1 hierarchy_rows=2 ground_index_valid=1 ground_index=0 ground_measured_lines=2.",
        $postResizeRowRecord,
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=1 page_count=2 can_previous=1 can_next=0 previous_rect=30.0,305.0,74.0,24.0 next_rect=184.0,305.0,74.0,24.0."
    ) -join "`r`n"
    [System.IO.File]::WriteAllText($postResizeRowPath, $postResizeRows + "`r`n", $encoding)
    $postResizeRow = Find-HenkaSceneObjectsRowAuthorityThroughPager `
        -Name "New Cube" `
        -Entity "2097153" `
        -Handle ([System.IntPtr]::Zero) `
        -FramebufferWidth 1280 `
        -FramebufferHeight 720 `
        -SceneObjects ([PSCustomObject]@{ X = 16.0; Y = 16.0; Width = 256.0; Height = 323.0 }) `
        -StdoutPath $postResizeRowPath
    if ($null -eq $postResizeRow) {
        throw "The row-derived compact-height regression fixture did not match the production telemetry format."
    }
    $recalculatedPanelHeight = Get-HenkaSceneObjectsOneLinePanelHeightFromRow `
        -Row $postResizeRow `
        -PanelY 16.0 `
        -CurrentPanelHeight 323.0 `
        -MinimumRowHeight 28.0 `
        -DesiredRowCapacity 30.0 `
        -FooterHeight 34.0 `
        -MinimumPanelHeight 180.0
    if ($null -eq $recalculatedPanelHeight -or [Math]::Abs($recalculatedPanelHeight - 291.0) -gt 0.01) {
        throw "The next divider target was not recalculated from the actual post-resize row y=243 and desired 30px row capacity."
    }
    Write-Output "[pass] Compact panel correction derives 291px from the post-resize row rather than stale pre-resize position"

    $visibleTwoLinePath = Join-Path $temporaryRoot "scene-objects-post-resize-visible-row.log"
    $visibleTwoLineRecords = $postResizeRows -replace 'hidden=1 selected=0', 'hidden=0 selected=0'
    [System.IO.File]::WriteAllText($visibleTwoLinePath, $visibleTwoLineRecords + "`r`n", $encoding)
    $visibleTwoLineRow = Find-HenkaSceneObjectsRowAuthorityThroughPager `
        -Name "New Cube" `
        -Entity "2097153" `
        -Handle ([System.IntPtr]::Zero) `
        -FramebufferWidth 1280 `
        -FramebufferHeight 720 `
        -SceneObjects ([PSCustomObject]@{ X = 16.0; Y = 16.0; Width = 256.0; Height = 323.0 }) `
        -StdoutPath $visibleTwoLinePath
    if ($null -ne (Get-HenkaSceneObjectsOneLinePanelHeightFromRow `
            -Row $visibleTwoLineRow -PanelY 16.0 -CurrentPanelHeight 323.0 `
            -MinimumRowHeight 28.0 -DesiredRowCapacity 30.0 -FooterHeight 34.0 `
            -MinimumPanelHeight 180.0)) {
        throw "A visible two-line row incorrectly authorized the hidden-row compact correction."
    }
    $alreadyCompactHeight = Get-HenkaSceneObjectsOneLinePanelHeightFromRow `
        -Row $postResizeRow -PanelY 16.0 -CurrentPanelHeight 291.0 `
        -MinimumRowHeight 28.0 -DesiredRowCapacity 30.0 -FooterHeight 34.0 `
        -MinimumPanelHeight 180.0
    if ($null -ne $alreadyCompactHeight) {
        throw "The bounded divider correction proposed a repeated target when the panel was already at that height."
    }
    Write-Output "[pass] Row-derived correction is limited to hidden two-line rows and cannot repeat an already-reached target"

    $transitionLogPath = Join-Path $temporaryRoot "scene-objects-pager-transition.log"
    [System.IO.File]::WriteAllText(
        $transitionLogPath,
        "HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=0 page_count=2 can_previous=0 can_next=1 previous_rect=30.0,305.0,74.0,24.0 next_rect=184.0,305.0,74.0,24.0.`r`n",
        $encoding)
    $startingPager = Get-HenkaSceneObjectsPagerReport -Path $transitionLogPath
    $script:observedPagerClick = $null
    $transitionPager = Move-HenkaSceneObjectsPagerThroughUi `
        -Pager $startingPager `
        -Direction 1 `
        -Handle ([System.IntPtr]::Zero) `
        -FramebufferWidth 1280 `
        -FramebufferHeight 720 `
        -SceneObjects ([PSCustomObject]@{ X = 0.0; Y = 0.0; Width = 320.0; Height = 400.0 }) `
        -StdoutPath $transitionLogPath
    if ($transitionPager -isnot [PSCustomObject] -or $transitionPager.Page -ne 1 -or
        $transitionPager.PageCount -ne 2 -or $null -eq $script:observedPagerClick -or
        $script:observedPagerClick.X -ne 221.0 -or $script:observedPagerClick.Y -ne 317.0) {
        throw "The pager transition leaked progress output into its return value or failed to click the product-reported control center."
    }
    Write-Output "[pass] Pager transition returns only the new page authority and clicks the reported control center"

    $script:scaleTestStdoutPath = Join-Path $temporaryRoot "scale-event-consumption.log"
    $script:scaleTestEmitCleanFrame = $true
    function Send-HenkaAutomationEvent {
        param(
            [Parameter(Mandatory = $true)][string]$EventPath,
            [Parameter(Mandatory = $true)][string]$EventLine
        )

        [System.IO.File]::AppendAllText($EventPath, $EventLine + [Environment]::NewLine, $encoding)
        $record = [System.IO.File]::ReadAllLines($EventPath).Length
        $parts = $EventLine.Split(' ', [StringSplitOptions]::RemoveEmptyEntries)
        if ($parts[0] -eq 'button') {
            $type = if ($parts[2] -eq 'up') { 'button-up' } else { 'button-down' }
            $button = $parts[1]
            $releaseConsumed = if ($type -eq 'button-up') { '1' } else { '0' }
        } else {
            $type = $parts[0]
            $button = 'none'
            $releaseConsumed = '0'
        }

        $inputRecord = "HENKA_AUTOMATION_DIAGNOSTIC input record=$record type=$type button=$button release_consumed=$releaseConsumed`r`n"
        [System.IO.File]::AppendAllText($script:scaleTestStdoutPath, $inputRecord, $encoding)
        if ($script:scaleTestEmitCleanFrame) {
            $cleanFrame = "HENKA_AUTOMATION_DIAGNOSTIC frame seq=$record phase=events-polled record_available=0 consumed_seq=$record release_consumed=0 input_faulted=0`r`n"
            [System.IO.File]::AppendAllText($script:scaleTestStdoutPath, $cleanFrame, $encoding)
        }
    }

    $scaleEventsPath = Join-Path $temporaryRoot "scale-event-consumption.events"
    [System.IO.File]::WriteAllText($scaleEventsPath, '', $encoding)
    [System.IO.File]::WriteAllText($script:scaleTestStdoutPath, '', $encoding)
    $released = Send-PackagedScaleEventAndWaitConsumed `
        -EventPath $scaleEventsPath `
        -StdoutPath $script:scaleTestStdoutPath `
        -EventLine 'button left up 12 20' `
        -ExpectedType 'button-up' `
        -ExpectedButton 'left' `
        -ExpectedReleaseConsumed '1' `
        -Description 'release telemetry regression'
    if ($released.Record -ne 1 -or
        -not (Select-String -LiteralPath $script:scaleTestStdoutPath -SimpleMatch 'input record=1 type=button-up button=left release_consumed=1' -Quiet) -or
        -not (Select-String -LiteralPath $script:scaleTestStdoutPath -SimpleMatch 'phase=events-polled record_available=0 consumed_seq=1 release_consumed=0 input_faulted=0' -Quiet)) {
        throw 'The packaged Scale event check did not distinguish consumed release telemetry from the subsequent clean-frame state.'
    }
    Write-Output '[pass] A consumed pointer release accepts its following clean frame with the one-shot release flag cleared'

    $script:scaleTestEmitCleanFrame = $false
    $cleanFrameWasRequired = $false
    try {
        $null = Send-PackagedScaleEventAndWaitConsumed `
            -EventPath $scaleEventsPath `
            -StdoutPath $script:scaleTestStdoutPath `
            -EventLine 'move 13 20' `
            -ExpectedType 'move' `
            -ExpectedButton 'none' `
            -ExpectedReleaseConsumed '0' `
            -Description 'missing clean-frame negative control'
    } catch {
        if ($_.Exception.Message -eq 'The packaged application did not finish a clean event frame after missing clean-frame negative control.') {
            $cleanFrameWasRequired = $true
        } else {
            throw
        }
    }
    if (-not $cleanFrameWasRequired) {
        throw 'The packaged Scale event check accepted consumed input without a subsequent clean product frame.'
    }
    Write-Output '[pass] Packaged Scale event check rejects input consumption without a following clean frame'
} finally {
    if (Test-Path -LiteralPath $temporaryRoot -PathType Container) {
        Remove-Item -LiteralPath $temporaryRoot -Recurse -Force
    }
}

# Actual red expanded New Cube trace: scrolling formerly changed semantic layout.
# Individual receipt parsing remains useful, but a single seek must reject reflow.
$scroll14 = 'HENKA_AUTOMATION_DIAGNOSTIC details-scroll frame=1022 point=(1246.0,394.0) content=1946.0 viewport=540.0 delta=48.0 offset=624.0->672.0 handled=1 authored=1 document=2'
$scroll15 = 'HENKA_AUTOMATION_DIAGNOSTIC details-scroll frame=1082 point=(1246.0,394.0) content=2048.0 viewport=540.0 delta=48.0 offset=672.0->720.0 handled=1 authored=1 document=2'
$state14 = Get-HenkaMeasuredDetailsScrollState -Line $scroll14 -Direction 1
$state15 = Get-HenkaMeasuredDetailsScrollState -Line $scroll15 -Direction 1
if (-not $state14.Advanced -or $state14.AtBoundary -or $state14.Maximum -ne 1406.0 -or
    -not $state15.Advanced -or $state15.Maximum -ne 1508.0 -or $state15.AtBoundary) {
    throw 'Measured Details progress failed to account for live reflow beyond the old fixed attempt count.'
}
$bottom = Get-HenkaMeasuredDetailsScrollState -Line ($scroll15.Replace('672.0->720.0','1488.0->1508.0')) -Direction 1
$top = Get-HenkaMeasuredDetailsScrollState -Line ($scroll15.Replace('delta=48.0','delta=-48.0').Replace('672.0->720.0','0.0->0.0')) -Direction -1
if (-not $bottom.AtBoundary -or -not $bottom.Advanced -or -not $top.AtBoundary -or $top.Advanced) {
    throw 'Measured Details boundary classification did not preserve the last valid row search.'
}
foreach ($line in @(
    $scroll15.Replace('handled=1','handled=0'),
    $scroll15.Replace('672.0->720.0','672.0->672.0'),
    $scroll15.Replace('672.0->720.0','672.0->1600.0'),
    $scroll15.Replace('delta=48.0','delta=-48.0'),
    $scroll15.Replace('viewport=540.0','viewport=0.0'),
    $scroll15.Replace('content=2048.0','content=NaN')
)) {
    $rejected = $false
    try { $null = Get-HenkaMeasuredDetailsScrollState -Line $line -Direction 1 } catch { $rejected = $true }
    if (-not $rejected) { throw 'Invalid/stalled Details scroll was admitted.' }
}
$reflowRejected = $false
try { $null = Get-HenkaMeasuredDetailsScrollState -Line $scroll15 -Direction 1 -Previous $state14 } catch {
    $reflowRejected = $_.Exception.Message -like 'Details scroll geometry changed without a semantic edit:*'
}
if (-not $reflowRejected) { throw 'Actual Red Details trace did not reject visibility-driven reflow.' }
$green14 = $scroll14.Replace('content=1946.0','content=2150.0')
$green15 = $scroll15.Replace('content=2048.0','content=2150.0')
$stable = Get-HenkaMeasuredDetailsScrollState -Line $green14 -Direction 1
$stable = Get-HenkaMeasuredDetailsScrollState -Line $green15 -Direction 1 -Previous $stable
if (-not $stable.Advanced -or $stable.Content -ne 2150.0) { throw 'Stable Details geometry rejected valid sequential input.' }
Write-Output '[pass] Actual Details reflow is rejected, stable receipt continuity and direction/bounds remain enforced.'


# Exercise the actual measured seeker rather than only its receipt parser.
# This fixture models a stable native flow and separately rejects a reflow; no product click is synthesized.
# Exact native application interaction is independently required by the
# packaged product gate.
& {
    $finder = $checkerAst.Find({
        param($node)
        $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and
            $node.Name -eq 'Find-HenkaPackagedDetailsControl'
    }, $true)
    if ($null -eq $finder) { throw 'Packaged Details seeker is missing.' }
    . ([scriptblock]::Create($finder.Extent.Text))
    $root = Join-Path ([IO.Path]::GetTempPath()) ('henka-details-seeker-' + [Guid]::NewGuid().ToString('N'))
    [IO.Directory]::CreateDirectory($root) | Out-Null
    try {
        $automationInputPath = Join-Path $root 'input.events'
        $stdoutPath = Join-Path $root 'stdout.log'
        $encoding = [Text.UTF8Encoding]::new($false)
        [IO.File]::WriteAllText($automationInputPath, '', $encoding)
        $rowPattern = '^HENKA_AUTOMATION_DIAGNOSTIC object_details_disclosure id=actions entity=17 .* expanded=0\.$'
        $row = 'HENKA_AUTOMATION_DIAGNOSTIC object_details_disclosure id=actions entity=17 x=846.0 y=484.0 width=295.0 height=28.0 expanded=0.'
        [IO.File]::WriteAllText($stdoutPath, $row + [Environment]::NewLine, $encoding)
        $start = Get-FileLengthSafe -Path $stdoutPath
        # This callback represents a synchronous deterministic fixture, not
        # a timeout waiver for the real product. Shared log-wait tests above
        # separately cover true partial writes and bounded waiting.
        function Wait-FileContainsAfterOffset {
            param($Path, $Pattern, $StartingOffset, $TimeoutMilliseconds)
            $bytes = [IO.File]::ReadAllBytes($Path)
            if ($bytes.Length -le $StartingOffset) { return $false }
            $text = [Text.Encoding]::UTF8.GetString($bytes, [int]$StartingOffset, $bytes.Length - [int]$StartingOffset)
            return [Regex]::IsMatch((Normalize-HenkaLogLineEndings -Text $text), $Pattern, [Text.RegularExpressions.RegexOptions]::Multiline)
        }
        $fixtureReflow = $false
        function Send-HenkaBackgroundFramebufferScroll {
            param($Handle, $FramebufferWidth, $FramebufferHeight, $FramebufferX, $FramebufferY, $WheelDelta)
            if ($WheelDelta -ne -1) { throw 'Unexpected fixture scroll direction.' }
            $nl = [Environment]::NewLine
            [IO.File]::AppendAllText($automationInputPath, 'move 1246 394' + $nl + 'wheel 0 -1' + $nl, $encoding)
            $record = [IO.File]::ReadAllLines($automationInputPath).Length
            $step = [int]($record / 2)
            if ($step -gt 17) { throw 'Measured seeker overshot the newly exposed row.' }
            $content = if ($fixtureReflow -and $step -le 14) { 1946 } else { 2048 }
            $before = ($step - 1) * 48
            $after = $step * 48
            $line = "HENKA_AUTOMATION_DIAGNOSTIC details-scroll frame=$record point=(1246.0,394.0) content=$content.0 viewport=540.0 delta=48.0 offset=$before.0->$after.0 handled=1 authored=1 document=2"
            [IO.File]::AppendAllText($stdoutPath, $line + $nl, $encoding)
            if ($step -eq 17) { [IO.File]::AppendAllText($stdoutPath, $row + $nl, $encoding) }
            [IO.File]::AppendAllText($stdoutPath, "input_frame_complete record=$record frame=$record" + $nl, $encoding)
        }
        $arguments = @{
            Handle = [IntPtr]::new(1); FramebufferWidth = 1280; FramebufferHeight = 720
            DetailsX = 830; DetailsY = 97; DetailsWidth = 435; DetailsHeight = 540
            StdoutPath = $stdoutPath; Pattern = $rowPattern; StartingOffset = $start
            Description = 'fixture Actions'
        }
        $result = Find-HenkaPackagedDetailsControl @arguments
        if (-not $result.Match.Success -or [IO.File]::ReadAllLines($automationInputPath).Length -ne 34) {
            throw 'Measured seeker reused the stale pre-selection row or stopped at the old 14-scroll budget.'
        }
        Write-Output '[pass] Packaged Details seeker rejects stale geometry and reaches stable content beyond 14 native scrolls.'
        # Same mocked native events, now with the actual previously observed
        # geometry change at event 15. No new semantic edit occurred.
        $fixtureReflow = $true
        [IO.File]::WriteAllText($automationInputPath, '', $encoding)
        [IO.File]::WriteAllText($stdoutPath, $row + [Environment]::NewLine, $encoding)
        $rejected = $false
        try { $null = Find-HenkaPackagedDetailsControl @arguments } catch {
            $rejected = $_.Exception.Message -like 'Details scroll geometry changed without a semantic edit:*'
        }
        if (-not $rejected -or [IO.File]::ReadAllLines($automationInputPath).Length -ne 30) {
            throw 'Measured seeker accepted reflow or rejected before its exact causal change.'
        }
        Write-Output '[pass] Packaged Details seeker rejects actual visibility-driven reflow on its exact causal input.'
    } finally {
        [IO.File]::Delete((Join-Path $root 'stdout.log'))
        [IO.File]::Delete((Join-Path $root 'input.events'))
        [IO.Directory]::Delete($root, $false)
    }
}

exit 0
