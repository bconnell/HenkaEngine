function Get-PackagedScaleGizmoReport {
    param(
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][uint32]$EntityId
    )

    $number = '[-+0-9.eE]+'
    $entity = [Regex]::Escape([string]$EntityId)
    $pattern = '^HENKA_AUTOMATION_DIAGNOSTIC scale_gizmo entity=' + $entity +
        ' mode=Scale space=Local viewport=(?<vx>' + $number + '),(?<vy>' + $number +
        '),(?<vw>' + $number + '),(?<vh>' + $number + ') center=(?<cx>' + $number +
        '),(?<cy>' + $number + ') dead_zone=' + $number + ' scale=(?<sx>' + $number +
        '),(?<sy>' + $number + '),(?<sz>' + $number +
        ') axis_x=(?<x_visible>[01]),(?<x1>' + $number + '),(?<y1>' + $number +
        '),(?<x2>' + $number + '),(?<y2>' + $number +
        ') axis_y=(?<y_visible>[01]),(?<x3>' + $number + '),(?<y3>' + $number +
        '),(?<x4>' + $number + '),(?<y4>' + $number +
        ') axis_z=(?<z_visible>[01]),(?<x5>' + $number + '),(?<y5>' + $number +
        '),(?<x6>' + $number + '),(?<y6>' + $number + ')$'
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

function Get-PackagedScaleFacePickPattern {
    param(
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][uint32]$EntityId,
        [Parameter(Mandatory = $true)][uint32]$FaceId
    )

    $entity = [Regex]::Escape([string]$EntityId)
    $rowPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row entity=' + $entity +
        ' name=(?<name>.+?) display=[^\r\n]* selected=1 x=[-+0-9.eE]+ y=[-+0-9.eE]+ width=[-+0-9.eE]+ height=[-+0-9.eE]+\.$'
    $selectedObjectRow = Get-LastLogRegexMatch -Path $StdoutPath -Pattern $rowPattern
    if ($null -eq $selectedObjectRow) {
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
    $toolbarPattern = '^HENKA_AUTOMATION_DIAGNOSTIC modeling_toolbar '
    $toolbar = Get-HenkaModelingToolbarFields -Path $StdoutPath
    if ($null -eq $toolbar) {
        throw 'The product did not report current modeling-toolbar geometry before scale-gizmo validation.'
    }

    if ($toolbar.authoring -ne '1' -or $toolbar.mode -ne 'Face') {
        throw "Scale gizmo proof requires the product-native editable Cube in Face mode (authoring=$($toolbar.authoring), mode=$($toolbar.mode))."
    }

    if ([int]$toolbar.selected -lt 1) {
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
        $pickPattern = Get-PackagedScaleFacePickPattern `
            -StdoutPath $StdoutPath `
            -EntityId $EntityId `
            -FaceId $FaceId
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
                -Pattern ($toolbarPattern + '.*authoring=1.*mode=Face.*selected=1$') `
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
    $scalePattern = '^HENKA_AUTOMATION_DIAGNOSTIC scale_gizmo entity=' + $entity + ' mode=Scale space=Local '
    $report = $null
    $deadline = (Get-Date).AddSeconds(5)
    while ($null -eq $report -and (Get-Date) -lt $deadline) {
        $report = Get-PackagedScaleGizmoReport -StdoutPath $StdoutPath -EntityId $EntityId
        if ($null -eq $report) { Start-Sleep -Milliseconds 100 }
    }
    if ($null -eq $report) {
        throw "The product did not expose local Scale gizmo geometry for the product-native entity $EntityId."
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

    foreach ($axis in @('X', 'Y', 'Z')) {
        $report = Get-PackagedScaleGizmoReport -StdoutPath $StdoutPath -EntityId $EntityId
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
        $startedPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scale_gizmo_drag status=started entity=' +
            $entity + ' axis=' + $axis + ' handle=ScaleAxis mode=Scale dragging=1 '
        if (-not (Wait-FileContainsAfterOffset `
                -Path $StdoutPath -Pattern $startedPattern -StartingOffset $startOffset -TimeoutMilliseconds 5000)) {
            throw "A real application-local pointer down at the live $axis handle did not start a product Scale drag."
        }

        $moveOffset = Get-FileLengthSafe -Path $StdoutPath
        $dragMove = Send-PackagedScaleEventAndWaitConsumed `
            -EventPath $EventPath -StdoutPath $StdoutPath `
            -EventLine ("move {0} {1}" -f `
                (Format-HenkaAutomationFloat -Value $endPoint.X), (Format-HenkaAutomationFloat -Value $endPoint.Y)) `
            -ExpectedType 'move' -ExpectedButton 'none' -ExpectedReleaseConsumed '0' `
            -Description "$axis scale-handle drag movement"
        if (-not (Wait-FileContainsAfterOffset `
                -Path $StdoutPath -Pattern $scalePattern -StartingOffset $moveOffset -TimeoutMilliseconds 5000)) {
            throw "The real $axis-axis pointer move did not produce updated product Scale geometry/transform telemetry."
        }
        $afterMove = Get-PackagedScaleGizmoReport -StdoutPath $StdoutPath -EntityId $EntityId
        if ($null -eq $afterMove) {
            throw "The product Scale transform report disappeared after the $axis-axis drag."
        }
        Assert-PackagedScaleComponentChange -Before $before -After $afterMove -Axis $axis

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
        Write-Output ("[pass] Product-native {0}-axis scale drag changed only the canonical {0} scale component and consumed release" -f $axis)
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
        -Description 'Packaged product-native Scale gizmo after X, Y, and Z axis edits'
    Write-Output '[pass] Packaged Scale gizmo rendered, changed, and completed all three axis interactions on the product-native Cube'
}
