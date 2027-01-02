function Get-PackagedScaleGizmoReport {
    param(
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][uint32]$EntityId,
        [switch]$Component
    )

    $number = '[-+0-9.eE]+'
    $entity = [Regex]::Escape([string]$EntityId)
    $recordName = if ($Component) { 'component_scale_gizmo' } else { 'scale_gizmo' }
    $space = if ($Component) { '(?:World|Local|Normal)' } else { 'Local' }
    $pattern = '^HENKA_AUTOMATION_DIAGNOSTIC ' + $recordName + ' entity=' + $entity +
        ' mode=Scale space=' + $space + ' viewport=(?<vx>' + $number + '),(?<vy>' + $number +
        '),(?<vw>' + $number + '),(?<vh>' + $number + ') center=(?<cx>' + $number +
        '),(?<cy>' + $number + ') dead_zone=' + $number + ' scale=(?<sx>' + $number +
        '),(?<sy>' + $number + '),(?<sz>' + $number +
        ') axis_x=(?<x_visible>[01]),(?<x1>' + $number + '),(?<y1>' + $number +
        '),(?<x2>' + $number + '),(?<y2>' + $number +
        ') axis_y=(?<y_visible>[01]),(?<x3>' + $number + '),(?<y3>' + $number +
        '),(?<x4>' + $number + '),(?<y4>' + $number +
        ') axis_z=(?<z_visible>[01]),(?<x5>' + $number + '),(?<y5>' + $number +
        '),(?<x6>' + $number + '),(?<y6>' + $number + ') uniform=(?<uniform_available>[01]),(?<ux>' + $number + '),(?<uy>' + $number + '),(?<uhw>' + $number + '),(?<uhh>' + $number + ')$'
    $match = Get-LastLogRegexMatch -Path $StdoutPath -Pattern $pattern
    if ($null -eq $match) {
        return $null
    }

    $parse = {
        param([string]$Name)
        return [double]::Parse(
            $match.Groups[$Name].Value,
            [Globalization.NumberStyles]::Float,
            [Globalization.CultureInfo]::InvariantCulture)
    }
    return [pscustomobject]@{
        Entity = $EntityId
        ViewportX = & $parse 'vx'
        ViewportY = & $parse 'vy'
        ViewportWidth = & $parse 'vw'
        ViewportHeight = & $parse 'vh'
        CenterX = & $parse 'cx'
        CenterY = & $parse 'cy'
        UniformAvailable = $match.Groups['uniform_available'].Value -eq '1'
        UniformX = & $parse 'ux'
        UniformY = & $parse 'uy'
        UniformHalfWidth = & $parse 'uhw'
        UniformHalfHeight = & $parse 'uhh'
        ScaleX = & $parse 'sx'
        ScaleY = & $parse 'sy'
        ScaleZ = & $parse 'sz'
        Axes = @{
            X = [pscustomobject]@{ Visible = $match.Groups['x_visible'].Value -eq '1'; X1 = (& $parse 'x1'); Y1 = (& $parse 'y1'); X2 = (& $parse 'x2'); Y2 = (& $parse 'y2') }
            Y = [pscustomobject]@{ Visible = $match.Groups['y_visible'].Value -eq '1'; X1 = (& $parse 'x3'); Y1 = (& $parse 'y3'); X2 = (& $parse 'x4'); Y2 = (& $parse 'y4') }
            Z = [pscustomobject]@{ Visible = $match.Groups['z_visible'].Value -eq '1'; X1 = (& $parse 'x5'); Y1 = (& $parse 'y5'); X2 = (& $parse 'x6'); Y2 = (& $parse 'y6') }
        }
    }
}

function Test-PackagedScaleUniformTarget {
    param([Parameter(Mandatory = $true)]$Report)
    if (-not $Report.UniformAvailable) { return $false }
    $values = @($Report.UniformX, $Report.UniformY, $Report.UniformHalfWidth,
        $Report.UniformHalfHeight, $Report.ViewportX, $Report.ViewportY,
        $Report.ViewportWidth, $Report.ViewportHeight)
    foreach ($value in $values) {
        if ([double]::IsNaN([double]$value) -or [double]::IsInfinity([double]$value)) { return $false }
    }
    return ($Report.UniformHalfWidth -gt 0 -and $Report.UniformHalfHeight -gt 0 -and
        $Report.ViewportWidth -gt 0 -and $Report.ViewportHeight -gt 0 -and
        ($Report.UniformX - $Report.UniformHalfWidth) -ge $Report.ViewportX -and
        ($Report.UniformY - $Report.UniformHalfHeight) -ge $Report.ViewportY -and
        ($Report.UniformX + $Report.UniformHalfWidth) -le ($Report.ViewportX + $Report.ViewportWidth) -and
        ($Report.UniformY + $Report.UniformHalfHeight) -le ($Report.ViewportY + $Report.ViewportHeight))
}

