# Product-owned Scene Objects telemetry parsing and interaction helpers used by
# the packaged Sandbox checker. Dot-source after the shared log and UI helpers.

function Wait-HenkaSceneObjectsRowDrawAfterOffset {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][long]$StartingOffset,
        [int]$TimeoutMilliseconds = 5000
    )

    $rowDrawPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=\d+ .+\.$'
    return Wait-FileContainsAfterOffset `
        -Path $Path `
        -Pattern $rowDrawPattern `
        -StartingOffset $StartingOffset `
        -TimeoutMilliseconds $TimeoutMilliseconds
}

function Get-HenkaSceneObjectsPagerReport {
    param([Parameter(Mandatory = $true)][string]$Path)

    $number = '[-0-9.]+'
    $pattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager ' +
        'page=(?<page>[0-9]+) page_count=(?<pageCount>[0-9]+) ' +
        'can_previous=(?<canPrevious>[01]) can_next=(?<canNext>[01]) ' +
        'previous_rect=(?<previousX>' + $number + '),(?<previousY>' + $number + '),(?<previousWidth>' + $number + '),(?<previousHeight>' + $number + ') ' +
        'next_rect=(?<nextX>' + $number + '),(?<nextY>' + $number + '),(?<nextWidth>' + $number + '),(?<nextHeight>' + $number + ')\.'
    $match = Get-LastLogRegexMatch -Path $Path -Pattern $pattern
    if ($null -eq $match) {
        return $null
    }

    try {
        $groups = $match.Groups
        $page = [int]::Parse($groups['page'].Value, [Globalization.CultureInfo]::InvariantCulture)
        $pageCount = [int]::Parse($groups['pageCount'].Value, [Globalization.CultureInfo]::InvariantCulture)
        $canPrevious = $groups['canPrevious'].Value -eq '1'
        $canNext = $groups['canNext'].Value -eq '1'
        $previousRect = [PSCustomObject]@{
            X = [double]::Parse($groups['previousX'].Value, [Globalization.CultureInfo]::InvariantCulture)
            Y = [double]::Parse($groups['previousY'].Value, [Globalization.CultureInfo]::InvariantCulture)
            Width = [double]::Parse($groups['previousWidth'].Value, [Globalization.CultureInfo]::InvariantCulture)
            Height = [double]::Parse($groups['previousHeight'].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
        $nextRect = [PSCustomObject]@{
            X = [double]::Parse($groups['nextX'].Value, [Globalization.CultureInfo]::InvariantCulture)
            Y = [double]::Parse($groups['nextY'].Value, [Globalization.CultureInfo]::InvariantCulture)
            Width = [double]::Parse($groups['nextWidth'].Value, [Globalization.CultureInfo]::InvariantCulture)
            Height = [double]::Parse($groups['nextHeight'].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
    }
    catch {
        return $null
    }

    if ($pageCount -lt 2 -or $page -lt 0 -or $page -ge $pageCount -or
        $canPrevious -ne ($page -gt 0) -or $canNext -ne ($page + 1 -lt $pageCount)) {
        return $null
    }
    foreach ($rect in @($previousRect, $nextRect)) {
        if ($rect.X -lt 0.0 -or $rect.Y -lt 0.0 -or
            $rect.Width -le 0.0 -or $rect.Height -le 0.0 -or
            [double]::IsNaN($rect.X) -or [double]::IsInfinity($rect.X) -or
            [double]::IsNaN($rect.Y) -or [double]::IsInfinity($rect.Y) -or
            [double]::IsNaN($rect.Width) -or [double]::IsInfinity($rect.Width) -or
            [double]::IsNaN($rect.Height) -or [double]::IsInfinity($rect.Height)) {
            return $null
        }
    }

    if ($previousRect.X -lt ($nextRect.X + $nextRect.Width) -and
        $nextRect.X -lt ($previousRect.X + $previousRect.Width) -and
        $previousRect.Y -lt ($nextRect.Y + $nextRect.Height) -and
        $nextRect.Y -lt ($previousRect.Y + $previousRect.Height)) {
        return $null
    }

    return [PSCustomObject]@{
        Page = $page
        PageCount = $pageCount
        CanPrevious = $canPrevious
        CanNext = $canNext
        PreviousRect = $previousRect
        NextRect = $nextRect
        LogIndex = $match.Index
    }
}

function Get-HenkaSceneObjectsLayoutReport {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [long]$AfterLogIndex = -1
    )

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { return $null }
    # LogIndex is a character index in the canonical LF-normalized log,
    # matching Get-LastLogRegexMatch. Raw CRLF indexes drift over long runs.
    $text = Read-HenkaSharedText -Path $Path
    if ([string]::IsNullOrEmpty($text)) { return $null }
    $text = Normalize-HenkaLogLineEndings -Text $text
    $number = '[-0-9.]+'
    $layoutPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready ' +
        'panel_x=(?<panelX>' + $number + ') panel_y=(?<panelY>' + $number + ') ' +
        'panel_width=(?<panelWidth>' + $number + ') panel_height=(?<panelHeight>' + $number + ') ' +
        '.+ page=(?<page>\d+) page_count=(?<pageCount>\d+) .+\.\r?$'
    $layoutMatches = [Regex]::Matches(
        $text, $layoutPattern, [System.Text.RegularExpressions.RegexOptions]::Multiline)
    if ($layoutMatches.Count -eq 0) { return $null }
    $layout = $layoutMatches[$layoutMatches.Count - 1]
    if ($layout.Index -le $AfterLogIndex) { return $null }

    $culture = [Globalization.CultureInfo]::InvariantCulture
    try {
        $panel = [PSCustomObject]@{
            X = [double]::Parse($layout.Groups['panelX'].Value, $culture)
            Y = [double]::Parse($layout.Groups['panelY'].Value, $culture)
            Width = [double]::Parse($layout.Groups['panelWidth'].Value, $culture)
            Height = [double]::Parse($layout.Groups['panelHeight'].Value, $culture)
        }
        $page = [int]::Parse($layout.Groups['page'].Value, $culture)
        $pageCount = [int]::Parse($layout.Groups['pageCount'].Value, $culture)
    }
    catch { return $null }

    foreach ($value in @($panel.X, $panel.Y, $panel.Width, $panel.Height)) {
        if ([double]::IsNaN($value) -or [double]::IsInfinity($value)) { return $null }
    }
    if ($panel.Width -le 0.0 -or $panel.Height -le 0.0 -or
        $page -lt 0 -or $pageCount -lt 1 -or $page -ge $pageCount) {
        return $null
    }

    return [PSCustomObject]@{
        Panel = $panel
        Page = $page
        PageCount = $pageCount
        LogIndex = $layout.Index
        Line = $layout.Value
        Match = $layout
    }
}

function Get-HenkaSceneObjectsUnselectedVisibleRow {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$ExcludedEntity,
        [PSCustomObject]$AvoidRect = $null,
        [long]$AfterLogIndex = -1
    )

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { return $null }
    # LogIndex is a character index in the canonical LF-normalized log,
    # matching Get-LastLogRegexMatch. Raw CRLF indexes drift over long runs.
    $text = Read-HenkaSharedText -Path $Path
    if ([string]::IsNullOrEmpty($text)) { return $null }
    $text = Normalize-HenkaLogLineEndings -Text $text
    $layoutReport = Get-HenkaSceneObjectsLayoutReport -Path $Path
    if ($null -eq $layoutReport) { return $null }
    $layout = $layoutReport.Match
    $number = '[-0-9.]+'

    $avoid = $null
    if ($null -ne $AvoidRect) {
        foreach ($propertyName in @('X', 'Y', 'Width', 'Height')) {
            if ($null -eq $AvoidRect.PSObject.Properties[$propertyName]) { return $null }
        }
        $avoidValues = @($AvoidRect.X, $AvoidRect.Y, $AvoidRect.Width, $AvoidRect.Height)
        foreach ($value in $avoidValues) {
            if ([double]::IsNaN([double]$value) -or [double]::IsInfinity([double]$value)) {
                return $null
            }
        }
        if ([double]$AvoidRect.Width -le 0.0 -or [double]$AvoidRect.Height -le 0.0) {
            return $null
        }
        $avoid = [PSCustomObject]@{
            X = [double]$AvoidRect.X
            Y = [double]$AvoidRect.Y
            Width = [double]$AvoidRect.Width
            Height = [double]$AvoidRect.Height
        }
    }

    $rowPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority ' +
        'entity=(?<entity>\d+) name=(?<name>.+?) display=.*? ' +
        'label_lines=(?<lines>\d+) hidden=(?<hidden>[01]) selected=(?<selected>[01]) ' +
        'page=(?<page>\d+) page_count=(?<pageCount>\d+) .*? ' +
        'row_x=(?<x>' + $number + ') row_y=(?<y>' + $number + ') ' +
        'row_width=(?<width>' + $number + ') row_height=(?<height>' + $number + ') ' +
        'visible_line_capacity=\d+ formatter=[a-z-]+ text_x=' + $number +
        ' text_y=' + $number + ' hitbox_uses_same_row_rect=1 clicked=[01]\.\s*$'
    $rowMatches = [Regex]::Matches(
        $text, $rowPattern, [System.Text.RegularExpressions.RegexOptions]::Multiline)
    $culture = [Globalization.CultureInfo]::InvariantCulture
    foreach ($row in $rowMatches) {
        if ($row.Index -le $layout.Index -or $row.Index -le $AfterLogIndex -or
            $row.Groups['entity'].Value -ceq $ExcludedEntity -or
            $row.Groups['selected'].Value -ne '0' -or
            $row.Groups['page'].Value -ne $layout.Groups['page'].Value -or
            $row.Groups['pageCount'].Value -ne $layout.Groups['pageCount'].Value) {
            continue
        }

        try {
            $panel = $layoutReport.Panel
            $rect = [PSCustomObject]@{
                X = [double]::Parse($row.Groups['x'].Value, $culture)
                Y = [double]::Parse($row.Groups['y'].Value, $culture)
                Width = [double]::Parse($row.Groups['width'].Value, $culture)
                Height = [double]::Parse($row.Groups['height'].Value, $culture)
            }
        }
        catch { continue }

        $values = @($panel.X, $panel.Y, $panel.Width, $panel.Height,
            $rect.X, $rect.Y, $rect.Width, $rect.Height)
        $invalid = $false
        foreach ($value in $values) {
            if ([double]::IsNaN($value) -or [double]::IsInfinity($value)) {
                $invalid = $true
                break
            }
        }
        if ($invalid -or $panel.Width -le 0.0 -or $panel.Height -le 0.0 -or
            $rect.Width -le 0.0 -or $rect.Height -le 0.0 -or
            $rect.X -lt $panel.X -or $rect.Y -lt $panel.Y -or
            ($rect.X + $rect.Width) -gt ($panel.X + $panel.Width) -or
            ($rect.Y + $rect.Height) -gt ($panel.Y + $panel.Height)) {
            continue
        }
        $centerX = $rect.X + ($rect.Width * 0.5)
        $centerY = $rect.Y + ($rect.Height * 0.5)
        if ($null -ne $avoid -and
            $centerX -ge $avoid.X -and $centerX -le ($avoid.X + $avoid.Width) -and
            $centerY -ge $avoid.Y -and $centerY -le ($avoid.Y + $avoid.Height)) {
            continue
        }

        return [PSCustomObject]@{
            Entity = $row.Groups['entity'].Value
            Name = $row.Groups['name'].Value
            Page = [int]$row.Groups['page'].Value
            PageCount = [int]$row.Groups['pageCount'].Value
            Rect = $rect
            Panel = $panel
            LogIndex = $row.Index
            Line = $row.Value
        }
    }
    return $null
}

function Move-HenkaSceneObjectsPagerThroughUi {
    param(
        [Parameter(Mandatory = $true)][PSCustomObject]$Pager,
        [Parameter(Mandatory = $true)][int]$Direction,
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight,
        [Parameter(Mandatory = $true)][PSCustomObject]$SceneObjects,
        [Parameter(Mandatory = $true)][string]$StdoutPath
    )

    if ($Direction -notin @(-1, 1)) {
        throw "Scene Objects pager direction must be -1 or 1."
    }
    $canMove = if ($Direction -gt 0) { $Pager.CanNext } else { $Pager.CanPrevious }
    if (-not $canMove) {
        throw "The product-owned Scene Objects pager reports no page in the requested direction."
    }

    $button = if ($Direction -gt 0) { $Pager.NextRect } else { $Pager.PreviousRect }
    $directionName = if ($Direction -gt 0) { "Next" } else { "Previous" }
    $null = Assert-FramebufferRect `
        -Name "Product-owned Scene Objects $directionName button" `
        -FramebufferWidth $FramebufferWidth -FramebufferHeight $FramebufferHeight `
        -X $button.X -Y $button.Y -Width $button.Width -Height $button.Height
    if ($button.X -lt $SceneObjects.X -or $button.Y -lt $SceneObjects.Y -or
        $button.X + $button.Width -gt $SceneObjects.X + $SceneObjects.Width -or
        $button.Y + $button.Height -gt $SceneObjects.Y + $SceneObjects.Height) {
        throw "The product-owned Scene Objects $directionName button lies outside its active panel."
    }

    $expectedPage = $Pager.Page + $Direction
    $clickOffset = Get-FileLengthSafe -Path $StdoutPath
    Send-HenkaBackgroundFramebufferClickAndWait `
        -Handle $Handle `
        -FramebufferWidth $FramebufferWidth `
        -FramebufferHeight $FramebufferHeight `
        -FramebufferX ($button.X + $button.Width * 0.5) `
        -FramebufferY ($button.Y + $button.Height * 0.5) `
        -StdoutPath $StdoutPath `
        -Description "Navigating to Scene Objects page $($expectedPage + 1) through the real $directionName control"
    $pagePattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=' +
        $expectedPage + ' page_count=' + $Pager.PageCount + ' .+\.$'
    if (-not (Wait-FileContainsAfterOffset -Path $StdoutPath -Pattern $pagePattern `
            -StartingOffset $clickOffset -TimeoutMilliseconds 5000)) {
        throw "The real Scene Objects $directionName click was consumed, but the product page state did not advance."
    }
    $nextPager = Get-HenkaSceneObjectsPagerReport -Path $StdoutPath
    if ($null -eq $nextPager -or $nextPager.Page -ne $expectedPage -or
        $nextPager.PageCount -ne $Pager.PageCount -or $nextPager.LogIndex -le $Pager.LogIndex) {
        throw "The product pager report did not confirm the requested page transition."
    }
    if (-not (Wait-HenkaSceneObjectsRowDrawAfterOffset -Path $StdoutPath `
            -StartingOffset $clickOffset -TimeoutMilliseconds 5000)) {
        throw "Scene Objects paging advanced, but its production row draw did not follow."
    }

    Write-Host ("[pass] Real Scene Objects {0} interaction changed the product page to {1}/{2}" -f `
        $directionName, ($nextPager.Page + 1), $nextPager.PageCount)
    return $nextPager
}

function Get-HenkaSceneObjectsControlReport {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)]
        [ValidateSet('add_cube', 'cylinder', 'cone', 'uv_sphere', 'quad_sphere',
            'asset_name', 'new_asset', 'open_asset', 'save_asset', 'close_asset')]
        [string]$Id
    )

    $number = '[-0-9.]+'
    $pattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_control ' +
        'id=' + [Regex]::Escape($Id) +
        ' available=(?<available>[01]) asset_open=(?<assetOpen>[01]) ' +
        'rect=(?<x>' + $number + '),(?<y>' + $number + '),(?<width>' + $number + '),(?<height>' + $number + ')\.'
    $match = Get-LastLogRegexMatch -Path $Path -Pattern $pattern
    if ($null -eq $match) {
        return $null
    }

    try {
        $groups = $match.Groups
        $available = $groups['available'].Value -eq '1'
        $assetOpen = $groups['assetOpen'].Value -eq '1'
        $rect = [PSCustomObject]@{
            X = [double]::Parse($groups['x'].Value, [Globalization.CultureInfo]::InvariantCulture)
            Y = [double]::Parse($groups['y'].Value, [Globalization.CultureInfo]::InvariantCulture)
            Width = [double]::Parse($groups['width'].Value, [Globalization.CultureInfo]::InvariantCulture)
            Height = [double]::Parse($groups['height'].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
    }
    catch {
        return $null
    }

    foreach ($value in @($rect.X, $rect.Y, $rect.Width, $rect.Height)) {
        if ([double]::IsNaN($value) -or [double]::IsInfinity($value)) {
            return $null
        }
    }
    if ($available -and ($rect.X -lt 0.0 -or $rect.Y -lt 0.0 -or
            $rect.Width -le 0.0 -or $rect.Height -le 0.0)) {
        return $null
    }

    return [PSCustomObject]@{
        Id = $Id
        Available = $available
        AssetOpen = $assetOpen
        Rect = $rect
        LogIndex = $match.Index
    }
}

function Get-HenkaSceneObjectsControlClickPoint {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Id,
        [Parameter(Mandatory = $true)][bool]$ExpectedAssetOpen,
        [Parameter(Mandatory = $true)][PSCustomObject]$SceneObjects,
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight,
        [long]$AfterLogIndex = -1,
        [ValidateRange(0, 30000)][int]$StateWaitTimeoutMilliseconds = 0,
        [ValidateRange(10, 1000)][int]$StatePollIntervalMilliseconds = 100
    )

    $watch = [System.Diagnostics.Stopwatch]::StartNew()
    $report = $null
    while ($true) {
        $report = Get-HenkaSceneObjectsControlReport -Path $Path -Id $Id
        $hasFreshExpectedState = $null -ne $report -and
            $report.Available -and
            $report.AssetOpen -eq $ExpectedAssetOpen -and
            $report.LogIndex -gt $AfterLogIndex
        if ($hasFreshExpectedState) {
            break
        }

        if ($StateWaitTimeoutMilliseconds -le 0 -or
            $watch.ElapsedMilliseconds -ge $StateWaitTimeoutMilliseconds) {
            if ($StateWaitTimeoutMilliseconds -le 0) {
                if ($null -eq $report -or -not $report.Available) {
                    throw "The product did not report an available Scene Objects control '$Id'."
                }
                if ($report.AssetOpen -ne $ExpectedAssetOpen) {
                    throw "The product reported Scene Objects control '$Id' for the wrong asset-document state."
                }
                if ($report.LogIndex -le $AfterLogIndex) {
                    throw "The product reported Scene Objects control '$Id' only before the required transition log index $AfterLogIndex."
                }
            }

            $lastState = if ($null -eq $report) {
                "no matching product report"
            } else {
                "available=$([int]$report.Available) asset_open=$([int]$report.AssetOpen) log_index=$($report.LogIndex)"
            }
            throw "Timed out after $($watch.ElapsedMilliseconds)ms waiting for a fresh product-owned Scene Objects control '$Id' report after log index $AfterLogIndex with available=1 asset_open=$([int]$ExpectedAssetOpen); last report: $lastState."
        }

        $remainingMilliseconds = $StateWaitTimeoutMilliseconds - [int]$watch.ElapsedMilliseconds
        Start-Sleep -Milliseconds ([Math]::Max(1, [Math]::Min($StatePollIntervalMilliseconds, $remainingMilliseconds)))
    }

    $rect = $report.Rect
    Assert-HenkaAutomationFramebufferRect `
        -Name "Product-owned Scene Objects control $Id" `
        -FramebufferWidth $FramebufferWidth -FramebufferHeight $FramebufferHeight `
        -X $rect.X -Y $rect.Y -Width $rect.Width -Height $rect.Height
    if ($rect.X -lt $SceneObjects.X -or $rect.Y -lt $SceneObjects.Y -or
        $rect.X + $rect.Width -gt $SceneObjects.X + $SceneObjects.Width -or
        $rect.Y + $rect.Height -gt $SceneObjects.Y + $SceneObjects.Height) {
        throw "The product-owned Scene Objects control '$Id' lies outside its panel."
    }

    return [PSCustomObject]@{
        X = $rect.X + $rect.Width * 0.5
        Y = $rect.Y + $rect.Height * 0.5
        Rect = $rect
        Report = $report
    }
}

function Test-HenkaSceneObjectsRowAuthorityCurrent {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][System.Text.RegularExpressions.Match]$Row,
        [Parameter(Mandatory = $true)][PSCustomObject]$Pager
    )

    $layoutPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_layout result=ready ' +
        '.+ page=(?<page>\d+) page_count=(?<pageCount>\d+) .+\.$'
    $layout = Get-LastLogRegexMatch -Path $Path -Pattern $layoutPattern
    if ($null -eq $layout) {
        return $false
    }

    return (
        $layout.Index -lt $Row.Index -and
        $Row.Index -lt $Pager.LogIndex -and
        [int]$layout.Groups['page'].Value -eq $Pager.Page -and
        [int]$layout.Groups['pageCount'].Value -eq $Pager.PageCount -and
        [int]$Row.Groups['page'].Value -eq $Pager.Page -and
        [int]$Row.Groups['pageCount'].Value -eq $Pager.PageCount)
}

function Get-HenkaSceneObjectsOneLinePanelHeightFromRow {
    param(
        [Parameter(Mandatory = $true)][System.Text.RegularExpressions.Match]$Row,
        [Parameter(Mandatory = $true)][double]$PanelY,
        [Parameter(Mandatory = $true)][double]$CurrentPanelHeight,
        [Parameter(Mandatory = $true)][double]$MinimumRowHeight,
        [Parameter(Mandatory = $true)][double]$DesiredRowCapacity,
        [Parameter(Mandatory = $true)][double]$FooterHeight,
        [Parameter(Mandatory = $true)][double]$MinimumPanelHeight
    )

    if (-not $Row.Success -or $Row.Groups['hidden'].Value -ne '1' -or
        $Row.Groups['lines'].Value -ne '2' -or
        $Row.Groups['visibleCapacity'].Value -notmatch '^\d+$' -or
        [int]$Row.Groups['visibleCapacity'].Value -le 1) {
        return $null
    }

    $culture = [Globalization.CultureInfo]::InvariantCulture
    $rowY = 0.0
    $availableRowHeight = 0.0
    $rowHeight = 0.0
    if (-not [double]::TryParse($Row.Groups['y'].Value, [Globalization.NumberStyles]::Float, $culture, [ref]$rowY) -or
        -not [double]::TryParse($Row.Groups['availableRowHeight'].Value, [Globalization.NumberStyles]::Float, $culture, [ref]$availableRowHeight) -or
        -not [double]::TryParse($Row.Groups['height'].Value, [Globalization.NumberStyles]::Float, $culture, [ref]$rowHeight)) {
        return $null
    }

    foreach ($value in @($PanelY, $CurrentPanelHeight, $MinimumRowHeight, $DesiredRowCapacity,
            $FooterHeight, $MinimumPanelHeight, $rowY, $availableRowHeight, $rowHeight)) {
        if ([double]::IsNaN($value) -or [double]::IsInfinity($value)) {
            return $null
        }
    }

    $targetPanelHeight = ($rowY - $PanelY) + $FooterHeight + $DesiredRowCapacity
    if ($MinimumRowHeight -le 0.0 -or $DesiredRowCapacity -lt $MinimumRowHeight -or
        $rowHeight -le $MinimumRowHeight -or $availableRowHeight -le $DesiredRowCapacity -or
        $MinimumPanelHeight -le 0.0 -or $targetPanelHeight -lt $MinimumPanelHeight -or
        $targetPanelHeight -ge $CurrentPanelHeight) {
        return $null
    }

    return $targetPanelHeight
}

function Find-HenkaSceneObjectsRowAuthorityThroughPager {
    param(
        [string]$Name = "",
        [Parameter(Mandatory = $true)][string]$Entity,
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight,
        [Parameter(Mandatory = $true)][PSCustomObject]$SceneObjects,
        [Parameter(Mandatory = $true)][string]$StdoutPath
    )

    $namePattern = if ([string]::IsNullOrEmpty($Name)) { '.+?' } else { [Regex]::Escape($Name) }
    $escapedEntity = [Regex]::Escape($Entity)
    $number = '[-0-9.]+'
    $rowPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority ' +
        'entity=(?<entity>' + $escapedEntity + ') name=(?<name>' + $namePattern + ') display=(?<display>[^\r\n]*) ' +
        'label_lines=(?<lines>\d+) hidden=(?<hidden>[01]) selected=(?<selected>[01]) ' +
        'page=(?<page>\d+) page_count=(?<pageCount>\d+) row_index=(?<rowIndex>\d+) ' +
        'first_visible=\d+ visible_count=\d+ available_row_height=(?<availableRowHeight>' + $number + ')' +
        ' line_height=' + $number + ' natural_height=' + $number +
        ' row_x=(?<x>' + $number + ') row_y=(?<y>' + $number +
        ') row_width=(?<width>' + $number + ') row_height=(?<height>' + $number +
        ') visible_line_capacity=(?<visibleCapacity>\d+) formatter=[a-z-]+ text_x=' + $number +
        ' text_y=' + $number + ' hitbox_uses_same_row_rect=(?<sameRect>1) clicked=[01]\.'

    $layout = Get-HenkaSceneObjectsLayoutReport -Path $StdoutPath
    if ($null -eq $layout) { return $null }
    $targetRow = Get-LastLogRegexMatch -Path $StdoutPath -Pattern $rowPattern
    # No current pager is drawn for a single-page layout. Historical pager
    # telemetry cannot establish current row authority.
    if ($layout.PageCount -eq 1) {
        if ($null -ne $targetRow -and $targetRow.Index -gt $layout.LogIndex -and
            $targetRow.Groups['page'].Value -eq '0' -and
            $targetRow.Groups['pageCount'].Value -eq '1') {
            return $targetRow
        }
        return $null
    }

    $pager = Get-HenkaSceneObjectsPagerReport -Path $StdoutPath
    if ($null -eq $pager -or $pager.Page -ne $layout.Page -or
        $pager.PageCount -ne $layout.PageCount -or $pager.LogIndex -le $layout.LogIndex) {
        return $null
    }
    if ($null -ne $targetRow -and
        (Test-HenkaSceneObjectsRowAuthorityCurrent -Path $StdoutPath -Row $targetRow -Pager $pager)) {
        return $targetRow
    }

    # Walk the product's bounded page range using only reported controls. Every
    # transition must produce fresh page and row-draw telemetry.
    while ($pager.Page -gt 0) {
        $pager = Move-HenkaSceneObjectsPagerThroughUi `
            -Pager $pager -Direction -1 -Handle $Handle `
            -FramebufferWidth $FramebufferWidth -FramebufferHeight $FramebufferHeight `
            -SceneObjects $SceneObjects -StdoutPath $StdoutPath
        $targetRow = Get-LastLogRegexMatch -Path $StdoutPath -Pattern $rowPattern
        if ($null -ne $targetRow -and
            (Test-HenkaSceneObjectsRowAuthorityCurrent -Path $StdoutPath -Row $targetRow -Pager $pager)) {
            return $targetRow
        }
    }
    while ($pager.CanNext) {
        $pager = Move-HenkaSceneObjectsPagerThroughUi `
            -Pager $pager -Direction 1 -Handle $Handle `
            -FramebufferWidth $FramebufferWidth -FramebufferHeight $FramebufferHeight `
            -SceneObjects $SceneObjects -StdoutPath $StdoutPath
        $targetRow = Get-LastLogRegexMatch -Path $StdoutPath -Pattern $rowPattern
        if ($null -ne $targetRow -and
            (Test-HenkaSceneObjectsRowAuthorityCurrent -Path $StdoutPath -Row $targetRow -Pager $pager)) {
            return $targetRow
        }
    }

    return $null
}

# A visibility action changes measured row heights. Its target can move to a
# new page even though canonical visibility/identity changed successfully.
# Resolve only freshly drawn actual layout and pager authority before judging
# the hidden target; a historical one-page row must never authorize a click.
function Find-HenkaSceneObjectsHiddenRowAfterHide {
    param(
        [Parameter(Mandatory = $true)][string]$Name,
        [Parameter(Mandatory = $true)][string]$Entity,
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight,
        [Parameter(Mandatory = $true)][PSCustomObject]$SceneObjects,
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][long]$StartingOffset,
        [int]$TimeoutMilliseconds = 5000
    )

    if (-not (Wait-HenkaSceneObjectsRowDrawAfterOffset -Path $StdoutPath `
            -StartingOffset $StartingOffset -TimeoutMilliseconds $TimeoutMilliseconds)) {
        return $null
    }
    $layout = Get-HenkaSceneObjectsLayoutReport -Path $StdoutPath
    if ($null -eq $layout) { return $null }
    if ($layout.PageCount -gt 1) {
        $pagerPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_pager page=' +
            $layout.Page + ' page_count=' + $layout.PageCount + ' .+\.$'
        if (-not (Wait-FileContainsAfterOffset -Path $StdoutPath -Pattern $pagerPattern `
                -StartingOffset $StartingOffset -TimeoutMilliseconds $TimeoutMilliseconds)) {
            return $null
        }
    }
    $row = Find-HenkaSceneObjectsRowAuthorityThroughPager `
        -Name $Name -Entity $Entity -Handle $Handle `
        -FramebufferWidth $FramebufferWidth -FramebufferHeight $FramebufferHeight `
        -SceneObjects $SceneObjects -StdoutPath $StdoutPath
    if ($null -eq $row -or $row.Groups['entity'].Value -ne $Entity -or
        $row.Groups['hidden'].Value -ne '1') {
        return $null
    }
    return $row
}