function Get-PackagedComponentScaleState {
    param(
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][uint32]$EntityId,
        [Parameter(Mandatory = $true)][ValidateSet('ready','started','preview','committed','unchanged')][string]$Status,
        [Parameter(Mandatory = $true)][ValidateSet('None','Uniform','X','Y','Z')][string]$Axis,
        [Parameter(Mandatory = $true)][long]$StartingOffset
    )
    $number = '[-+0-9.eE]+'
    $pattern = '^HENKA_AUTOMATION_DIAGNOSTIC component_scale_state status=' + $Status +
        ' entity=' + [Regex]::Escape([string]$EntityId) + ' axis=' + $Axis +
        ' active=(?<active>[0-9]+) selected=(?<selected>[0-9]+) revision=(?<revision>[0-9]+)' +
        ' source=(?<source>[0-9a-f]{16}) display=(?<display>[0-9a-f]{16}) owner=(?<owner>[0-9a-f]{80})' +
        ' extent=(?<ex>' + $number + '),(?<ey>' + $number + '),(?<ez>' + $number + ')$'
    if (-not (Wait-FileContainsAfterOffset -Path $StdoutPath -Pattern $pattern `
            -StartingOffset $StartingOffset -TimeoutMilliseconds 5000)) {
        throw "Missing fresh component Scale $Status telemetry for entity $EntityId axis $Axis."
    }
    $match=Get-LastLogRegexMatch -Path $StdoutPath -Pattern $pattern
    if ($null -eq $match) { throw 'Component Scale diagnostic disappeared.' }
    $culture=[Globalization.CultureInfo]::InvariantCulture
    return [pscustomobject]@{
        Entity=$EntityId; Active=[uint32]$match.Groups['active'].Value
        Selected=[int]$match.Groups['selected'].Value; Revision=[uint64]$match.Groups['revision'].Value
        Source=$match.Groups['source'].Value; Display=$match.Groups['display'].Value
        Owner=$match.Groups['owner'].Value
        ExtentX=[double]::Parse($match.Groups['ex'].Value,$culture)
        ExtentY=[double]::Parse($match.Groups['ey'].Value,$culture)
        ExtentZ=[double]::Parse($match.Groups['ez'].Value,$culture)
    }
}

function Assert-PackagedComponentScaleState {
    param(
        [Parameter(Mandatory = $true)]$Before,
        [Parameter(Mandatory = $true)]$After,
        [Parameter(Mandatory = $true)][uint32]$FaceId,
        [Parameter(Mandatory = $true)][ValidateSet('Uniform','X','Y','Z')][string]$Axis,
        [Parameter(Mandatory = $true)][ValidateSet('unchanged','preview','committed')][string]$Stage
    )
    if ($Before.Entity -ne $After.Entity -or $Before.Active -ne $FaceId -or
        $After.Active -ne $FaceId -or $Before.Selected -ne 1 -or $After.Selected -ne 1 -or
        $Before.Owner -cne $After.Owner -or
        $Before.Source -eq '0000000000000000' -or $After.Source -eq '0000000000000000' -or
        $After.Display -eq '0000000000000000' -or $Before.Source -cne $Before.Display) {
        throw "Component Scale $Stage lost exact selection/source/owner authority."
    }
    if ($Stage -eq 'unchanged') {
        if ($After.Revision -ne $Before.Revision -or $After.Source -cne $Before.Source -or
            $After.Display -cne $Before.Display) { throw 'Zero-motion Scale mutated source or history.' }
    }
    elseif ($Stage -eq 'preview') {
        if ($After.Revision -ne $Before.Revision -or $After.Source -cne $Before.Source -or
            $After.Display -ceq $Before.Display) { throw 'Scale preview did not exclusively change displayed geometry.' }
    }
    else {
        if ($After.Revision -ne ($Before.Revision + 1L) -or $After.Source -ceq $Before.Source -or
            $After.Display -cne $After.Source) { throw 'Scale release failed the one-revision committed-source contract.' }
    }
    foreach ($component in @('X','Y','Z')) {
        $name='Extent'+$component
        $old=[double]$Before.$name; $new=[double]$After.$name
        if ([double]::IsNaN($old) -or [double]::IsInfinity($old) -or
            [double]::IsNaN($new) -or [double]::IsInfinity($new)) { throw 'Invalid actual face extent.' }
        $tolerance=[Math]::Max(0.0001,[Math]::Abs($old)*0.0001)
        if ($Stage -eq 'unchanged' -or $component -ne $Axis) {
            if ([Math]::Abs($new-$old) -gt $tolerance) { throw "Scale unexpectedly changed actual $component face extent." }
        }
        elseif ($new -le ($old+$tolerance)) { throw "Scale did not enlarge actual $Axis face extent." }
    }
}

function Get-PackagedScaleFacePickPattern {
    param(
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][uint32]$EntityId,
        [Parameter(Mandatory = $true)][uint32]$FaceId,
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight
    )

    # A selected entity need not be visible on the current hierarchy page.
    # Use the same fresh product-owned pager and row authority as the other
    # packaged Scene Objects interactions; never accept historical row state.
    $layout = Get-HenkaSceneObjectsLayoutReport -Path $StdoutPath
    if ($null -eq $layout) {
        throw "The product did not report a current Scene Objects layout before the face pick."
    }
    $selectedObjectRow = Find-HenkaSceneObjectsRowAuthorityThroughPager `
        -Entity ([string]$EntityId) -Handle $Handle `
        -FramebufferWidth $FramebufferWidth -FramebufferHeight $FramebufferHeight `
        -SceneObjects $layout.Panel -StdoutPath $StdoutPath
    if ($null -eq $selectedObjectRow -or
        $selectedObjectRow.Groups['entity'].Value -ne [string]$EntityId -or
        $selectedObjectRow.Groups['selected'].Value -ne '1' -or
        $selectedObjectRow.Groups['hidden'].Value -ne '0') {
        throw "The product did not report a selected product object row for entity $EntityId before the face pick."
    }

    $objectName = $selectedObjectRow.Groups['name'].Value
    if ([string]::IsNullOrWhiteSpace($objectName)) {
        throw "The product reported no canonical object name for selected entity $EntityId."
    }

    $escapedName = [Regex]::Escape($objectName)
    $face = [Regex]::Escape([string]$FaceId)
    return '^Native authoring component picked: name=' + $escapedName +
        ' visual=' + $escapedName + ' mode=face active=' + $face +
        ' selected=1 source_state=HENKA_NATIVE_EDITABLE_SOURCE\.$'
}

function Convert-PackagedScaleFramebufferPoint {
    param(
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight,
        [Parameter(Mandatory = $true)][double]$X,
        [Parameter(Mandatory = $true)][double]$Y
    )

    $window = Get-HenkaAutomationWindowGeometry -Handle $Handle
    return Convert-HenkaFramebufferPointToWindowPoint `
        -FramebufferWidth $FramebufferWidth `
        -FramebufferHeight $FramebufferHeight `
        -WindowWidth $window.ClientWidth `
        -WindowHeight $window.ClientHeight `
        -FramebufferX $X `
        -FramebufferY $Y
}

function Assert-PackagedScaleComponentChange {
    param(
        [Parameter(Mandatory = $true)]$Before,
        [Parameter(Mandatory = $true)]$After,
        [Parameter(Mandatory = $true)][ValidateSet('X', 'Y', 'Z')][string]$Axis
    )

    $tolerance = 0.0001
    foreach ($component in @('X', 'Y', 'Z')) {
        $propertyName = 'Scale' + $component
        $beforeValue = [double]$Before.$propertyName
        $afterValue = [double]$After.$propertyName
        $delta = [Math]::Abs($afterValue - $beforeValue)
        if ($component -eq $Axis) {
            if ($delta -le $tolerance) {
                throw "The real packaged $Axis-axis scale drag did not change the selected object's $Axis scale component."
            }
        }
        elseif ($delta -gt $tolerance) {
            throw "The real packaged $Axis-axis scale drag unexpectedly changed the $component scale component."
        }
    }
}

function Send-PackagedScaleEventAndWaitConsumed {
    param(
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][string]$EventLine,
        [Parameter(Mandatory = $true)]
        [ValidateSet('move', 'button-down', 'button-up', 'key-down', 'key-up')]
        [string]$ExpectedType,
        [Parameter(Mandatory = $true)]
        [ValidateSet('none', 'left', 'right', 'middle')]
        [string]$ExpectedButton,
        [Parameter(Mandatory = $true)]
        [ValidateSet('0', '1')]
        [string]$ExpectedReleaseConsumed,
        [Parameter(Mandatory = $true)][string]$Description
    )

    $record = [long][IO.File]::ReadAllLines($EventPath).Length + 1L
    $logOffset = Get-FileLengthSafe -Path $StdoutPath
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine $EventLine

    $inputPattern = 'HENKA_AUTOMATION_DIAGNOSTIC input record={0} type={1} button={2} release_consumed={3}' -f `
        $record, $ExpectedType, $ExpectedButton, $ExpectedReleaseConsumed
    if (-not (Wait-FileContainsAfterOffset `
            -Path $StdoutPath -Pattern $inputPattern -StartingOffset $logOffset -TimeoutMilliseconds 5000)) {
        throw "The packaged application did not consume the $ExpectedType input for $Description."
    }

    $framePattern = 'HENKA_AUTOMATION_DIAGNOSTIC frame seq=[0-9]+ phase=events-polled record_available=0 consumed_seq={0} release_consumed=0 input_faulted=0' -f `
        $record
    if (-not (Wait-FileContainsAfterOffset `
            -Path $StdoutPath -Pattern $framePattern -StartingOffset $logOffset -TimeoutMilliseconds 5000)) {
        throw "The packaged application did not finish a clean event frame after $Description."
    }

    return [pscustomobject]@{
        Record = $record
        LogOffset = $logOffset
    }
}

function Send-PackagedScaleUiClick {
    param(
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight,
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][double]$FramebufferX,
        [Parameter(Mandatory = $true)][double]$FramebufferY,
        [Parameter(Mandatory = $true)][string]$Description
    )

    $point = Convert-PackagedScaleFramebufferPoint `
        -Handle $Handle `
        -FramebufferWidth $FramebufferWidth `
        -FramebufferHeight $FramebufferHeight `
        -X $FramebufferX `
        -Y $FramebufferY
    Assert-HenkaAutomationBackground -Handle $Handle
    $x = Format-HenkaAutomationFloat -Value $point.X
    $y = Format-HenkaAutomationFloat -Value $point.Y
    $move = Send-PackagedScaleEventAndWaitConsumed `
        -EventPath $EventPath -StdoutPath $StdoutPath `
        -EventLine ("move {0} {1}" -f $x, $y) `
        -ExpectedType 'move' -ExpectedButton 'none' -ExpectedReleaseConsumed '0' `
        -Description "$Description pointer move"
    $down = Send-PackagedScaleEventAndWaitConsumed `
        -EventPath $EventPath -StdoutPath $StdoutPath `
        -EventLine ("button left down {0} {1}" -f $x, $y) `
        -ExpectedType 'button-down' -ExpectedButton 'left' -ExpectedReleaseConsumed '0' `
        -Description "$Description pointer press"
    $up = Send-PackagedScaleEventAndWaitConsumed `
        -EventPath $EventPath -StdoutPath $StdoutPath `
        -EventLine ("button left up {0} {1}" -f $x, $y) `
        -ExpectedType 'button-up' -ExpectedButton 'left' -ExpectedReleaseConsumed '1' `
        -Description "$Description pointer release"
    if ($down.Record -ne ($move.Record + 1L) -or $up.Record -ne ($down.Record + 1L)) {
        throw "The packaged $Description click input sequence was interleaved or reordered."
    }
}

function Invoke-PackagedScaleToolbarClick {
    param(
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight,
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][hashtable]$Fields,
        [Parameter(Mandatory = $true)][string]$ControlName,
        [Parameter(Mandatory = $true)][string]$Description
    )

    $rect = Get-HenkaModelingToolbarRect -Fields $Fields -Name $ControlName
    Assert-HenkaAutomationFramebufferRect `
        -Name $Description `
        -FramebufferWidth $FramebufferWidth `
        -FramebufferHeight $FramebufferHeight `
        -X $rect.X -Y $rect.Y -Width $rect.Width -Height $rect.Height
    if ($rect.Width -le 0.0 -or $rect.Height -le 0.0) {
        throw "The product reported no reachable geometry for $Description."
    }

    $logOffset = Get-FileLengthSafe -Path $StdoutPath
    Send-PackagedScaleUiClick `
        -Handle $Handle `
        -FramebufferWidth $FramebufferWidth `
        -FramebufferHeight $FramebufferHeight `
        -EventPath $EventPath `
        -StdoutPath $StdoutPath `
        -FramebufferX ($rect.X + ($rect.Width * 0.5)) `
        -FramebufferY ($rect.Y + ($rect.Height * 0.5)) `
        -Description $Description
    if (-not (Wait-FileContainsAfterOffset `
            -Path $StdoutPath `
            -Pattern 'HENKA_AUTOMATION_DIAGNOSTIC modeling_toolbar ' `
            -StartingOffset $logOffset `
            -TimeoutMilliseconds 5000)) {
        throw "The product emitted no updated toolbar state after $Description."
    }
    return Get-HenkaModelingToolbarFields -Path $StdoutPath
}

# Match the authoritative field tokens, not their position at the end of a
# line. Keep options_only's current binary contract and allow additional
# diagnostic fields without accepting duplicated/conflicting state fields.
function Get-PackagedScaleToolbarSelectionPattern {
    param(
        [Parameter(Mandatory = $true)][ValidateSet('Vertex','Face')][string]$Mode,
        [Parameter(Mandatory = $true)][uint32]$Selected,
        [ValidateSet('Select','Move','Rotate','Scale')][string]$Transform
    )
    $token = '[A-Za-z][A-Za-z0-9_]*=[^ \t\r\n]+'
    $preceding = '(?:' + $token + '[ \t]+)*'
    $pattern = '^HENKA_AUTOMATION_DIAGNOSTIC modeling_toolbar '
    $expected = [ordered]@{
        authoring = '1'
        mode = [Regex]::Escape($Mode)
        selected = $Selected.ToString([Globalization.CultureInfo]::InvariantCulture)
        options_only = '[01]'
    }
    if (-not [string]::IsNullOrEmpty($Transform)) {
        $expected['transform'] = [Regex]::Escape($Transform)
    }
    foreach ($name in $expected.Keys) {
        # Every required field must appear once with the entire expected value.
        $pattern += '(?=' + $preceding + $name + '=' + $expected[$name] + '(?:[ \t]|$))'
        $pattern += '(?!' + $preceding + $name + '=[^ \t\r\n]+[ \t]+' + $preceding + $name + '=)'
    }
    return $pattern + $token + '(?:[ \t]+' + $token + ')*$'
}

function Invoke-PackagedScaleGizmoWorkflow {
    param(
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight,
        [Parameter(Mandatory = $true)][uint32]$EntityId,
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][uint32]$FaceId,
        [Parameter(Mandatory = $true)][string]$BeforeScreenshotPath,
        [Parameter(Mandatory = $true)][string]$AfterScreenshotPath
    )

    $entity = [Regex]::Escape([string]$EntityId)
    $number = '[-+0-9.eE]+'
    $toolbar = Get-HenkaModelingToolbarFields -Path $StdoutPath
    if ($null -eq $toolbar) {
        throw 'The product did not report current modeling-toolbar geometry before scale-gizmo validation.'
    }

    if ($toolbar.authoring -ne '1' -or $toolbar.mode -ne 'Face') {
        throw "Scale gizmo proof requires the product-native editable Cube in Face mode (authoring=$($toolbar.authoring), mode=$($toolbar.mode))."
    }

    if ([int]$toolbar.selected -lt 1) {
        # Establish current selected-object row authority first. Then obtain
        # a fresh projected face after any required page-navigation input.
        $pickPattern = Get-PackagedScaleFacePickPattern `
            -StdoutPath $StdoutPath `
            -EntityId $EntityId -FaceId $FaceId `
            -Handle $Handle -FramebufferWidth $FramebufferWidth -FramebufferHeight $FramebufferHeight
        $faceFrameInitialRecord = [long][IO.File]::ReadAllLines($EventPath).Length
        $faceFrameLogOffset = Get-FileLengthSafe -Path $StdoutPath
        $faceKeyDown = Send-PackagedScaleEventAndWaitConsumed `
            -EventPath $EventPath -StdoutPath $StdoutPath `
            -EventLine 'key F down' `
            -ExpectedType 'key-down' -ExpectedButton 'none' -ExpectedReleaseConsumed '0' `
            -Description 'F key-down for live Cube face projection'
        $faceKeyUp = Send-PackagedScaleEventAndWaitConsumed `
            -EventPath $EventPath -StdoutPath $StdoutPath `
            -EventLine 'key F up' `
            -ExpectedType 'key-up' -ExpectedButton 'none' -ExpectedReleaseConsumed '0' `
            -Description 'F key-up for live Cube face projection'
        if ($faceKeyDown.Record -ne ($faceFrameInitialRecord + 1L) -or
            $faceKeyUp.Record -ne ($faceKeyDown.Record + 1L)) {
            throw 'The face-projection key sequence was interleaved or reordered.'
        }
        $faceFrameExpectedReleaseRecord = $faceKeyUp.Record
        $faceProjectionPattern = '^HENKA_AUTOMATION_DIAGNOSTIC face_projection id=' + $FaceId +
            ' status=projected local_x=[^ ]+ local_y=[^ ]+ local_z=[^ ]+ framebuffer_x=(?<x>-?[0-9]+(?:\.[0-9]+)?) framebuffer_y=(?<y>-?[0-9]+(?:\.[0-9]+)?) depth=(?<depth>-?[0-9]+(?:\.[0-9]+)?) viewport=(?<vx>[0-9]+),(?<vy>[0-9]+),(?<vw>[0-9]+),(?<vh>[0-9]+)'
        if (-not (Wait-FileContainsAfterOffset `
                -Path $StdoutPath -Pattern $faceProjectionPattern -StartingOffset $faceFrameLogOffset -TimeoutMilliseconds 3000)) {
            throw "The product did not project live Cube face $FaceId through its face-diagnostic path."
        }
        $faceProjection = Get-LastLogRegexMatch -Path $StdoutPath -Pattern $faceProjectionPattern
        $culture = [Globalization.CultureInfo]::InvariantCulture
        $faceX = [double]::Parse($faceProjection.Groups['x'].Value, [Globalization.NumberStyles]::Float, $culture)
        $faceY = [double]::Parse($faceProjection.Groups['y'].Value, [Globalization.NumberStyles]::Float, $culture)
        $faceDepth = [double]::Parse($faceProjection.Groups['depth'].Value, [Globalization.NumberStyles]::Float, $culture)
        $faceViewport = [pscustomobject]@{
            X = [double]$faceProjection.Groups['vx'].Value
            Y = [double]$faceProjection.Groups['vy'].Value
            Width = [double]$faceProjection.Groups['vw'].Value
            Height = [double]$faceProjection.Groups['vh'].Value
        }
        Assert-HenkaAutomationFramebufferRect `
            -Name 'Product-projected Cube face viewport' `
            -FramebufferWidth $FramebufferWidth `
            -FramebufferHeight $FramebufferHeight `
            -X $faceViewport.X -Y $faceViewport.Y -Width $faceViewport.Width -Height $faceViewport.Height
        if ($faceX -lt $faceViewport.X -or $faceX -ge ($faceViewport.X + $faceViewport.Width) -or
            $faceY -lt $faceViewport.Y -or $faceY -ge ($faceViewport.Y + $faceViewport.Height) -or
            $faceDepth -lt 0.0 -or $faceDepth -gt 1.0) {
            throw "The product-projected Cube face lies outside the active viewport or behind the camera (depth=$faceDepth)."
        }
        $pickOffset = Get-FileLengthSafe -Path $StdoutPath
        Send-PackagedScaleUiClick `
            -Handle $Handle `
            -FramebufferWidth $FramebufferWidth `
            -FramebufferHeight $FramebufferHeight `
            -EventPath $EventPath `
            -StdoutPath $StdoutPath `
            -FramebufferX $faceX `
            -FramebufferY $faceY `
            -Description "production ray-picker click on Cube face $FaceId"
        if (-not (Wait-FileContainsAfterOffset `
                -Path $StdoutPath -Pattern $pickPattern -StartingOffset $pickOffset -TimeoutMilliseconds 5000)) {
            throw "The real Scene View picker did not select Cube face $FaceId from its product-projected position."
        }
        if (-not (Wait-FileContainsAfterOffset `
                -Path $StdoutPath `
                -Pattern (Get-PackagedScaleToolbarSelectionPattern -Mode Face -Selected 1) `
                -StartingOffset $pickOffset `
                -TimeoutMilliseconds 5000)) {
            throw 'The product toolbar did not reflect the newly selected Cube face as authoritative component state.'
        }
        $toolbar = Get-HenkaModelingToolbarFields -Path $StdoutPath
        if ($null -eq $toolbar -or $toolbar.authoring -ne '1' -or $toolbar.mode -ne 'Face' -or [int]$toolbar.selected -ne 1) {
            throw 'The authoritative toolbar state did not confirm exactly one selected Cube face.'
        }
        Write-Output ("[pass] Product-projected Cube face {0} was selected through the normal Scene View ray picker" -f $FaceId)
    }

    if ($toolbar.transform -ne 'Scale') {
        $toolbar = Invoke-PackagedScaleToolbarClick `
            -Handle $Handle `
            -FramebufferWidth $FramebufferWidth `
            -FramebufferHeight $FramebufferHeight `
            -EventPath $EventPath `
            -StdoutPath $StdoutPath `
            -Fields $toolbar `
            -ControlName 'scale' `
            -Description 'modeling-toolbar Scale control'
        if ($null -eq $toolbar -or $toolbar.transform -ne 'Scale') {
            throw 'The product received the Scale toolbar interaction but did not enter authoritative Scale mode.'
        }
    }

    $initialOptionsExpanded = $toolbar.options_expanded
    $initialSnapEnabled = $toolbar.snap_enabled
    if ($initialSnapEnabled -notin @('0', '1') -or $initialOptionsExpanded -notin @('0', '1')) {
        throw 'The product did not report valid initial Options and Snap state.'
    }
    $scalePattern = '^HENKA_AUTOMATION_DIAGNOSTIC component_scale_gizmo entity=' + $entity + ' mode=Scale space='
    $report = $null
    $deadline = (Get-Date).AddSeconds(5)
    while ($null -eq $report -and (Get-Date) -lt $deadline) {
        $report = Get-PackagedScaleGizmoReport -StdoutPath $StdoutPath -EntityId $EntityId -Component
        if ($null -eq $report) { Start-Sleep -Milliseconds 100 }
    }
    if ($null -eq $report) {
        throw "The product did not expose selected-component Scale gizmo geometry for the product-native entity $EntityId."
    }

    Assert-HenkaAutomationBackground -Handle $Handle
    Save-WindowScreenshot `
        -Handle $Handle `
        -Path $BeforeScreenshotPath `
        -Description 'Packaged product-native Scale gizmo before axis edits'

    if ($initialSnapEnabled -eq '1') {
        if ($initialOptionsExpanded -eq '0') {
            $toolbar = Invoke-PackagedScaleToolbarClick `
                -Handle $Handle `
                -FramebufferWidth $FramebufferWidth `
                -FramebufferHeight $FramebufferHeight `
                -EventPath $EventPath `
                -StdoutPath $StdoutPath `
                -Fields $toolbar `
                -ControlName 'options' `
                -Description 'modeling-toolbar Options disclosure'
            if ($toolbar.options_expanded -ne '1') {
                throw 'The visible Options disclosure did not open before changing Snap.'
            }
        }
        $toolbar = Invoke-PackagedScaleToolbarClick `
            -Handle $Handle `
            -FramebufferWidth $FramebufferWidth `
            -FramebufferHeight $FramebufferHeight `
            -EventPath $EventPath `
            -StdoutPath $StdoutPath `
            -Fields $toolbar `
            -ControlName 'snap' `
            -Description 'modeling-toolbar Snap control'
        if ($toolbar.snap_enabled -ne '0') {
            throw 'The visible Snap control did not turn snapping off for isolated Scale-axis proof.'
        }
        if ($initialOptionsExpanded -eq '0') {
            $toolbar = Invoke-PackagedScaleToolbarClick `
                -Handle $Handle `
                -FramebufferWidth $FramebufferWidth `
                -FramebufferHeight $FramebufferHeight `
                -EventPath $EventPath `
                -StdoutPath $StdoutPath `
                -Fields $toolbar `
                -ControlName 'options' `
                -Description 'modeling-toolbar Options collapse'
            if ($toolbar.options_expanded -ne '0') {
                throw 'The Options disclosure did not return to its original collapsed state.'
            }
        }
    }

    # First prove actual selected-face geometry. A planar face has no extent
    # along its normal, so require all meaningful axes (at least two) rather
    # than falsely demanding that the normal-axis scale alter its vertices.
    # Prior Transform Inspector Apply can move the selected face outside
    # the viewport while preserving selection. Frame it through the actual
    # product F action after toolbar layout changes, even if already selected.
    $reframeOffset = Get-FileLengthSafe -Path $StdoutPath
    $reframeDown = Send-PackagedScaleEventAndWaitConsumed `
        -EventPath $EventPath -StdoutPath $StdoutPath -EventLine 'key F down' `
        -ExpectedType 'key-down' -ExpectedButton 'none' -ExpectedReleaseConsumed '0' `
        -Description 'F key-down to frame the current component Scale target'
    $reframeUp = Send-PackagedScaleEventAndWaitConsumed `
        -EventPath $EventPath -StdoutPath $StdoutPath -EventLine 'key F up' `
        -ExpectedType 'key-up' -ExpectedButton 'none' -ExpectedReleaseConsumed '0' `
        -Description 'F key-up to frame the current component Scale target'
    if ($reframeUp.Record -ne ($reframeDown.Record + 1L)) { throw 'Component reframe input was interleaved.' }
    $completePattern = 'HENKA_AUTOMATION_DIAGNOSTIC input_frame_complete record={0} frame=[0-9]+' -f $reframeUp.Record
    if (-not (Wait-FileContainsAfterOffset -Path $StdoutPath -Pattern $completePattern `
            -StartingOffset $reframeOffset -TimeoutMilliseconds 5000) -or
        -not (Wait-FileContainsAfterOffset -Path $StdoutPath -Pattern $scalePattern `
            -StartingOffset $reframeOffset -TimeoutMilliseconds 5000)) {
        throw 'Selected-component Scale did not provide fresh gizmo geometry after actual F framing.'
    }
    $ready=Get-PackagedComponentScaleState -StdoutPath $StdoutPath -EntityId $EntityId `
        -Status ready -Axis None -StartingOffset $reframeOffset
    if ($ready.Active -ne $FaceId -or $ready.Selected -ne 1) {
        throw 'Framed component Scale target did not retain the required exact face identity.'
    }
    $report=Get-PackagedScaleGizmoReport -StdoutPath $StdoutPath -EntityId $EntityId -Component
    if ($null -eq $report -or -not (Test-PackagedScaleUniformTarget -Report $report)) {
        throw 'Selected-component Scale has no visible, pointer-available uniform handle after framing.'
    }
    $zeroOffset=Get-FileLengthSafe -Path $StdoutPath
    Send-PackagedScaleUiClick -Handle $Handle -FramebufferWidth $FramebufferWidth `
        -FramebufferHeight $FramebufferHeight -EventPath $EventPath -StdoutPath $StdoutPath `
        -FramebufferX $report.UniformX -FramebufferY $report.UniformY -Description 'uniform component Scale zero-motion click'
    $zeroBefore=Get-PackagedComponentScaleState -StdoutPath $StdoutPath -EntityId $EntityId `
        -Status started -Axis Uniform -StartingOffset $zeroOffset
    $zeroAfter=Get-PackagedComponentScaleState -StdoutPath $StdoutPath -EntityId $EntityId `
        -Status unchanged -Axis Uniform -StartingOffset $zeroOffset
    Assert-PackagedComponentScaleState -Before $zeroBefore -After $zeroAfter -FaceId $FaceId -Axis Uniform -Stage unchanged
    Write-Output '[pass] Real uniform component Scale zero-motion click preserved source, revision, selection, and exact owner transform'
    $componentAxes=@()
    foreach ($axis in @('X','Y','Z')) {
        $name='Extent'+$axis
        if ([double]$zeroBefore.$name -gt 0.0001) {
            if (-not $report.Axes[$axis].Visible) { throw "Meaningful $axis component Scale handle is hidden." }
            $componentAxes+=@($axis)
        }
        else { Write-Output ("[measured] Component {0} axis has zero face extent; whole-object {0} remains mandatory" -f $axis) }
    }
    if ($componentAxes.Count -lt 2) { throw 'The selected Cube Face must have at least two meaningful Scale axes.' }

    foreach ($componentLane in @($true,$false)) {
        $axes=$componentAxes
        if (-not $componentLane) {
            # Explicitly switch the visible selection mode to Vertex. An
            # empty active selection must expose ordinary object Scale, while
            # Scale remains armed. Keep all three original object-axis tests.
            $toolbar=Get-HenkaModelingToolbarFields -Path $StdoutPath
            $selection=Get-HenkaModelingToolbarRect -Fields $toolbar -Name 'selection'
            $modeOffset=Get-FileLengthSafe -Path $StdoutPath
            Send-PackagedScaleUiClick -Handle $Handle -FramebufferWidth $FramebufferWidth `
                -FramebufferHeight $FramebufferHeight -EventPath $EventPath -StdoutPath $StdoutPath `
                -FramebufferX ($selection.X+$selection.Width/6.0) -FramebufferY ($selection.Y+$selection.Height*0.5) `
                -Description 'visible Vertex selection mode to clear active face'
            if (-not (Wait-FileContainsAfterOffset -Path $StdoutPath `
                -Pattern (Get-PackagedScaleToolbarSelectionPattern -Mode Vertex -Transform Scale -Selected 0) `
                -StartingOffset $modeOffset -TimeoutMilliseconds 5000)) { throw 'Object Scale proof requires explicitly cleared component selection.' }
            $toolbar = Get-HenkaModelingToolbarFields -Path $StdoutPath
            if ($null -eq $toolbar -or $toolbar.authoring -ne '1' -or $toolbar.mode -ne 'Vertex' -or
                $toolbar.transform -ne 'Scale' -or [int]$toolbar.selected -ne 0) {
                throw 'The current authoritative toolbar did not confirm empty Vertex selection with Scale armed.'
            }
            $scalePattern='^HENKA_AUTOMATION_DIAGNOSTIC scale_gizmo entity=' + $entity + ' mode=Scale space=Local '
            if (-not (Wait-FileContainsAfterOffset -Path $StdoutPath -Pattern $scalePattern `
                -StartingOffset $modeOffset -TimeoutMilliseconds 5000)) { throw 'Missing separate whole-object Local Scale gizmo.' }
            $axes=@('X','Y','Z')
        }
        foreach ($axis in $axes) {
        $report = Get-PackagedScaleGizmoReport -StdoutPath $StdoutPath -EntityId $EntityId -Component:$componentLane
        if ($null -eq $report -or $report.Entity -ne $EntityId) {
            throw "Fresh product-owned Scale geometry for entity $EntityId was unavailable before the $axis-axis interaction."
        }
        $axisGeometry = $report.Axes[$axis]
        if (-not $axisGeometry.Visible) {
            throw "The product did not render its $axis scale handle for the selected entity."
        }
        $startX = $axisGeometry.X1 + 0.62 * ($axisGeometry.X2 - $axisGeometry.X1)
        $startY = $axisGeometry.Y1 + 0.62 * ($axisGeometry.Y2 - $axisGeometry.Y1)
        $endX = $axisGeometry.X1 + 0.86 * ($axisGeometry.X2 - $axisGeometry.X1)
        $endY = $axisGeometry.Y1 + 0.86 * ($axisGeometry.Y2 - $axisGeometry.Y1)
        $dragLength = [Math]::Sqrt([Math]::Pow($endX - $startX, 2) + [Math]::Pow($endY - $startY, 2))
        if ($dragLength -lt 8.0) {
            throw "The product-reported $axis scale handle is too short for a bounded real drag ($dragLength framebuffer pixels)."
        }
        foreach ($point in @(@($startX, $startY), @($endX, $endY))) {
            if ($point[0] -lt $report.ViewportX -or $point[0] -ge ($report.ViewportX + $report.ViewportWidth) -or
                $point[1] -lt $report.ViewportY -or $point[1] -ge ($report.ViewportY + $report.ViewportHeight)) {
                throw "The reported $axis scale-handle drag point is outside the active Scene View viewport."
            }
        }

        $startPoint = Convert-PackagedScaleFramebufferPoint `
            -Handle $Handle -FramebufferWidth $FramebufferWidth -FramebufferHeight $FramebufferHeight -X $startX -Y $startY
        $endPoint = Convert-PackagedScaleFramebufferPoint `
            -Handle $Handle -FramebufferWidth $FramebufferWidth -FramebufferHeight $FramebufferHeight -X $endX -Y $endY
        $before = $report
        $startOffset = Get-FileLengthSafe -Path $StdoutPath
        Assert-HenkaAutomationBackground -Handle $Handle
        $startMove = Send-PackagedScaleEventAndWaitConsumed `
            -EventPath $EventPath -StdoutPath $StdoutPath `
            -EventLine ("move {0} {1}" -f `
                (Format-HenkaAutomationFloat -Value $startPoint.X), (Format-HenkaAutomationFloat -Value $startPoint.Y)) `
            -ExpectedType 'move' -ExpectedButton 'none' -ExpectedReleaseConsumed '0' `
            -Description "$axis scale-handle pointer positioning"
        $down = Send-PackagedScaleEventAndWaitConsumed `
            -EventPath $EventPath -StdoutPath $StdoutPath `
            -EventLine ("button left down {0} {1}" -f `
                (Format-HenkaAutomationFloat -Value $startPoint.X), (Format-HenkaAutomationFloat -Value $startPoint.Y)) `
            -ExpectedType 'button-down' -ExpectedButton 'left' -ExpectedReleaseConsumed '0' `
            -Description "$axis scale-handle pointer press"
        if ($down.Record -ne ($startMove.Record + 1L)) {
            throw "The packaged $axis-axis scale drag start events were interleaved or reordered."
        }
        if ($componentLane) {
            $componentBefore=Get-PackagedComponentScaleState -StdoutPath $StdoutPath -EntityId $EntityId `
                -Status started -Axis $axis -StartingOffset $startOffset
        }
        else {
        $startedPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scale_gizmo_drag status=started entity=' +
            $entity + ' axis=' + $axis + ' handle=ScaleAxis mode=Scale dragging=1 '
        if (-not (Wait-FileContainsAfterOffset `
                -Path $StdoutPath -Pattern $startedPattern -StartingOffset $startOffset -TimeoutMilliseconds 5000)) {
            throw "A real application-local pointer down at the live $axis handle did not start a product Scale drag."
        }
        }

        $moveOffset = Get-FileLengthSafe -Path $StdoutPath
        $dragMove = Send-PackagedScaleEventAndWaitConsumed `
            -EventPath $EventPath -StdoutPath $StdoutPath `
            -EventLine ("move {0} {1}" -f `
                (Format-HenkaAutomationFloat -Value $endPoint.X), (Format-HenkaAutomationFloat -Value $endPoint.Y)) `
            -ExpectedType 'move' -ExpectedButton 'none' -ExpectedReleaseConsumed '0' `
            -Description "$axis scale-handle drag movement"
        if ($componentLane) {
            $componentPreview=Get-PackagedComponentScaleState -StdoutPath $StdoutPath -EntityId $EntityId `
                -Status preview -Axis $axis -StartingOffset $moveOffset
            Assert-PackagedComponentScaleState -Before $componentBefore -After $componentPreview -FaceId $FaceId -Axis $axis -Stage preview
        }
        else {
        if (-not (Wait-FileContainsAfterOffset `
                -Path $StdoutPath -Pattern $scalePattern -StartingOffset $moveOffset -TimeoutMilliseconds 5000)) {
            throw "The real $axis-axis pointer move did not produce updated product Scale geometry/transform telemetry."
        }
        $afterMove = Get-PackagedScaleGizmoReport -StdoutPath $StdoutPath -EntityId $EntityId
        if ($null -eq $afterMove) {
            throw "The product Scale transform report disappeared after the $axis-axis drag."
        }
        Assert-PackagedScaleComponentChange -Before $before -After $afterMove -Axis $axis
        }

        $releaseOffset = Get-FileLengthSafe -Path $StdoutPath
        $release = Send-PackagedScaleEventAndWaitConsumed `
            -EventPath $EventPath -StdoutPath $StdoutPath `
            -EventLine ("button left up {0} {1}" -f `
                (Format-HenkaAutomationFloat -Value $endPoint.X), (Format-HenkaAutomationFloat -Value $endPoint.Y)) `
            -ExpectedType 'button-up' -ExpectedButton 'left' -ExpectedReleaseConsumed '1' `
            -Description "$axis scale-handle drag release"
        if ($dragMove.Record -ne ($down.Record + 1L) -or $release.Record -ne ($dragMove.Record + 1L)) {
            throw "The packaged $axis-axis scale drag events were interleaved or reordered."
        }
        if ($componentLane) {
            $componentCommitted=Get-PackagedComponentScaleState -StdoutPath $StdoutPath -EntityId $EntityId `
                -Status committed -Axis $axis -StartingOffset $releaseOffset
            Assert-PackagedComponentScaleState -Before $componentBefore -After $componentCommitted -FaceId $FaceId -Axis $axis -Stage committed
            if ($componentPreview.Display -cne $componentCommitted.Source) { throw 'Component release did not commit the actual previewed geometry.' }
            Write-Output ("[pass] Component {0} Scale drag enlarged actual Face extent {0}, committed one source revision and preserved exact owner transform" -f $axis)
            continue
        }
        $completedPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scale_gizmo_drag status=completed entity=' +
            $entity + ' axis=' + $axis + ' handle=ScaleAxis mode=Scale dragging=0 '
        if (-not (Wait-FileContainsAfterOffset `
                -Path $StdoutPath -Pattern $completedPattern -StartingOffset $releaseOffset -TimeoutMilliseconds 5000)) {
            throw "The product did not consume the left-button release and complete the $axis-axis Scale drag."
        }
        $completion = Get-LastLogRegexMatch -Path $StdoutPath -Pattern ($completedPattern + 'scale=(?<sx>' + $number + '),(?<sy>' + $number + '),(?<sz>' + $number + ')')
        if ($null -eq $completion) {
            throw "The product's completed $axis-axis drag did not report the authoritative resulting scale."
        }
        $final = [pscustomobject]@{
            ScaleX = [double]::Parse($completion.Groups['sx'].Value, [Globalization.CultureInfo]::InvariantCulture)
            ScaleY = [double]::Parse($completion.Groups['sy'].Value, [Globalization.CultureInfo]::InvariantCulture)
            ScaleZ = [double]::Parse($completion.Groups['sz'].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
        Assert-PackagedScaleComponentChange -Before $before -After $final -Axis $axis
        Write-Output ("[pass] Product-native whole-object {0}-axis scale drag changed only the canonical {0} scale component and consumed release" -f $axis)
        }
    }

    if ($initialSnapEnabled -eq '1') {
        $toolbar = Get-HenkaModelingToolbarFields -Path $StdoutPath
        if ($toolbar.options_expanded -eq '0') {
            $toolbar = Invoke-PackagedScaleToolbarClick `
                -Handle $Handle `
                -FramebufferWidth $FramebufferWidth `
                -FramebufferHeight $FramebufferHeight `
                -EventPath $EventPath `
                -StdoutPath $StdoutPath `
                -Fields $toolbar `
                -ControlName 'options' `
                -Description 'modeling-toolbar Options reopen for state restoration'
        }
        $toolbar = Invoke-PackagedScaleToolbarClick `
            -Handle $Handle `
            -FramebufferWidth $FramebufferWidth `
            -FramebufferHeight $FramebufferHeight `
            -EventPath $EventPath `
            -StdoutPath $StdoutPath `
            -Fields $toolbar `
            -ControlName 'snap' `
            -Description 'modeling-toolbar Snap state restoration'
        if ($toolbar.snap_enabled -ne $initialSnapEnabled) {
            throw 'The packaged Scale workflow did not restore the original Snap state.'
        }
        if ($initialOptionsExpanded -eq '0' -and $toolbar.options_expanded -ne '0') {
            $toolbar = Invoke-PackagedScaleToolbarClick `
                -Handle $Handle `
                -FramebufferWidth $FramebufferWidth `
                -FramebufferHeight $FramebufferHeight `
                -EventPath $EventPath `
                -StdoutPath $StdoutPath `
                -Fields $toolbar `
                -ControlName 'options' `
                -Description 'modeling-toolbar Options final collapse'
        }
        if ($toolbar.options_expanded -ne $initialOptionsExpanded) {
            throw 'The packaged Scale workflow did not restore the original Options disclosure state.'
        }
    }

    Assert-HenkaAutomationBackground -Handle $Handle
    Save-WindowScreenshot `
        -Handle $Handle `
        -Path $AfterScreenshotPath `
        -Description 'Packaged product-native component and whole-object Scale gizmo after verified axis edits'
    Write-Output '[pass] Packaged Scale gizmo verified selected-face geometry and separate whole-object X/Y/Z axis interactions on the product-native Cube'
}
