. (Join-Path $PSScriptRoot 'henka_packaged_script_editor_workflow.ps1')
. (Join-Path $PSScriptRoot 'henka_packaged_scene_objects.ps1')

function Test-HenkaDuplicateSceneEditorStatePreserved {
    param(
        [Parameter(Mandatory = $true)][pscustomobject]$BeforeActionFields,
        [Parameter(Mandatory = $true)][pscustomobject]$ResultFields,
        [Parameter(Mandatory = $true)][pscustomobject]$AfterActionFields
    )

    foreach ($fieldName in @(
            'active_path', 'relative_path_empty', 'document_object_count',
            'selection_present', 'selected_entity')) {
        if ($null -eq $BeforeActionFields.PSObject.Properties[$fieldName] -or
            $null -eq $AfterActionFields.PSObject.Properties[$fieldName]) {
            return $false
        }
    }
    foreach ($fieldName in @('active_path', 'document_object_count')) {
        if ($null -eq $ResultFields.PSObject.Properties[$fieldName]) {
            return $false
        }
    }

    $beforePath = [string]$BeforeActionFields.active_path
    $afterPath = [string]$AfterActionFields.active_path
    $resultPath = [string]$ResultFields.active_path
    $beforePathEmpty = [string]$BeforeActionFields.relative_path_empty
    $afterPathEmpty = [string]$AfterActionFields.relative_path_empty
    if ($beforePathEmpty -notin @('0', '1') -or
        $afterPathEmpty -notin @('0', '1') -or
        ($beforePathEmpty -eq '1' -and $beforePath -ne '<unsaved>') -or
        ($beforePathEmpty -eq '0' -and
            ([string]::IsNullOrWhiteSpace($beforePath) -or $beforePath -eq '<unsaved>'))) {
        return $false
    }

    $beforeCount = 0
    $resultCount = 0
    $afterCount = 0
    if (-not [int]::TryParse([string]$BeforeActionFields.document_object_count, [ref]$beforeCount) -or
        -not [int]::TryParse([string]$ResultFields.document_object_count, [ref]$resultCount) -or
        -not [int]::TryParse([string]$AfterActionFields.document_object_count, [ref]$afterCount)) {
        return $false
    }

    return [bool](
        [string]::Equals($beforePath, $resultPath, [StringComparison]::Ordinal) -and
        [string]::Equals($beforePath, $afterPath, [StringComparison]::Ordinal) -and
        $beforePathEmpty -eq $afterPathEmpty -and
        $beforeCount -eq $resultCount -and $beforeCount -eq $afterCount -and
        [string]$BeforeActionFields.selection_present -eq
            [string]$AfterActionFields.selection_present -and
        [string]$BeforeActionFields.selected_entity -ceq
            [string]$AfterActionFields.selected_entity)
}

function Get-GameAuthoringPlayControls {
    param([Parameter(Mandatory = $true)][string]$Path)

    $line = Get-LastLogRegexMatch -Path $Path `
        -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC game_authoring_play_controls [^\r\n]*$'
    if ($null -eq $line) { return $null }
    $fields = ConvertFrom-HenkaGameAuthoringPlayControlsLine -Line $line.Value
    if ($null -eq $fields) { return $null }
    return ConvertTo-HenkaAutomationGeometryResult `
        -Fields $fields `
        -Line $line.Value `
        -RectangleMappings @('trigger_rect=trigger', 'play_rect=play')
}

function Get-SceneOpenCatalogControls {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [ValidateSet('open', 'duplicate')][string]$Mode = 'open'
    )

    $lineMatch = Get-LastLogRegexMatch -Path $Path `
        -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_path_editor_controls [^\r\n]*$'
    if ($null -eq $lineMatch) { return $null }

    $line = [string]$lineMatch.Value
    $fields = ConvertFrom-HenkaScenePathEditorControlsLine -Line $line -Mode $Mode
    if ($null -eq $fields) { return $null }

    $requiredFields = @(
        'relative_path_empty', 'relative_path', 'catalog_count', 'catalog_page',
        'catalog_page_count', 'catalog_result', 'catalog_stale', 'refresh_rect',
        'row0_rect', 'row0_path', 'row1_rect', 'row1_path', 'row2_rect',
        'row2_path', 'previous_rect', 'page_rect', 'next_rect')
    if ($Mode -eq 'open') { $requiredFields += 'delete_rect' }
    foreach ($fieldName in $requiredFields) {
        $property = $fields.PSObject.Properties[$fieldName]
        if ($null -eq $property -or [string]::IsNullOrWhiteSpace([string]$property.Value)) {
            return $null
        }
    }

    $relativePathEmpty = [string]$fields.relative_path_empty
    if ($relativePathEmpty -notin @('0', '1')) { return $null }
    $relativePath = [string]$fields.relative_path
    if (($relativePathEmpty -eq '1' -and $relativePath -ne '<empty>') -or
        ($relativePathEmpty -eq '0' -and [string]::IsNullOrWhiteSpace($relativePath))) {
        return $null
    }

    $count = 0
    $page = 0
    $pageCount = 0
    $result = 0
    $stale = [string]$fields.catalog_stale
    if (-not [int]::TryParse([string]$fields.catalog_count, [ref]$count) -or
        -not [int]::TryParse([string]$fields.catalog_page, [ref]$page) -or
        -not [int]::TryParse([string]$fields.catalog_page_count, [ref]$pageCount) -or
        -not [int]::TryParse([string]$fields.catalog_result, [ref]$result) -or
        $count -lt 0 -or $page -lt 0 -or $pageCount -lt 0 -or
        $stale -notin @('0', '1') -or
        ($pageCount -eq 0 -and $page -ne 0) -or
        ($pageCount -gt 0 -and $page -ge $pageCount)) {
        return $null
    }

    $rectangleFields = @(
        'path_rect', 'confirm_rect', 'cancel_rect', 'startup_rect',
        'refresh_rect', 'delete_rect', 'row0_rect', 'row1_rect', 'row2_rect',
        'previous_rect', 'page_rect', 'next_rect')
    $culture = [System.Globalization.CultureInfo]::InvariantCulture
    $numberStyles = [System.Globalization.NumberStyles]::Float
    foreach ($fieldName in $rectangleFields) {
        $coordinates = ([string]$fields.$fieldName).Split(',')
        if ($coordinates.Count -ne 4) { return $null }
        foreach ($coordinate in $coordinates) {
            $parsedCoordinate = 0.0
            if (-not [double]::TryParse(
                    $coordinate,
                    $numberStyles,
                    $culture,
                    [ref]$parsedCoordinate) -or
                [double]::IsNaN($parsedCoordinate) -or
                [double]::IsInfinity($parsedCoordinate)) {
                return $null
            }
        }
    }

    $geometry = ConvertTo-HenkaAutomationGeometryResult `
        -Fields $fields `
        -Line $line `
        -RectangleMappings @(
            'path_rect=path', 'confirm_rect=confirm', 'cancel_rect=cancel',
            'startup_rect=startup',
            'refresh_rect=refresh', 'delete_rect=delete',
            'row0_rect=row0', 'row1_rect=row1',
            'row2_rect=row2', 'previous_rect=previous', 'page_rect=page',
            'next_rect=next')
    if ($null -eq $geometry) { return $null }

    $rows = @(
        foreach ($rowIndex in 0..2) {
            $prefix = "row$rowIndex"
            [pscustomobject]@{
                Path = [string]$fields."${prefix}_path"
                X = Convert-HenkaAutomationNumber $geometry.Groups["${prefix}_x"].Value
                Y = Convert-HenkaAutomationNumber $geometry.Groups["${prefix}_y"].Value
                Width = Convert-HenkaAutomationNumber $geometry.Groups["${prefix}_width"].Value
                Height = Convert-HenkaAutomationNumber $geometry.Groups["${prefix}_height"].Value
            }
        }
    )
    $relativePathValue = if ($relativePathEmpty -eq '1') { '' } else { $relativePath }
    return [pscustomobject]@{
        Mode = $Mode
        RelativePath = $relativePathValue
        RelativePathEmpty = [int]$relativePathEmpty
        SourceSelected = [int]$fields.source_selected
        SourcePath = [string]$fields.source_path
        Count = $count
        Page = $page
        PageCount = $pageCount
        Result = $result
        Stale = [int]$stale
        Rows = $rows
        Path = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $geometry.Groups['path_x'].Value
            Y = Convert-HenkaAutomationNumber $geometry.Groups['path_y'].Value
            Width = Convert-HenkaAutomationNumber $geometry.Groups['path_width'].Value
            Height = Convert-HenkaAutomationNumber $geometry.Groups['path_height'].Value
        }
        Confirm = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $geometry.Groups['confirm_x'].Value
            Y = Convert-HenkaAutomationNumber $geometry.Groups['confirm_y'].Value
            Width = Convert-HenkaAutomationNumber $geometry.Groups['confirm_width'].Value
            Height = Convert-HenkaAutomationNumber $geometry.Groups['confirm_height'].Value
        }
        Cancel = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $geometry.Groups['cancel_x'].Value
            Y = Convert-HenkaAutomationNumber $geometry.Groups['cancel_y'].Value
            Width = Convert-HenkaAutomationNumber $geometry.Groups['cancel_width'].Value
            Height = Convert-HenkaAutomationNumber $geometry.Groups['cancel_height'].Value
        }
        Delete = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $geometry.Groups['delete_x'].Value
            Y = Convert-HenkaAutomationNumber $geometry.Groups['delete_y'].Value
            Width = Convert-HenkaAutomationNumber $geometry.Groups['delete_width'].Value
            Height = Convert-HenkaAutomationNumber $geometry.Groups['delete_height'].Value
        }
        Previous = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $geometry.Groups['previous_x'].Value
            Y = Convert-HenkaAutomationNumber $geometry.Groups['previous_y'].Value
            Width = Convert-HenkaAutomationNumber $geometry.Groups['previous_width'].Value
            Height = Convert-HenkaAutomationNumber $geometry.Groups['previous_height'].Value
        }
        Next = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $geometry.Groups['next_x'].Value
            Y = Convert-HenkaAutomationNumber $geometry.Groups['next_y'].Value
            Width = Convert-HenkaAutomationNumber $geometry.Groups['next_width'].Value
            Height = Convert-HenkaAutomationNumber $geometry.Groups['next_height'].Value
        }
        Line = $line
    }
}

function Get-SceneStartupSelectionResult {
    param([Parameter(Mandatory = $true)][string]$Path)

    $line = Get-LastLogRegexMatch -Path $Path `
        -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_startup_scene [^\r\n]*$'
    if ($null -eq $line) { return $null }
    $fieldNames = @('action', 'result', 'relative_path', 'current_scene_path', 'pending')
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $line.Value `
        -EventName 'scene_startup_scene' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or $fields.action -ne 'set' -or
        $fields.result -notmatch '^-?\d+$') {
        return $null
    }
    return $fields
}

function Invoke-SceneOpenCatalogPage {
    param(
        [Parameter(Mandatory = $true)][hashtable]$Context,
        [Parameter(Mandatory = $true)][pscustomobject]$Panel,
        [Parameter(Mandatory = $true)][ValidateSet('previous', 'next')][string]$Direction,
        [ValidateSet('open', 'duplicate')][string]$Mode = 'open'
    )

    $catalog = Get-SceneOpenCatalogControls -Path $Context.StdoutPath -Mode $Mode
    if ($null -eq $catalog -or $catalog.Result -ne 0 -or $catalog.Stale -ne 0) {
        throw "The product did not expose a current, successful $Mode scene catalog before page navigation."
    }
    $pageDelta = if ($Direction -eq 'next') { 1 } else { -1 }
    $expectedPage = $catalog.Page + $pageDelta
    if ($expectedPage -lt 0 -or $expectedPage -ge $catalog.PageCount) {
        throw "Open Scene $Direction navigation was requested outside the current page bounds."
    }
    $control = if ($Direction -eq 'next') { $catalog.Next } else { $catalog.Previous }
    if ($control.Width -le 0.0 -or $control.Height -le 0.0 -or
        $control.X -lt ($Panel.X - 0.5) -or
        $control.Y -lt ($Panel.Y - 0.5) -or
        ($control.X + $control.Width) -gt ($Panel.X + $Panel.Width + 0.5) -or
        ($control.Y + $control.Height) -gt ($Panel.Y + $Panel.Height + 0.5)) {
        throw "The product-reported $Mode scene $Direction control was outside visible Object Details."
    }

    $pageOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt `
        -EventPath $Context.AutomationInputPath `
        -X ($control.X + ($control.Width * 0.5)) `
        -Y ($control.Y + ($control.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern ('catalog_page=' + $expectedPage + '\b') `
            -StartingOffset $pageOffset `
            -TimeoutMilliseconds 10000)) {
        throw "The real $Mode scene $Direction control did not advance the catalog page."
    }

    $updated = Get-SceneOpenCatalogControls -Path $Context.StdoutPath -Mode $Mode
    if ($null -eq $updated -or $updated.Result -ne 0 -or $updated.Stale -ne 0 -or
        $updated.Page -ne $expectedPage -or $updated.PageCount -ne $catalog.PageCount -or
        $updated.RelativePathEmpty -ne $catalog.RelativePathEmpty -or
        $updated.RelativePath -ne $catalog.RelativePath -or
        $updated.SourceSelected -ne $catalog.SourceSelected -or
        $updated.SourcePath -ne $catalog.SourcePath) {
        throw "$Mode scene $Direction changed the page without preserving the current catalog/path/source state."
    }
    return $updated
}

function Invoke-SceneOpenCatalogFilter {
    param(
        [Parameter(Mandatory = $true)][hashtable]$Context,
        [Parameter(Mandatory = $true)][string]$FilterText,
        [Parameter(Mandatory = $true)][string]$ExpectedPath,
        [Parameter(Mandatory = $true)][pscustomobject]$Panel
    )

    $controls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $controls -or
        [int]$controls.Groups['relative_path_empty'].Value -ne 1) {
        throw 'A fresh empty Open Scene path field was unavailable before filtering.'
    }
    $path = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $controls.Groups['path_x'].Value
        Y = Convert-HenkaAutomationNumber $controls.Groups['path_y'].Value
        Width = Convert-HenkaAutomationNumber $controls.Groups['path_width'].Value
        Height = Convert-HenkaAutomationNumber $controls.Groups['path_height'].Value
    }
    if ($path.Width -le 0.0 -or $path.Height -le 0.0 -or
        $path.X -lt ($Panel.X - 0.5) -or $path.Y -lt ($Panel.Y - 0.5) -or
        ($path.X + $path.Width) -gt ($Panel.X + $Panel.Width + 0.5) -or
        ($path.Y + $path.Height) -gt ($Panel.Y + $Panel.Height + 0.5)) {
        throw 'The current Open Scene path-field hit region escaped visible Object Details.'
    }

    $filterOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt `
        -EventPath $Context.AutomationInputPath `
        -X ($path.X + ($path.Width * 0.5)) `
        -Y ($path.Y + ($path.Height * 0.5))
    Send-HenkaAutomationText `
        -EventPath $Context.AutomationInputPath `
        -Text $FilterText
    $filterPattern = New-HenkaScenePathEditorStatePattern `
        -Mode 'open' `
        -RelativePath $FilterText
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern $filterPattern `
            -StartingOffset $filterOffset `
            -TimeoutMilliseconds 10000)) {
        throw 'The real Open Scene path-field input did not produce the expected single filtered catalog entry.'
    }

    $filtered = Get-SceneOpenCatalogControls -Path $Context.StdoutPath
    if ($null -eq $filtered -or $filtered.RelativePathEmpty -ne 0 -or
        $filtered.RelativePath -ne $FilterText -or
        $filtered.Result -ne 0 -or $filtered.Stale -ne 0 -or
        $filtered.Count -ne 1 -or $filtered.Page -ne 0 -or $filtered.PageCount -ne 1 -or
        -not [string]::Equals(
            $filtered.Rows[0].Path,
            $ExpectedPath,
            [System.StringComparison]::Ordinal)) {
        throw "Open Scene filter state did not resolve to the expected canonical catalog entry '$ExpectedPath'."
    }
    return $filtered
}

function Invoke-SceneOpenCatalogSelection {
    param(
        [Parameter(Mandatory = $true)][hashtable]$Context,
        [Parameter(Mandatory = $true)][string]$RelativePath,
        [Parameter(Mandatory = $true)][pscustomobject]$Panel,
        [ValidateSet('open', 'duplicate')][string]$Mode = 'open'
    )

    for ($pageAttempt = 0; $pageAttempt -lt 43; $pageAttempt++) {
        $catalog = Get-SceneOpenCatalogControls -Path $Context.StdoutPath -Mode $Mode
        if ($null -eq $catalog -or $catalog.Count -le 0 -or
            $catalog.Result -ne 0 -or $catalog.Stale -ne 0) {
            throw "The product did not expose a current, successful $Mode scene catalog."
        }
        foreach ($row in $catalog.Rows) {
            if ([string]::Equals(
                    $row.Path,
                    $RelativePath,
                    [System.StringComparison]::OrdinalIgnoreCase)) {
                $selectedFromPage = $catalog.Page
                $selectedFromPageCount = $catalog.PageCount
                if ($row.Width -le 0.0 -or $row.Height -le 0.0 -or
                    $row.X -lt ($Panel.X - 0.5) -or
                    $row.Y -lt ($Panel.Y - 0.5) -or
                    ($row.X + $row.Width) -gt ($Panel.X + $Panel.Width + 0.5) -or
                    ($row.Y + $row.Height) -gt ($Panel.Y + $Panel.Height + 0.5)) {
                    throw "The selected $Mode scene catalog row was outside visible Object Details."
                }
                $selectionOffset = Get-FileLengthSafe -Path $Context.StdoutPath
                Send-HenkaAutomationClickAt `
                    -EventPath $Context.AutomationInputPath `
                    -X ($row.X + ($row.Width * 0.5)) `
                    -Y ($row.Y + ($row.Height * 0.5))
                $selectedPathPattern = if ($Mode -eq 'open') {
                    New-HenkaScenePathEditorStatePattern `
                        -Mode 'open' `
                        -RelativePath $RelativePath
                }
                else {
                    '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_path_editor_controls ' +
                    '(?=[^\r\n]*\bvisible=1(?:\s|$))' +
                    '(?=[^\r\n]*\bmode=duplicate(?:\s|$))' +
                    '(?=[^\r\n]*\bsource_selected=1(?:\s|$))' +
                    '(?=[^\r\n]*\bsource_path=' + [Regex]::Escape($RelativePath) + '(?:\s|$))' +
                    '[^\r\n]*$'
                }
                if (-not (Wait-FileContainsAfterOffset `
                        -Path $Context.StdoutPath `
                        -Pattern $selectedPathPattern `
                        -StartingOffset $selectionOffset `
                        -TimeoutMilliseconds 10000)) {
                    throw "A real catalog-row click did not publish the selected canonical $Mode scene path."
                }
                $selected = Get-SceneOpenCatalogControls -Path $Context.StdoutPath -Mode $Mode
                if ($null -eq $selected -or ($Mode -eq 'open' -and
                    -not [string]::Equals(
                        $selected.RelativePath,
                        $RelativePath,
                        [System.StringComparison]::OrdinalIgnoreCase)) -or
                    ($Mode -eq 'duplicate' -and
                        ($selected.SourceSelected -ne 1 -or
                         -not [string]::Equals(
                             $selected.SourcePath,
                             $RelativePath,
                             [System.StringComparison]::Ordinal)))) {
                    throw "The $Mode scene path state did not match the clicked catalog entry."
                }
                $selected | Add-Member -NotePropertyName SelectedFromPage `
                    -NotePropertyValue $selectedFromPage
                $selected | Add-Member -NotePropertyName SelectedFromPageCount `
                    -NotePropertyValue $selectedFromPageCount
                return $selected
            }
        }

        if ($catalog.PageCount -le 1 -or
            $catalog.Page + 1 -ge $catalog.PageCount) {
            break
        }
        $catalog = Invoke-SceneOpenCatalogPage `
            -Context $Context `
            -Panel $Panel `
            -Direction 'next' `
            -Mode $Mode
    }
    throw "The packaged $Mode scene catalog did not contain the required saved scene '$RelativePath'."
}

function Test-HenkaSceneWorkflowRectInsidePanel {
    param(
        [Parameter(Mandatory = $true)][pscustomobject]$Rectangle,
        [Parameter(Mandatory = $true)][pscustomobject]$Panel
    )

    return $Rectangle.Width -gt 0.0 -and $Rectangle.Height -gt 0.0 -and
        $Rectangle.X -ge ($Panel.X - 0.5) -and
        $Rectangle.Y -ge ($Panel.Y - 0.5) -and
        ($Rectangle.X + $Rectangle.Width) -le ($Panel.X + $Panel.Width + 0.5) -and
        ($Rectangle.Y + $Rectangle.Height) -le ($Panel.Y + $Panel.Height + 0.5)
}

function Invoke-HenkaPackagedDuplicateSceneWorkflow {
    [CmdletBinding()]
    param([Parameter(Mandatory = $true)][hashtable]$Context)

    $runtimeRoot = [System.IO.Path]::GetFullPath([string]$Context.RuntimeDirectory).TrimEnd('\') + '\'
    $projectManifestPath = [System.IO.Path]::GetFullPath([string]$Context.ProjectManifestPath)
    $projectRoot = [System.IO.Path]::GetFullPath((Split-Path -Parent $projectManifestPath))
    $projectPrefix = $projectRoot.TrimEnd('\') + '\'
    $savedScenePath = [System.IO.Path]::GetFullPath([string]$Context.SavedScenePath)
    $savedSceneRelativePath = [string]$Context.SavedSceneRelativePath
    if ([string]::IsNullOrWhiteSpace($savedSceneRelativePath) -or
        -not $projectManifestPath.StartsWith($runtimeRoot, [System.StringComparison]::OrdinalIgnoreCase) -or
        -not $savedScenePath.StartsWith($projectPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw 'The Duplicate Scene source or project manifest was outside the owned packaged project.'
    }

    $sourceFullPath = [System.IO.Path]::GetFullPath((Join-Path $projectRoot ($savedSceneRelativePath -replace '/', '\')))
    if (-not [string]::Equals(
            $sourceFullPath,
            $savedScenePath,
            [System.StringComparison]::OrdinalIgnoreCase) -or
        -not (Test-Path -LiteralPath $sourceFullPath -PathType Leaf) -or
        -not (Test-Path -LiteralPath $projectManifestPath -PathType Leaf)) {
        throw 'The Duplicate Scene relative source did not resolve to the saved scene in the owned project.'
    }

    $sourceHash = (Get-FileHash -LiteralPath $sourceFullPath -Algorithm SHA256).Hash
    $manifestHash = (Get-FileHash -LiteralPath $projectManifestPath -Algorithm SHA256).Hash
    if ($sourceHash -ne [string]$Context.SavedSceneHash -or
        $manifestHash -ne [string]$Context.ProjectManifestHash) {
        throw 'The saved source or project manifest changed before packaged Duplicate Scene validation.'
    }

    $destinationRelativePath = 'GoldenPathDuplicateScene.hscene'
    $destinationFullPath = [System.IO.Path]::GetFullPath((Join-Path $projectRoot $destinationRelativePath))
    if (-not $destinationFullPath.StartsWith($projectPrefix, [System.StringComparison]::OrdinalIgnoreCase) -or
        (Test-Path -LiteralPath $destinationFullPath)) {
        throw 'The Duplicate Scene destination was outside the project or already existed; no overwrite is permitted.'
    }

    $actionLineMatch = Get-LastLogRegexMatch -Path $Context.StdoutPath `
        -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_document_action_controls [^\r\n]*$'
    if ($null -eq $actionLineMatch) {
        throw 'Current Scene Document actions were unavailable before packaged Duplicate Scene.'
    }
    $beforeActionFields = ConvertFrom-HenkaSceneDocumentActionControlsLine -Line $actionLineMatch.Value
    $actions = Get-SceneDocumentActionControls -Path $Context.StdoutPath
    $panelMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $beforeActionFields -or $null -eq $actions -or $null -eq $panelMatch) {
        throw 'Current Duplicate Scene action or visible Object Details geometry was invalid.'
    }
    $panel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $panelMatch.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $panelMatch.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $panelMatch.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $panelMatch.Groups['height'].Value
    }
    $duplicateButton = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $actions.Groups['duplicate_scene_x'].Value
        Y = Convert-HenkaAutomationNumber $actions.Groups['duplicate_scene_y'].Value
        Width = Convert-HenkaAutomationNumber $actions.Groups['duplicate_scene_width'].Value
        Height = Convert-HenkaAutomationNumber $actions.Groups['duplicate_scene_height'].Value
    }
    if (-not (Test-HenkaSceneWorkflowRectInsidePanel -Rectangle $duplicateButton -Panel $panel)) {
        throw 'The product-reported Duplicate Scene control was outside visible Object Details.'
    }

    $openOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt `
        -EventPath $Context.AutomationInputPath `
        -X ($duplicateButton.X + ($duplicateButton.Width * 0.5)) `
        -Y ($duplicateButton.Y + ($duplicateButton.Height * 0.5))
    $duplicateFormPattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_path_editor_controls ' +
        '(?=[^\r\n]*\bvisible=1(?:\s|$))(?=[^\r\n]*\bmode=duplicate(?:\s|$))[^\r\n]*$'
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern $duplicateFormPattern `
            -StartingOffset $openOffset `
            -TimeoutMilliseconds 10000)) {
        throw 'The real Duplicate Scene control did not open the duplicate path editor.'
    }

    $catalog = Get-SceneOpenCatalogControls -Path $Context.StdoutPath -Mode 'duplicate'
    $panelMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $catalog -or $catalog.Result -ne 0 -or $catalog.Stale -ne 0 -or
        $catalog.Count -le 0 -or $catalog.PageCount -le 0 -or
        $catalog.Page -lt 0 -or $catalog.Page -ge $catalog.PageCount -or
        $null -eq $panelMatch) {
        throw 'The real Duplicate Scene catalog did not provide a current valid source list.'
    }
    $panel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $panelMatch.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $panelMatch.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $panelMatch.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $panelMatch.Groups['height'].Value
    }
    foreach ($control in @($catalog.Path, $catalog.Confirm, $catalog.Cancel)) {
        if (-not (Test-HenkaSceneWorkflowRectInsidePanel -Rectangle $control -Panel $panel)) {
            throw 'A Duplicate Scene path-editor control escaped visible Object Details.'
        }
    }

    $formScreenshot = Join-Path $Context.RuntimeDirectory 'duplicate-scene-source-picker.png'
    $null = Save-HenkaProductFramebufferScreenshot `
        -Process $Context.Process `
        -StdoutPath $Context.StdoutPath `
        -CaptureDirectory $Context.FrameCaptureDirectory `
        -RequestFile $Context.FrameCaptureRequestPath `
        -Description 'Packaged Duplicate Scene source picker' `
        -DestinationPath $formScreenshot

    $selectedSource = Invoke-SceneOpenCatalogSelection `
        -Context $Context `
        -RelativePath $savedSceneRelativePath `
        -Panel $panel `
        -Mode 'duplicate'
    if ($selectedSource.SourceSelected -ne 1 -or
        -not [string]::Equals(
            $selectedSource.SourcePath,
            $savedSceneRelativePath,
            [System.StringComparison]::Ordinal)) {
        throw 'A real Duplicate Scene row click did not select the saved source scene.'
    }
    $selectedScreenshot = Join-Path $Context.RuntimeDirectory 'duplicate-scene-selected-source.png'
    $null = Save-HenkaProductFramebufferScreenshot `
        -Process $Context.Process `
        -StdoutPath $Context.StdoutPath `
        -CaptureDirectory $Context.FrameCaptureDirectory `
        -RequestFile $Context.FrameCaptureRequestPath `
        -Description 'Packaged Duplicate Scene selected source' `
        -DestinationPath $selectedScreenshot

    $pathField = $selectedSource.Path
    if (-not (Test-HenkaSceneWorkflowRectInsidePanel -Rectangle $pathField -Panel $panel)) {
        throw 'The product-reported Duplicate Scene destination field was outside visible Object Details.'
    }
    Send-HenkaAutomationClickAt `
        -EventPath $Context.AutomationInputPath `
        -X ($pathField.X + ($pathField.Width * 0.5)) `
        -Y ($pathField.Y + ($pathField.Height * 0.5))
    Clear-HenkaTextField -EventPath $Context.AutomationInputPath
    $destinationInputOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationText `
        -EventPath $Context.AutomationInputPath `
        -Text $destinationRelativePath
    $destinationPattern = New-HenkaScenePathEditorStatePattern `
        -Mode 'duplicate' `
        -RelativePath $destinationRelativePath
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern $destinationPattern `
            -StartingOffset $destinationInputOffset `
            -TimeoutMilliseconds 10000)) {
        throw 'The packaged Duplicate Scene destination field did not consume the requested project-relative path.'
    }
    $readyCatalog = Get-SceneOpenCatalogControls -Path $Context.StdoutPath -Mode 'duplicate'
    if ($null -eq $readyCatalog -or $readyCatalog.RelativePath -ne $destinationRelativePath -or
        $readyCatalog.SourceSelected -ne 1 -or
        $readyCatalog.SourcePath -ne $savedSceneRelativePath -or
        -not (Test-HenkaSceneWorkflowRectInsidePanel -Rectangle $readyCatalog.Confirm -Panel $panel)) {
        throw 'Duplicate Scene lost its selected source, destination, or visible Copy action before commit.'
    }

    if ((Get-FileHash -LiteralPath $sourceFullPath -Algorithm SHA256).Hash -ne $sourceHash -or
        (Get-FileHash -LiteralPath $projectManifestPath -Algorithm SHA256).Hash -ne $manifestHash -or
        (Test-Path -LiteralPath $destinationFullPath)) {
        throw 'Duplicate Scene preflight detected changed source/manifest state or an occupied destination.'
    }
    $copyOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt `
        -EventPath $Context.AutomationInputPath `
        -X ($readyCatalog.Confirm.X + ($readyCatalog.Confirm.Width * 0.5)) `
        -Y ($readyCatalog.Confirm.Y + ($readyCatalog.Confirm.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_document_persistence action=duplicated result=0 [^\r\n]*$' `
            -StartingOffset $copyOffset `
            -TimeoutMilliseconds 15000)) {
        throw 'The real Duplicate Scene Copy action did not report a successful persistence result.'
    }

    $resultLineMatch = Get-LastLogRegexMatch -Path $Context.StdoutPath `
        -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_document_persistence action=duplicated [^\r\n]*$'
    $resultFieldNames = @(
        'action', 'result', 'source_path', 'destination_path',
        'active_path', 'document_object_count')
    $resultFields = if ($null -ne $resultLineMatch) {
        ConvertFrom-HenkaAutomationDiagnosticFields `
            -Line $resultLineMatch.Value `
            -EventName 'scene_document_persistence' `
            -FieldNames $resultFieldNames `
            -RequiredFieldNames $resultFieldNames
    }
    else { $null }
    if ($null -eq $resultFields -or
        $resultFields.action -ne 'duplicated' -or $resultFields.result -ne '0' -or
        $resultFields.source_path -ne $savedSceneRelativePath -or
        $resultFields.destination_path -ne $destinationRelativePath) {
        throw 'Duplicate Scene did not report the selected source and destination in product-owned result telemetry.'
    }
    if (-not (Test-Path -LiteralPath $destinationFullPath -PathType Leaf) -or
        (Get-FileHash -LiteralPath $sourceFullPath -Algorithm SHA256).Hash -ne $sourceHash -or
        (Get-FileHash -LiteralPath $destinationFullPath -Algorithm SHA256).Hash -ne $sourceHash -or
        (Get-FileHash -LiteralPath $projectManifestPath -Algorithm SHA256).Hash -ne $manifestHash) {
        throw 'The copied scene bytes, original source, or project manifest did not match the pre-operation state.'
    }

    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_document_action_controls visible=1 [^\r\n]*$' `
            -StartingOffset $copyOffset `
            -TimeoutMilliseconds 10000)) {
        throw 'The editor did not return to the Scene Document actions after Duplicate Scene completed.'
    }
    $afterActionLine = Get-LastLogRegexMatch -Path $Context.StdoutPath `
        -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_document_action_controls visible=1 [^\r\n]*$'
    $afterActionFields = if ($null -ne $afterActionLine) {
        ConvertFrom-HenkaSceneDocumentActionControlsLine -Line $afterActionLine.Value
    }
    else { $null }
    if ($null -eq $afterActionFields -or
        -not (Test-HenkaDuplicateSceneEditorStatePreserved `
            -BeforeActionFields $beforeActionFields `
            -ResultFields $resultFields `
            -AfterActionFields $afterActionFields)) {
        throw 'The duplicate operation changed the active scene path, document count, selection identity, or saved-path state.'
    }

    $completeScreenshot = Join-Path $Context.RuntimeDirectory 'duplicate-scene-complete.png'
    $null = Save-HenkaProductFramebufferScreenshot `
        -Process $Context.Process `
        -StdoutPath $Context.StdoutPath `
        -CaptureDirectory $Context.FrameCaptureDirectory `
        -RequestFile $Context.FrameCaptureRequestPath `
        -Description 'Packaged Duplicate Scene completed with the active scene preserved' `
        -DestinationPath $completeScreenshot
    Write-Output '[pass] Packaged Duplicate Scene copied the selected saved scene through the real editor; active document, source bytes, and manifest remained unchanged.'
}

function Invoke-HenkaPackagedDeleteSceneWorkflow {
    [CmdletBinding()]
    param([Parameter(Mandatory = $true)][hashtable]$Context)

    $runtimeRoot = [System.IO.Path]::GetFullPath([string]$Context.RuntimeDirectory).TrimEnd('\') + '\'
    $projectManifestPath = [System.IO.Path]::GetFullPath([string]$Context.ProjectManifestPath)
    $projectRoot = [System.IO.Path]::GetFullPath((Split-Path -Parent $projectManifestPath))
    $projectPrefix = $projectRoot.TrimEnd('\') + '\'
    $targetRelativePath = 'GoldenPathDuplicateScene.hscene'
    $targetFullPath = [System.IO.Path]::GetFullPath((Join-Path $projectRoot $targetRelativePath))
    $savedScenePath = [System.IO.Path]::GetFullPath([string]$Context.SavedScenePath)
    if (-not $projectManifestPath.StartsWith($runtimeRoot, [System.StringComparison]::OrdinalIgnoreCase) -or
        -not $targetFullPath.StartsWith($projectPrefix, [System.StringComparison]::OrdinalIgnoreCase) -or
        -not $savedScenePath.StartsWith($projectPrefix, [System.StringComparison]::OrdinalIgnoreCase) -or
        -not (Test-Path -LiteralPath $targetFullPath -PathType Leaf) -or
        -not (Test-Path -LiteralPath $projectManifestPath -PathType Leaf)) {
        throw '[HARNESS/PREFLIGHT] The Delete Scene fixture or manifest was missing or outside the owned packaged project.'
    }

    $manifestHash = (Get-FileHash -LiteralPath $projectManifestPath -Algorithm SHA256).Hash
    if ($manifestHash -ne [string]$Context.ProjectManifestHash) {
        throw '[HARNESS/PREFLIGHT] The packaged project manifest changed before Delete Scene validation.'
    }
    $manifestText = Get-Content -LiteralPath $projectManifestPath -Raw
    $startupMatch = [Regex]::Match($manifestText, '(?m)^startup_scene=(?<path>[^\r\n]+)$')
    if (-not $startupMatch.Success -or
        [string]::Equals($startupMatch.Groups['path'].Value, $targetRelativePath, [StringComparison]::OrdinalIgnoreCase)) {
        throw '[HARNESS/PREFLIGHT] Delete Scene target is missing startup-scene evidence or is the configured startup scene.'
    }
    $targetHash = (Get-FileHash -LiteralPath $targetFullPath -Algorithm SHA256).Hash
    $sourceHash = (Get-FileHash -LiteralPath $savedScenePath -Algorithm SHA256).Hash
    if ($targetHash -ne $sourceHash) {
        throw '[HARNESS/PREFLIGHT] The run-owned deletion target no longer matches the saved scene used to create it.'
    }

    $sceneSnapshot = @{}
    foreach ($sceneFile in @(Get-ChildItem -LiteralPath $projectRoot -Filter '*.hscene' -File -Recurse)) {
        $fullPath = [System.IO.Path]::GetFullPath($sceneFile.FullName)
        if (-not $fullPath.StartsWith($projectPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
            throw '[HARNESS/PREFLIGHT] Scene inventory encountered a path outside the packaged project.'
        }
        $relative = $fullPath.Substring($projectPrefix.Length).Replace('\', '/')
        $sceneSnapshot[$relative] = (Get-FileHash -LiteralPath $fullPath -Algorithm SHA256).Hash
    }
    if (-not $sceneSnapshot.ContainsKey($targetRelativePath) -or $sceneSnapshot.Count -lt 2) {
        throw '[HARNESS/PREFLIGHT] The owned scene snapshot did not include both the target and a preserved scene.'
    }

    $beforeActionLine = Get-LastLogRegexMatch -Path $Context.StdoutPath `
        -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_document_action_controls visible=1 [^\r\n]*$'
    $beforeActionFields = if ($null -ne $beforeActionLine) {
        ConvertFrom-HenkaSceneDocumentActionControlsLine -Line $beforeActionLine.Value
    }
    else { $null }
    $actions = Get-SceneDocumentActionControls -Path $Context.StdoutPath
    $details = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    $activeSceneRelativePath = if ($null -ne $beforeActionFields) {
        [string]$beforeActionFields.active_path
    }
    else { '' }
    if ($null -eq $beforeActionFields -or $null -eq $actions -or $null -eq $details -or
        -not (Test-HenkaSceneDeleteActiveTargetSeparation `
            -ActiveRelativePath $activeSceneRelativePath `
            -TargetRelativePath $targetRelativePath `
            -KnownScenePaths @($sceneSnapshot.Keys))) {
        throw "[HARNESS/PREFLIGHT] Product telemetry must identify a saved active scene distinct from the Delete Scene target; active='$activeSceneRelativePath' target='$targetRelativePath'."
    }
    $panel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $details.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $details.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $details.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $details.Groups['height'].Value
    }
    $openButton = ConvertFrom-HenkaAutomationGeometryRectangle `
        -Geometry $actions -Prefix 'open_scene'
    if (-not (Test-HenkaSceneWorkflowRectInsidePanel -Rectangle $openButton -Panel $panel)) {
        throw '[PRODUCT/LAYOUT] The product-reported Open Scene hit target was outside visible Object Details.'
    }

    $selectionRow = Get-HenkaSceneObjectsUnselectedVisibleRow `
        -Path $Context.StdoutPath `
        -ExcludedEntity ([string]$beforeActionFields.selected_entity)
    if ($null -eq $selectionRow) {
        if ([int]$beforeActionFields.document_object_count -ne 0 -or
            [int]$beforeActionFields.selection_present -ne 0 -or
            [string]$beforeActionFields.selected_entity -ne '0') {
            throw '[HARNESS/GEOMETRY] A non-empty active scene had no current unselected Scene Objects row for the modal-blocking selection check.'
        }
    }
    else {
        $selectionClickOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
            -X ($selectionRow.Rect.X + ($selectionRow.Rect.Width * 0.5)) `
            -Y ($selectionRow.Rect.Y + ($selectionRow.Rect.Height * 0.5))
        $selectionConsumption = Wait-HenkaAutomationClickConsumedAfterOffset `
            -Path $Context.StdoutPath `
            -StartingOffset $selectionClickOffset `
            -TimeoutMilliseconds 10000
        $selectionClickPattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_click entity=' +
            [Regex]::Escape([string]$selectionRow.Entity) + ' [^\r\n]* selected_entity=' +
            [Regex]::Escape([string]$selectionRow.Entity) + ' selected=1\.$'
        if ($null -eq $selectionConsumption -or -not $selectionConsumption.Consumed -or
            -not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
                -Pattern $selectionClickPattern `
                -StartingOffset $selectionClickOffset -TimeoutMilliseconds 10000)) {
            throw '[PRODUCT/SCENE_OBJECT_SELECTION] The real Scene Objects row did not consume the click and select its canonical entity.'
        }
        $beforeActionFields.selected_entity = [string]$selectionRow.Entity
        $beforeActionFields.selection_present = '1'
    }

    $openOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
        -X ($openButton.X + ($openButton.Width * 0.5)) `
        -Y ($openButton.Y + ($openButton.Height * 0.5))
    $openPattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_path_editor_controls ' +
        '(?=[^\r\n]*\bvisible=1(?:\s|$))(?=[^\r\n]*\bmode=open(?:\s|$))[^\r\n]*$'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $openPattern `
            -StartingOffset $openOffset -TimeoutMilliseconds 10000)) {
        throw '[PRODUCT/OPEN_SCENE] The real Open Scene control did not open the scene catalog.'
    }
    $details = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    $catalog = Get-SceneOpenCatalogControls -Path $Context.StdoutPath -Mode 'open'
    if ($null -eq $details -or $null -eq $catalog -or $catalog.Result -ne 0 -or
        $catalog.Stale -ne 0 -or $catalog.Count -ne $sceneSnapshot.Count) {
        throw '[PRODUCT/OPEN_SCENE] The current packaged scene catalog was not valid before deletion.'
    }
    $panel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $details.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $details.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $details.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $details.Groups['height'].Value
    }
    $deleteButton = $catalog.Delete
    if (-not (Test-HenkaSceneWorkflowRectInsidePanel -Rectangle $deleteButton -Panel $panel)) {
        throw '[PRODUCT/LAYOUT] The selected Open Scene Delete hit target was outside visible Object Details.'
    }

    $selected = Invoke-SceneOpenCatalogSelection -Context $Context `
        -RelativePath $targetRelativePath -Panel $panel -Mode 'open'
    if ($selected.RelativePath -ne $targetRelativePath -or $selected.Result -ne 0 -or $selected.Stale -ne 0) {
        throw '[PRODUCT/SELECTION] A real scene-row click did not select the intended run-owned deletion target.'
    }
    $selectionScreenshot = Join-Path $Context.RuntimeDirectory 'delete-scene-selected-target.png'
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process `
        -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory `
        -RequestFile $Context.FrameCaptureRequestPath -Description 'Packaged Delete Scene selected target' `
        -DestinationPath $selectionScreenshot

    $requestOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
        -X ($selected.Delete.X + ($selected.Delete.Width * 0.5)) `
        -Y ($selected.Delete.Y + ($selected.Delete.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
            -Pattern ('(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_delete_request result=0 confirmation_active=1 selected_path=' + [Regex]::Escape($targetRelativePath) + '\.$') `
            -StartingOffset $requestOffset -TimeoutMilliseconds 10000)) {
        throw '[PRODUCT/DELETE_REQUEST] The real Delete Scene control did not open confirmation for the selected target.'
    }
    $confirmationPattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_delete_confirmation active=1 [^\r\n]*$'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $confirmationPattern `
            -StartingOffset $requestOffset -TimeoutMilliseconds 10000)) {
        throw '[PRODUCT/DELETE_CONFIRMATION] The product did not report its active deletion confirmation.'
    }
    $confirmationLine = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $confirmationPattern
    $confirmation = if ($null -ne $confirmationLine) {
        ConvertFrom-HenkaSceneDeleteConfirmationLine -Line $confirmationLine.Value
    }
    else { $null }
    if ($null -eq $confirmation -or $confirmation.Target -ne $targetRelativePath -or
        $confirmation.ConfirmAvailable -ne 1 -or
        -not (Test-HenkaSceneWorkflowRectInsidePanel -Rectangle $confirmation.Confirm -Panel $confirmation.Panel) -or
        -not (Test-HenkaSceneWorkflowRectInsidePanel -Rectangle $confirmation.Keep -Panel $confirmation.Panel)) {
        throw '[PRODUCT/DELETE_CONFIRMATION] The confirmation did not expose the correct target and current in-panel Confirm/Keep controls.'
    }
    $confirmScreenshot = Join-Path $Context.RuntimeDirectory 'delete-scene-confirmation.png'
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process `
        -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory `
        -RequestFile $Context.FrameCaptureRequestPath -Description 'Packaged Delete Scene confirmation' `
        -DestinationPath $confirmScreenshot

    $modalRow = Get-HenkaSceneObjectsUnselectedVisibleRow `
        -Path $Context.StdoutPath `
        -ExcludedEntity ([string]$beforeActionFields.selected_entity) `
        -AvoidRect $confirmation.Panel
    $modalClickPoint = $null
    $modalRowEntity = $null
    $modalTargetDescription = ''
    if ($null -ne $modalRow -and $modalRow.LogIndex -gt $confirmationLine.Index) {
        $modalClickPoint = [PSCustomObject]@{
            X = $modalRow.Rect.X + ($modalRow.Rect.Width * 0.5)
            Y = $modalRow.Rect.Y + ($modalRow.Rect.Height * 0.5)
        }
        $modalRowEntity = [string]$modalRow.Entity
        $modalTargetDescription = 'unselected Scene Objects row'
    }
    else {
        $sceneObjectsMatch = Get-SceneObjectsGeometry -Path $Context.StdoutPath
        if ($null -eq $sceneObjectsMatch) {
            throw '[HARNESS/GEOMETRY] The current product-reported Scene Objects panel was unavailable for the empty-scene modal-blocking check.'
        }
        $sceneObjectsPanel = [PSCustomObject]@{
            X = Convert-HenkaAutomationNumber $sceneObjectsMatch.Groups['x'].Value
            Y = Convert-HenkaAutomationNumber $sceneObjectsMatch.Groups['y'].Value
            Width = Convert-HenkaAutomationNumber $sceneObjectsMatch.Groups['width'].Value
            Height = Convert-HenkaAutomationNumber $sceneObjectsMatch.Groups['height'].Value
        }
        $confirmFrame = [System.Drawing.Image]::FromFile($confirmScreenshot)
        try {
            $framebufferWidth = $confirmFrame.Width
            $framebufferHeight = $confirmFrame.Height
        }
        finally {
            $confirmFrame.Dispose()
        }
        $addCubePoint = Get-HenkaSceneObjectsControlClickPoint `
            -Path $Context.StdoutPath `
            -Id 'add_cube' `
            -ExpectedAssetOpen $false `
            -SceneObjects $sceneObjectsPanel `
            -FramebufferWidth $framebufferWidth `
            -FramebufferHeight $framebufferHeight `
            -AfterLogIndex $confirmationLine.Index `
            -StateWaitTimeoutMilliseconds 5000
        $addCubeRect = $addCubePoint.Rect
        $addCubeCenterOutsideModal =
            $addCubePoint.X -lt $confirmation.Panel.X -or
            $addCubePoint.X -gt ($confirmation.Panel.X + $confirmation.Panel.Width) -or
            $addCubePoint.Y -lt $confirmation.Panel.Y -or
            $addCubePoint.Y -gt ($confirmation.Panel.Y + $confirmation.Panel.Height)
        if (-not $addCubeCenterOutsideModal -or
            -not (Test-HenkaSceneWorkflowRectInsidePanel `
                -Rectangle $addCubeRect -Panel $confirmation.Viewport)) {
            throw '[PRODUCT/LAYOUT] The current Add Cube hit target was not wholly visible outside the active deletion modal and inside the product-reported viewport.'
        }
        $modalClickPoint = [PSCustomObject]@{ X = $addCubePoint.X; Y = $addCubePoint.Y }
        $modalTargetDescription = 'Add Cube control'
    }
    $modalSelectionOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
        -X $modalClickPoint.X `
        -Y $modalClickPoint.Y
    $modalClickConsumption = Wait-HenkaAutomationClickConsumedAfterOffset `
        -Path $Context.StdoutPath `
        -StartingOffset $modalSelectionOffset `
        -TimeoutMilliseconds 10000
    $modalDownPattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_delete_modal_input frame=\d+ active_before=1 active_after=1 left_pressed=1 left_released=0 selected_entity=' +
        [Regex]::Escape([string]$beforeActionFields.selected_entity) + '\.$'
    $modalUpPattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_delete_modal_input frame=\d+ active_before=1 active_after=1 left_pressed=0 left_released=1 selected_entity=' +
        [Regex]::Escape([string]$beforeActionFields.selected_entity) + '\.$'
    if ($null -eq $modalClickConsumption -or -not $modalClickConsumption.Consumed -or
        -not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
            -Pattern $modalDownPattern `
            -StartingOffset $modalSelectionOffset -TimeoutMilliseconds 10000) -or
        -not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
            -Pattern $modalUpPattern `
            -StartingOffset $modalSelectionOffset -TimeoutMilliseconds 10000)) {
        throw '[PRODUCT/DELETE_MODAL_INPUT] The real Scene Objects click was not consumed as ordered move/down/up input while deletion confirmation remained active.'
    }
    $modalDownLine = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $modalDownPattern
    $modalUpLine = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $modalUpPattern
    $modalDown = if ($null -ne $modalDownLine) {
        ConvertFrom-HenkaSceneDeleteModalInputLine -Line $modalDownLine.Value
    }
    else { $null }
    $modalUp = if ($null -ne $modalUpLine) {
        ConvertFrom-HenkaSceneDeleteModalInputLine -Line $modalUpLine.Value
    }
    else { $null }
    if ($null -eq $modalDown -or $null -eq $modalUp -or
        $modalDown.ActiveAfter -ne 1 -or $modalUp.ActiveAfter -ne 1 -or
        $modalDown.SelectedEntity -ne $beforeActionFields.selected_entity -or
        $modalUp.SelectedEntity -ne $beforeActionFields.selected_entity -or
        $modalDown.Frame -ge $modalUp.Frame -or
        $modalDownLine.Index -ge $modalUpLine.Index -or
        ($null -ne $modalRowEntity -and $modalRowEntity -eq $beforeActionFields.selected_entity) -or
        (Get-FileHash -LiteralPath $targetFullPath -Algorithm SHA256).Hash -ne $targetHash -or
        (Get-FileHash -LiteralPath $projectManifestPath -Algorithm SHA256).Hash -ne $manifestHash -or
        (Get-FileHash -LiteralPath $savedScenePath -Algorithm SHA256).Hash -ne $sourceHash) {
        throw "[PRODUCT/DELETE_MODAL_INPUT] Clicking the real underlying Scene Objects $modalTargetDescription changed selection, closed the modal, or mutated a protected scene file or manifest."
    }
    $modalBlockedScreenshot = Join-Path $Context.RuntimeDirectory 'delete-scene-modal-blocked-background.png'
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process `
        -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory `
        -RequestFile $Context.FrameCaptureRequestPath `
        -Description ("Packaged Delete Scene modal remained active after a real click on the underlying Scene Objects " + $modalTargetDescription) `
        -DestinationPath $modalBlockedScreenshot

    $cancelOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
        -X ($confirmation.Keep.X + ($confirmation.Keep.Width * 0.5)) `
        -Y ($confirmation.Keep.Y + ($confirmation.Keep.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
            -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_delete_result action=cancel [^\r\n]*$' `
            -StartingOffset $cancelOffset -TimeoutMilliseconds 10000)) {
        throw '[PRODUCT/DELETE_CANCEL] The real Keep Scene action did not cancel deletion.'
    }
    $cancelLine = Get-LastLogRegexMatch -Path $Context.StdoutPath `
        -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_delete_result action=cancel [^\r\n]*$'
    $deleteResultFields = @('action', 'result', 'deleted', 'target', 'active_path', 'object_count', 'selected_entity')
    $cancelFields = if ($null -ne $cancelLine) {
        ConvertFrom-HenkaAutomationDiagnosticFields -Line $cancelLine.Value `
            -EventName 'scene_delete_result' -FieldNames $deleteResultFields `
            -RequiredFieldNames $deleteResultFields
    }
    else { $null }
    if ($null -eq $cancelFields -or $cancelFields.result -ne '0' -or
        $cancelFields.deleted -ne '0' -or $cancelFields.target -ne $targetRelativePath -or
        $cancelFields.active_path -ne $beforeActionFields.active_path -or
        $cancelFields.object_count -ne $beforeActionFields.document_object_count -or
        $cancelFields.selected_entity -ne $beforeActionFields.selected_entity -or
        -not (Test-Path -LiteralPath $targetFullPath -PathType Leaf) -or
        (Get-FileHash -LiteralPath $targetFullPath -Algorithm SHA256).Hash -ne $targetHash -or
        (Get-FileHash -LiteralPath $projectManifestPath -Algorithm SHA256).Hash -ne $manifestHash) {
        throw '[PRODUCT/DELETE_CANCEL] Cancel failed to preserve the target, manifest, active scene, document count, or selection.'
    }
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $openPattern `
            -StartingOffset $cancelOffset -TimeoutMilliseconds 10000)) {
        throw '[HARNESS/GEOMETRY] The real picker did not re-report current geometry after the modal closed.'
    }
    $cancelledCatalog = Get-SceneOpenCatalogControls -Path $Context.StdoutPath -Mode 'open'
    $cancelledTargetVisible = $false
    if ($null -ne $cancelledCatalog) {
        foreach ($row in $cancelledCatalog.Rows) {
            if ([string]::Equals(
                    [string]$row.Path,
                    $targetRelativePath,
                    [System.StringComparison]::OrdinalIgnoreCase)) {
                $cancelledTargetVisible = $true
                break
            }
        }
    }
    if ($null -eq $cancelledCatalog -or $cancelledCatalog.Result -ne 0 -or
        $cancelledCatalog.Stale -ne 0 -or
        $cancelledCatalog.Count -ne $selected.Count -or
        $cancelledCatalog.Page -ne $selected.Page -or
        $cancelledCatalog.PageCount -ne $selected.PageCount -or
        -not [string]::Equals(
            [string]$cancelledCatalog.RelativePath,
            $targetRelativePath,
            [System.StringComparison]::OrdinalIgnoreCase) -or
        -not $cancelledTargetVisible) {
        throw '[PRODUCT/DELETE_CANCEL] Cancel did not restore the selected target in the unchanged scene catalog.'
    }
    $cancelScreenshot = Join-Path $Context.RuntimeDirectory 'delete-scene-cancelled.png'
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process `
        -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory `
        -RequestFile $Context.FrameCaptureRequestPath -Description 'Packaged Delete Scene canceled without changing the target' `
        -DestinationPath $cancelScreenshot

    $confirmRequestOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
        -X ($cancelledCatalog.Delete.X + ($cancelledCatalog.Delete.Width * 0.5)) `
        -Y ($cancelledCatalog.Delete.Y + ($cancelledCatalog.Delete.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
            -Pattern ('(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_delete_request result=0 confirmation_active=1 selected_path=' + [Regex]::Escape($targetRelativePath) + '\.$') `
            -StartingOffset $confirmRequestOffset -TimeoutMilliseconds 10000)) {
        throw '[PRODUCT/DELETE_REQUEST] A fresh real Delete click did not reopen confirmation after Cancel.'
    }
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $confirmationPattern `
            -StartingOffset $confirmRequestOffset -TimeoutMilliseconds 10000)) {
        throw '[PRODUCT/DELETE_CONFIRMATION] The second confirmation did not report current product geometry.'
    }
    $confirmationLine = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $confirmationPattern
    $confirmation = if ($null -ne $confirmationLine) {
        ConvertFrom-HenkaSceneDeleteConfirmationLine -Line $confirmationLine.Value
    }
    else { $null }
    if ($null -eq $confirmation -or $confirmation.Target -ne $targetRelativePath -or
        $confirmation.ConfirmAvailable -ne 1 -or
        -not (Test-HenkaSceneWorkflowRectInsidePanel -Rectangle $confirmation.Confirm -Panel $confirmation.Panel)) {
        throw '[PRODUCT/DELETE_CONFIRMATION] The second confirmation target or current Confirm geometry was invalid.'
    }
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process `
        -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory `
        -RequestFile $Context.FrameCaptureRequestPath -Description 'Packaged Delete Scene confirmation before commit' `
        -DestinationPath (Join-Path $Context.RuntimeDirectory 'delete-scene-confirm-before.png')

    $deleteOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
        -X ($confirmation.Confirm.X + ($confirmation.Confirm.Width * 0.5)) `
        -Y ($confirmation.Confirm.Y + ($confirmation.Confirm.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
            -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_delete_result action=confirm [^\r\n]*$' `
            -StartingOffset $deleteOffset -TimeoutMilliseconds 15000)) {
        throw '[PRODUCT/DELETE_CONFIRM] The real confirmation action produced no deletion result.'
    }
    $deleteLine = Get-LastLogRegexMatch -Path $Context.StdoutPath `
        -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_delete_result action=confirm [^\r\n]*$'
    $deleteFields = if ($null -ne $deleteLine) {
        ConvertFrom-HenkaAutomationDiagnosticFields -Line $deleteLine.Value `
            -EventName 'scene_delete_result' -FieldNames $deleteResultFields `
            -RequiredFieldNames $deleteResultFields
    }
    else { $null }
    if ($null -eq $deleteFields) {
        throw '[PRODUCT/DELETE_RESULT_TELEMETRY] The confirmation result omitted or malformed required fields, including the authoritative selected entity.'
    }
    if ($deleteFields.result -ne '0' -or
        $deleteFields.deleted -ne '1' -or $deleteFields.target -ne $targetRelativePath -or
        $deleteFields.active_path -ne $beforeActionFields.active_path -or
        $deleteFields.object_count -ne $beforeActionFields.document_object_count -or
        $deleteFields.selected_entity -ne $beforeActionFields.selected_entity -or
        (Test-Path -LiteralPath $targetFullPath) -or
        (Get-FileHash -LiteralPath $projectManifestPath -Algorithm SHA256).Hash -ne $manifestHash -or
        (Get-FileHash -LiteralPath $savedScenePath -Algorithm SHA256).Hash -ne $sourceHash) {
        throw '[PRODUCT/DELETE_CONFIRM] Confirm did not delete only the selected scene while preserving the active document and manifest.'
    }
    $remainingScenes = @(Get-ChildItem -LiteralPath $projectRoot -Filter '*.hscene' -File -Recurse)
    if ($remainingScenes.Count -ne ($sceneSnapshot.Count - 1)) {
        throw '[PRODUCT/DELETE_CONFIRM] The project scene-file count did not decrease by exactly one.'
    }
    foreach ($relative in $sceneSnapshot.Keys) {
        if ([string]::Equals($relative, $targetRelativePath, [StringComparison]::OrdinalIgnoreCase)) { continue }
        $remainingPath = [System.IO.Path]::GetFullPath((Join-Path $projectRoot ($relative -replace '/', '\')))
        if (-not $remainingPath.StartsWith($projectPrefix, [System.StringComparison]::OrdinalIgnoreCase) -or
            -not (Test-Path -LiteralPath $remainingPath -PathType Leaf) -or
            (Get-FileHash -LiteralPath $remainingPath -Algorithm SHA256).Hash -ne $sceneSnapshot[$relative]) {
            throw "[PRODUCT/DELETE_CONFIRM] A preserved scene changed or disappeared: $relative"
        }
    }

    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $openPattern `
            -StartingOffset $deleteOffset -TimeoutMilliseconds 10000)) {
        throw '[HARNESS/GEOMETRY] The product did not report its refreshed catalog after deletion.'
    }
    $deletedCatalog = Get-SceneOpenCatalogControls -Path $Context.StdoutPath -Mode 'open'
    $deletedTargetRows = @()
    if ($null -ne $deletedCatalog) {
        $deletedTargetRows = @($deletedCatalog.Rows | Where-Object { $_.Path -eq $targetRelativePath })
    }
    if ($null -eq $deletedCatalog -or $deletedCatalog.Count -ne ($sceneSnapshot.Count - 1) -or
        $deletedTargetRows.Count -ne 0) {
        throw '[PRODUCT/DELETE_CONFIRM] The refreshed product catalog still exposed the deleted target or an incorrect count.'
    }
    $deletedScreenshot = Join-Path $Context.RuntimeDirectory 'delete-scene-complete.png'
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process `
        -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory `
        -RequestFile $Context.FrameCaptureRequestPath -Description 'Packaged Delete Scene completed with the active scene preserved' `
        -DestinationPath $deletedScreenshot

    $cancelButton = $deletedCatalog.Cancel
    $details = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $details) { throw '[PRODUCT/LAYOUT] Current Object Details geometry was unavailable before closing Open Scene.' }
    $panel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $details.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $details.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $details.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $details.Groups['height'].Value
    }
    if (-not (Test-HenkaSceneWorkflowRectInsidePanel -Rectangle $cancelButton -Panel $panel)) {
        throw '[PRODUCT/LAYOUT] The current Open Scene Cancel hit target was outside visible Object Details.'
    }
    $closeOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
        -X ($cancelButton.X + ($cancelButton.Width * 0.5)) `
        -Y ($cancelButton.Y + ($cancelButton.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
            -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_document_action_controls visible=1 [^\r\n]*$' `
            -StartingOffset $closeOffset -TimeoutMilliseconds 10000)) {
        throw '[PRODUCT/OPEN_SCENE] Cancel did not return to the existing Scene Document controls.'
    }
    $afterActionLine = Get-LastLogRegexMatch -Path $Context.StdoutPath `
        -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_document_action_controls visible=1 [^\r\n]*$'
    $afterActionFields = if ($null -ne $afterActionLine) {
        ConvertFrom-HenkaSceneDocumentActionControlsLine -Line $afterActionLine.Value
    }
    else { $null }
    if ($null -eq $afterActionFields -or
        $afterActionFields.active_path -ne $beforeActionFields.active_path -or
        $afterActionFields.document_object_count -ne $beforeActionFields.document_object_count -or
        $afterActionFields.selected_entity -ne $beforeActionFields.selected_entity -or
        (Get-FileHash -LiteralPath $projectManifestPath -Algorithm SHA256).Hash -ne $manifestHash) {
        throw '[PRODUCT/DELETE_CONFIRM] Closing the picker did not preserve active document, selection, and project settings.'
    }
    Write-Output '[pass] Packaged Delete Scene selected a real catalog row, canceled deletion without mutation, then confirmed removal of only that scene while preserving the active document, selection, other scene files, and manifest.'
}

function Get-GameAuthoringPhysicsDisclosureControls {
    param([Parameter(Mandatory = $true)][string]$Path)

    $line = Get-LastLogRegexMatch -Path $Path `
        -Pattern '(?m)^HENKA_AUTOMATION_DIAGNOSTIC game_authoring_physics_disclosure [^\r\n]*$'
    if ($null -eq $line) { return $null }
    $fields = ConvertFrom-HenkaGameAuthoringPhysicsDisclosureLine -Line $line.Value
    if ($null -eq $fields) { return $null }
    return ConvertTo-HenkaAutomationGeometryResult `
        -Fields $fields `
        -Line $line.Value `
        -RectangleMappings @('rect=disclosure')
}

function Invoke-HenkaTransformDraftTransitionRegression {
    param(
        [Parameter(Mandatory = $true)][hashtable]$Context,
        [Parameter(Mandatory = $true)][System.UInt64]$Entity,
        [Parameter(Mandatory = $true)][string]$OpenSceneRelativePath
    )

    $entityText = [Regex]::Escape([string]$Entity)
    $number = '-?(?:\d+(?:\.\d*)?|\.\d+)'
    $detailsScrollPattern = 'HENKA_AUTOMATION_DIAGNOSTIC details-scroll frame=\d+ point=\((?<pointX>[-0-9.]+),(?<pointY>[-0-9.]+)\) content=(?<content>[-0-9.]+) viewport=(?<viewport>[-0-9.]+) delta=(?<delta>[-0-9.]+) offset=(?<before>[-0-9.]+)->(?<after>[-0-9.]+) handled=(?<handled>[01]) authored=(?<authored>[01]) document=\d+'
    $disclosurePattern = '^HENKA_AUTOMATION_DIAGNOSTIC object_details_disclosure id=transform entity=' +
        $entityText + ' x=(?<x>' + $number + ') y=(?<y>' + $number +
        ') width=(?<width>' + $number + ') height=(?<height>' + $number +
        ') expanded=(?<expanded>[01])\.'
    $rowPattern = '^HENKA_AUTOMATION_DIAGNOSTIC transform_row entity=' +
        $entityText + ' row=position editable=1 rect=(?<rowX>' + $number +
        '),(?<rowY>' + $number + '),(?<rowWidth>' + $number + '),(?<rowHeight>' +
        $number + ') label=' + $number + ',' + $number + ',' + $number + ',' +
        $number + ' field0=(?<fieldX>' + $number + '),(?<fieldY>' + $number +
        '),(?<fieldWidth>' + $number + '),(?<fieldHeight>' + $number + ')'
    $dirtyActionsPattern = '^HENKA_AUTOMATION_DIAGNOSTIC transform_actions entity=' +
        $entityText + ' editable=1 dirty=1 .* revert=(?<revertX>' + $number +
        '),(?<revertY>' + $number + '),(?<revertWidth>' + $number +
        '),(?<revertHeight>' + $number + ')'
    $cleanActionsPattern = '^HENKA_AUTOMATION_DIAGNOSTIC transform_actions entity=' +
        $entityText + ' editable=1 dirty=0 '
    $disclosure = $null
    $panel = $null
    for ($attempt = 0; $attempt -lt 12; ++$attempt) {
        $panelMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
        if ($null -eq $panelMatch) {
            throw '[HARNESS/INPUT] The visible Object Details panel was unavailable for the transform-draft regression.'
        }
        $panel = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $panelMatch.Groups['x'].Value
            Y = Convert-HenkaAutomationNumber $panelMatch.Groups['y'].Value
            Width = Convert-HenkaAutomationNumber $panelMatch.Groups['width'].Value
            Height = Convert-HenkaAutomationNumber $panelMatch.Groups['height'].Value
        }
        $disclosure = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $disclosurePattern
        if ($null -ne $disclosure) {
            $dx = Convert-HenkaAutomationNumber $disclosure.Groups['x'].Value
            $dy = Convert-HenkaAutomationNumber $disclosure.Groups['y'].Value
            $dw = Convert-HenkaAutomationNumber $disclosure.Groups['width'].Value
            $dh = Convert-HenkaAutomationNumber $disclosure.Groups['height'].Value
            if ($dw -gt 0.0 -and $dh -gt 0.0 -and $dx -ge ($panel.X - 0.5) -and
                $dy -ge ($panel.Y - 0.5) -and ($dx + $dw) -le ($panel.X + $panel.Width + 0.5) -and
                ($dy + $dh) -le ($panel.Y + $panel.Height + 0.5)) {
                break
            }
        }
        $scrollOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        Send-HenkaAutomationScroll -EventPath $Context.AutomationInputPath `
            -X ($panel.X + ($panel.Width * 0.5)) -Y ($panel.Y + ($panel.Height * 0.55)) -WheelDelta -1.0
        if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $detailsScrollPattern `
                -StartingOffset $scrollOffset -TimeoutMilliseconds 5000)) {
            throw '[HARNESS/INPUT] Object Details did not report consumption of the scroll used to reach Transform.'
        }
        $scroll = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $detailsScrollPattern
        if ($null -eq $scroll -or $scroll.Groups['handled'].Value -ne '1' -or
            [Math]::Abs((Convert-HenkaAutomationNumber $scroll.Groups['after'].Value) -
                (Convert-HenkaAutomationNumber $scroll.Groups['before'].Value)) -lt 0.01) {
            throw '[PRODUCT/SCROLL] Object Details did not make bounded progress toward the Transform controls.'
        }
    }
    if ($null -eq $disclosure) {
        throw '[HARNESS/INPUT] The selected scene object did not expose a product-owned Transform disclosure.'
    }
    if ($disclosure.Groups['expanded'].Value -ne '1') {
        $expandOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
            -X ((Convert-HenkaAutomationNumber $disclosure.Groups['x'].Value) +
                (Convert-HenkaAutomationNumber $disclosure.Groups['width'].Value) * 0.5) `
            -Y ((Convert-HenkaAutomationNumber $disclosure.Groups['y'].Value) +
                (Convert-HenkaAutomationNumber $disclosure.Groups['height'].Value) * 0.5)
        $expandedPattern = $disclosurePattern -replace 'expanded=\[01\]', 'expanded=1'
        if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $expandedPattern `
                -StartingOffset $expandOffset -TimeoutMilliseconds 5000)) {
            throw '[HARNESS/INPUT] The real Transform disclosure click did not open the section.'
        }
    }

    $row = $null
    for ($attempt = 0; $attempt -lt 12; ++$attempt) {
        $panelMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
        $row = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $rowPattern
        if ($null -ne $panelMatch -and $null -ne $row) {
            $panelX = Convert-HenkaAutomationNumber $panelMatch.Groups['x'].Value
            $panelY = Convert-HenkaAutomationNumber $panelMatch.Groups['y'].Value
            $panelWidth = Convert-HenkaAutomationNumber $panelMatch.Groups['width'].Value
            $panelHeight = Convert-HenkaAutomationNumber $panelMatch.Groups['height'].Value
            $fieldX = Convert-HenkaAutomationNumber $row.Groups['fieldX'].Value
            $fieldY = Convert-HenkaAutomationNumber $row.Groups['fieldY'].Value
            $fieldWidth = Convert-HenkaAutomationNumber $row.Groups['fieldWidth'].Value
            $fieldHeight = Convert-HenkaAutomationNumber $row.Groups['fieldHeight'].Value
            if ($fieldWidth -gt 0.0 -and $fieldHeight -gt 0.0 -and
                $fieldX -ge ($panelX - 0.5) -and $fieldY -ge ($panelY - 0.5) -and
                ($fieldX + $fieldWidth) -le ($panelX + $panelWidth + 0.5) -and
                ($fieldY + $fieldHeight) -le ($panelY + $panelHeight + 0.5)) {
                break
            }
        }
        if ($null -eq $panelMatch) { throw '[HARNESS/INPUT] Object Details geometry disappeared while reaching Position.' }
        $panelX = Convert-HenkaAutomationNumber $panelMatch.Groups['x'].Value
        $panelY = Convert-HenkaAutomationNumber $panelMatch.Groups['y'].Value
        $panelWidth = Convert-HenkaAutomationNumber $panelMatch.Groups['width'].Value
        $panelHeight = Convert-HenkaAutomationNumber $panelMatch.Groups['height'].Value
        $scrollOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        Send-HenkaAutomationScroll -EventPath $Context.AutomationInputPath `
            -X ($panelX + ($panelWidth * 0.5)) -Y ($panelY + ($panelHeight * 0.55)) -WheelDelta -1.0
        if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $detailsScrollPattern `
                -StartingOffset $scrollOffset -TimeoutMilliseconds 5000)) {
            throw '[HARNESS/INPUT] Object Details did not acknowledge the scroll used to reach Position.'
        }
        $scroll = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $detailsScrollPattern
        if ($null -eq $scroll -or $scroll.Groups['handled'].Value -ne '1' -or
            [Math]::Abs((Convert-HenkaAutomationNumber $scroll.Groups['after'].Value) -
                (Convert-HenkaAutomationNumber $scroll.Groups['before'].Value)) -lt 0.01) {
            throw '[PRODUCT/SCROLL] Object Details did not progress toward the Position field.'
        }
    }
    if ($null -eq $row) { throw '[HARNESS/INPUT] The selected entity Position field was not reported.' }

    $fieldOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
        -X ($fieldX + ($fieldWidth * 0.5)) -Y ($fieldY + ($fieldHeight * 0.5))
    for ($key = 0; $key -lt 16; ++$key) {
        Send-HenkaAutomationKey -EventPath $Context.AutomationInputPath -KeyName 'Backspace'
    }
    Send-HenkaAutomationText -EventPath $Context.AutomationInputPath -Text '7.375'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $dirtyActionsPattern `
            -StartingOffset $fieldOffset -TimeoutMilliseconds 8000)) {
        throw '[HARNESS/INPUT] A real Position field edit did not produce the product-owned dirty Transform state.'
    }

    $newScenePattern = 'HENKA_AUTOMATION_DIAGNOSTIC scene_document_action_controls visible=1 [^\r\n]*new_scene_rect=(?<x>' +
        $number + '),(?<y>' + $number + '),(?<width>' + $number + '),(?<height>' + $number + ')'
    $newSceneControl = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $newScenePattern
    if ($null -eq $newSceneControl) {
        throw '[HARNESS/INPUT] The real New Scene control geometry was unavailable after creating a Transform draft.'
    }
    $newX = Convert-HenkaAutomationNumber $newSceneControl.Groups['x'].Value
    $newY = Convert-HenkaAutomationNumber $newSceneControl.Groups['y'].Value
    $newWidth = Convert-HenkaAutomationNumber $newSceneControl.Groups['width'].Value
    $newHeight = Convert-HenkaAutomationNumber $newSceneControl.Groups['height'].Value
    if ($newWidth -le 0.0 -or $newHeight -le 0.0) {
        throw '[HARNESS/INPUT] The product-reported New Scene control had no usable hit area.'
    }
    $transitionOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
        -X ($newX + ($newWidth * 0.5)) -Y ($newY + ($newHeight * 0.5))
    $pendingPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_transition_prompt_pending action=new dirty=1 scene_dirty=0 script_dirty=0 transform_dirty=1 '
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $pendingPattern `
            -StartingOffset $transitionOffset -TimeoutMilliseconds 5000)) {
        $newSceneAttempt = Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
            -Pattern '^HENKA_AUTOMATION_DIAGNOSTIC scene_document_persistence action=new_scene_attempt result=0\.' `
            -StartingOffset $transitionOffset -TimeoutMilliseconds 1000
        if ($newSceneAttempt) {
            throw '[PRODUCT/UNSAVED_TRANSFORM_NOT_PROTECTED] New Scene executed even though the real Transform Inspector had an unapplied Position draft.'
        }
        throw '[HARNESS/INPUT] The New Scene click produced neither the expected transform-only prompt nor a product transition result.'
    }

    $dialog = Get-SceneTransitionDialogControls -Path $Context.StdoutPath -Action 'new'
    if ($null -eq $dialog -or $dialog.Groups['script_dirty'].Value -ne '0' -or
        $dialog.Groups['scene_dirty'].Value -ne '0' -or
        $dialog.Groups['transform_dirty'].Value -ne '1') {
        throw '[PRODUCT/UNSAVED_TRANSFORM_STATE] The prompt did not identify a transform-only unsaved state.'
    }
    $cancelOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
        -X ((Convert-HenkaAutomationNumber $dialog.Groups['cancel_x'].Value) +
            (Convert-HenkaAutomationNumber $dialog.Groups['cancel_width'].Value) * 0.5) `
        -Y ((Convert-HenkaAutomationNumber $dialog.Groups['cancel_y'].Value) +
            (Convert-HenkaAutomationNumber $dialog.Groups['cancel_height'].Value) * 0.5)
    $decision = Get-HenkaSceneTransitionDecisionAfterOffset -Path $Context.StdoutPath `
        -Action 'new' -Choice 'cancel' -StartingOffset $cancelOffset -TimeoutMilliseconds 8000
    if ($null -eq $decision -or $decision.SceneRetained -ne '1' -or
        $decision.TransformDirty -ne '1' -or $decision.SelectedEntity -ne [string]$Entity) {
        throw '[PRODUCT/UNSAVED_TRANSFORM_CANCEL] Cancel did not preserve the scene, selection, and pending Transform Inspector draft.'
    }
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
            -Pattern '^HENKA_AUTOMATION_DIAGNOSTIC scene_document_action_controls visible=1 ' `
            -StartingOffset $cancelOffset -TimeoutMilliseconds 5000)) {
        throw '[HARNESS/OBSERVATION] The product did not republish current scene-action geometry after New Scene was canceled.'
    }
    if ($null -eq (Get-SceneDocumentActionControls -Path $Context.StdoutPath)) {
        throw '[HARNESS/OBSERVATION] Current scene-action geometry was unavailable after canceling New Scene.'
    }
    foreach ($transition in @(
            @{ Action = 'reload'; Geometry = 'reload' },
            @{ Action = 'open'; Geometry = 'open_scene' })) {
        $actions = Get-SceneDocumentActionControls -Path $Context.StdoutPath
        if ($null -eq $actions) {
            throw "[HARNESS/OBSERVATION] Current scene action geometry was unavailable before $($transition.Action)."
        }
        $openConfirmationOffset = $null
        if ($transition.Action -eq 'open') {
            $openSceneRect = [pscustomobject]@{
                X = Convert-HenkaAutomationNumber $actions.Groups['open_scene_x'].Value
                Y = Convert-HenkaAutomationNumber $actions.Groups['open_scene_y'].Value
                Width = Convert-HenkaAutomationNumber $actions.Groups['open_scene_width'].Value
                Height = Convert-HenkaAutomationNumber $actions.Groups['open_scene_height'].Value
            }
            if ($openSceneRect.Width -le 0.0 -or $openSceneRect.Height -le 0.0) {
                throw '[PRODUCT/HIT_TARGET] Open Scene did not expose a usable product-owned control rectangle.'
            }
            $openFormOffset = Get-FileLengthSafe -Path $Context.StdoutPath
            Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
                -X ($openSceneRect.X + ($openSceneRect.Width * 0.5)) `
                -Y ($openSceneRect.Y + ($openSceneRect.Height * 0.5))
            $emptyOpenFormPattern = New-HenkaScenePathEditorStatePattern `
                -Mode 'open' `
                -RelativePath ''
            if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
                    -Pattern $emptyOpenFormPattern -StartingOffset $openFormOffset `
                    -TimeoutMilliseconds 8000)) {
                throw '[HARNESS/INPUT] The real Open Scene control did not open its project-relative picker.'
            }
            $openPanelMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
            if ($null -eq $openPanelMatch) {
                throw '[HARNESS/OBSERVATION] Object Details bounds were unavailable in the Open Scene picker.'
            }
            $openPanel = [pscustomobject]@{
                X = Convert-HenkaAutomationNumber $openPanelMatch.Groups['x'].Value
                Y = Convert-HenkaAutomationNumber $openPanelMatch.Groups['y'].Value
                Width = Convert-HenkaAutomationNumber $openPanelMatch.Groups['width'].Value
                Height = Convert-HenkaAutomationNumber $openPanelMatch.Groups['height'].Value
            }
            $null = Invoke-SceneOpenCatalogSelection `
                -Context $Context `
                -RelativePath $OpenSceneRelativePath `
                -Panel $openPanel
            $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
            if ($null -eq $pathControls -or
                $pathControls.Groups['relative_path'].Value -ne $OpenSceneRelativePath) {
                throw '[HARNESS/OBSERVATION] The real Open Scene catalog selection did not populate the intended scene path.'
            }
            $transitionRect = [pscustomobject]@{
                X = Convert-HenkaAutomationNumber $pathControls.Groups['open_x'].Value
                Y = Convert-HenkaAutomationNumber $pathControls.Groups['open_y'].Value
                Width = Convert-HenkaAutomationNumber $pathControls.Groups['open_width'].Value
                Height = Convert-HenkaAutomationNumber $pathControls.Groups['open_height'].Value
            }
            $openConfirmationOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        }
        else {
            $transitionControlPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_document_action_controls visible=1 [^\r\n]*' +
                [Regex]::Escape([string]$transition.Geometry) + '_rect=(?<x>' + $number +
                '),(?<y>' + $number + '),(?<width>' + $number + '),(?<height>' + $number + ')'
            $transitionControl = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $transitionControlPattern
            if ($null -eq $transitionControl) {
                throw "[HARNESS/OBSERVATION] The current product-owned $($transition.Action) control geometry was unavailable."
            }
            $transitionRect = [pscustomobject]@{
                X = Convert-HenkaAutomationNumber $transitionControl.Groups['x'].Value
                Y = Convert-HenkaAutomationNumber $transitionControl.Groups['y'].Value
                Width = Convert-HenkaAutomationNumber $transitionControl.Groups['width'].Value
                Height = Convert-HenkaAutomationNumber $transitionControl.Groups['height'].Value
            }
        }
        if ($transitionRect.Width -le 0.0 -or $transitionRect.Height -le 0.0) {
            throw "[PRODUCT/HIT_TARGET] The product-owned $($transition.Action) control has no usable hit area."
        }
        $transitionOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($transitionRect.X + ($transitionRect.Width * 0.5)) -Y ($transitionRect.Y + ($transitionRect.Height * 0.5))
        if ($transition.Action -eq 'open' -and
            -not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
                -Pattern ('open_scene_confirmation_pending relative_path=' +
                    [Regex]::Escape($OpenSceneRelativePath) + '\.') `
                -StartingOffset $openConfirmationOffset -TimeoutMilliseconds 8000)) {
            throw '[PRODUCT/OPEN_PATH] The real Open button did not publish confirmation for the selected catalog scene.'
        }
        $transitionPendingPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_transition_prompt_pending action=' + [Regex]::Escape([string]$transition.Action) + ' dirty=1 scene_dirty=0 script_dirty=0 transform_dirty=1 '
        if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $transitionPendingPattern -StartingOffset $transitionOffset -TimeoutMilliseconds 8000)) {
            throw "[PRODUCT/UNSAVED_TRANSFORM_NOT_PROTECTED] $($transition.Action) did not protect the unapplied Transform Inspector draft."
        }
        $transitionDialog = Get-SceneTransitionDialogControls -Path $Context.StdoutPath -Action ([string]$transition.Action)
        if ($null -eq $transitionDialog -or $transitionDialog.Groups['scene_dirty'].Value -ne '0' -or $transitionDialog.Groups['script_dirty'].Value -ne '0' -or $transitionDialog.Groups['transform_dirty'].Value -ne '1') {
            throw "[PRODUCT/UNSAVED_TRANSFORM_STATE] $($transition.Action) did not present the transform-only draft state."
        }
        $transitionCancel = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $transitionDialog.Groups['cancel_x'].Value
            Y = Convert-HenkaAutomationNumber $transitionDialog.Groups['cancel_y'].Value
            Width = Convert-HenkaAutomationNumber $transitionDialog.Groups['cancel_width'].Value
            Height = Convert-HenkaAutomationNumber $transitionDialog.Groups['cancel_height'].Value
        }
        $dialogWidth = [int]$transitionDialog.Groups['content_width'].Value
        $dialogHeight = [int]$transitionDialog.Groups['content_height'].Value
        if ($transitionCancel.Width -le 0.0 -or $transitionCancel.Height -le 0.0 -or $transitionCancel.X -lt -0.5 -or $transitionCancel.Y -lt -0.5 -or ($transitionCancel.X + $transitionCancel.Width) -gt ($dialogWidth + 0.5) -or ($transitionCancel.Y + $transitionCancel.Height) -gt ($dialogHeight + 0.5)) {
            throw "[PRODUCT/HIT_TARGET] $($transition.Action) Cancel geometry escaped the visible dialog."
        }
        $cancelTransitionOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($transitionCancel.X + ($transitionCancel.Width * 0.5)) -Y ($transitionCancel.Y + ($transitionCancel.Height * 0.5))
        $cancelledTransition = Get-HenkaSceneTransitionDecisionAfterOffset -Path $Context.StdoutPath -Action ([string]$transition.Action) -Choice 'cancel' -StartingOffset $cancelTransitionOffset -TimeoutMilliseconds 8000
        if ($null -eq $cancelledTransition -or $cancelledTransition.SceneRetained -ne '1' -or $cancelledTransition.TransformDirty -ne '1' -or $cancelledTransition.SelectedEntity -ne [string]$Entity) {
            throw "[PRODUCT/UNSAVED_TRANSFORM_CANCEL] Cancel on $($transition.Action) did not retain the scene, selection, and pending Transform draft."
        }
        if ($transition.Action -eq 'open') {
            if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
                    -Pattern '^HENKA_AUTOMATION_DIAGNOSTIC scene_path_editor_controls visible=1 mode=open ' `
                    -StartingOffset $cancelTransitionOffset -TimeoutMilliseconds 5000)) {
                throw '[HARNESS/OBSERVATION] The Open Scene picker was not republished after canceling its transition prompt.'
            }
            $pathControlsAfterCancel = Get-SceneOpenControls -Path $Context.StdoutPath
            if ($null -eq $pathControlsAfterCancel) {
                throw '[HARNESS/OBSERVATION] The Open Scene picker was unavailable after canceling its transition prompt.'
            }
            $pathCancelRect = [pscustomobject]@{
                X = Convert-HenkaAutomationNumber $pathControlsAfterCancel.Groups['cancel_x'].Value
                Y = Convert-HenkaAutomationNumber $pathControlsAfterCancel.Groups['cancel_y'].Value
                Width = Convert-HenkaAutomationNumber $pathControlsAfterCancel.Groups['cancel_width'].Value
                Height = Convert-HenkaAutomationNumber $pathControlsAfterCancel.Groups['cancel_height'].Value
            }
            if ($pathCancelRect.Width -le 0.0 -or $pathCancelRect.Height -le 0.0) {
                throw '[PRODUCT/HIT_TARGET] The Open Scene picker Cancel control had no usable hit area.'
            }
            $pathCancelOffset = Get-FileLengthSafe -Path $Context.StdoutPath
            Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
                -X ($pathCancelRect.X + ($pathCancelRect.Width * 0.5)) `
                -Y ($pathCancelRect.Y + ($pathCancelRect.Height * 0.5))
            if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
                    -Pattern '^HENKA_AUTOMATION_DIAGNOSTIC scene_document_action_controls visible=1 ' `
                    -StartingOffset $pathCancelOffset -TimeoutMilliseconds 5000)) {
                throw '[HARNESS/INPUT] Cancel did not return from the Open Scene picker to the scene actions.'
            }
        }
        else {
            if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
                    -Pattern '^HENKA_AUTOMATION_DIAGNOSTIC scene_document_action_controls visible=1 ' `
                    -StartingOffset $cancelTransitionOffset -TimeoutMilliseconds 5000)) {
                throw "[HARNESS/OBSERVATION] Scene-action geometry was not refreshed after canceling $($transition.Action)."
            }
        }
        if ($null -eq (Get-SceneDocumentActionControls -Path $Context.StdoutPath)) {
            throw "[HARNESS/OBSERVATION] Current scene-action geometry was unavailable after $($transition.Action) Cancel."
        }
    }

    $closeOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    if (-not $Context.Process.CloseMainWindow()) {
        throw '[HARNESS/INPUT] The normal window-close message could not be delivered for the Transform-only draft regression.'
    }
    $closePendingPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_transition_prompt_pending action=close dirty=1 scene_dirty=0 script_dirty=0 transform_dirty=1 '
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $closePendingPattern -StartingOffset $closeOffset -TimeoutMilliseconds 8000)) {
        throw '[PRODUCT/UNSAVED_TRANSFORM_NOT_PROTECTED] Window close did not protect the unapplied Transform Inspector draft.'
    }
    $closeDialog = Get-SceneTransitionDialogControls -Path $Context.StdoutPath -Action 'close'
    if ($null -eq $closeDialog -or $closeDialog.Groups['scene_dirty'].Value -ne '0' -or $closeDialog.Groups['script_dirty'].Value -ne '0' -or $closeDialog.Groups['transform_dirty'].Value -ne '1') {
        throw '[PRODUCT/UNSAVED_TRANSFORM_STATE] Window close did not present the transform-only draft state.'
    }
    $closeCancel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $closeDialog.Groups['cancel_x'].Value
        Y = Convert-HenkaAutomationNumber $closeDialog.Groups['cancel_y'].Value
        Width = Convert-HenkaAutomationNumber $closeDialog.Groups['cancel_width'].Value
        Height = Convert-HenkaAutomationNumber $closeDialog.Groups['cancel_height'].Value
    }
    $closeWidth = [int]$closeDialog.Groups['content_width'].Value
    $closeHeight = [int]$closeDialog.Groups['content_height'].Value
    if ($closeCancel.Width -le 0.0 -or $closeCancel.Height -le 0.0 -or $closeCancel.X -lt -0.5 -or $closeCancel.Y -lt -0.5 -or ($closeCancel.X + $closeCancel.Width) -gt ($closeWidth + 0.5) -or ($closeCancel.Y + $closeCancel.Height) -gt ($closeHeight + 0.5)) {
        throw '[PRODUCT/HIT_TARGET] Window-close Cancel geometry escaped the visible dialog.'
    }
    $closeCancelOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($closeCancel.X + ($closeCancel.Width * 0.5)) -Y ($closeCancel.Y + ($closeCancel.Height * 0.5))
    $closeCancelled = Get-HenkaSceneTransitionDecisionAfterOffset -Path $Context.StdoutPath -Action 'close' -Choice 'cancel' -StartingOffset $closeCancelOffset -TimeoutMilliseconds 8000
    if ($null -eq $closeCancelled -or $closeCancelled.SceneRetained -ne '1' -or $closeCancelled.TransformDirty -ne '1' -or $closeCancelled.SelectedEntity -ne [string]$Entity) {
        throw '[PRODUCT/UNSAVED_TRANSFORM_CANCEL] Window-close Cancel did not retain the scene, selection, and pending Transform draft.'
    }
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath `
            -Pattern $dirtyActionsPattern -StartingOffset $closeCancelOffset -TimeoutMilliseconds 5000)) {
        throw '[HARNESS/OBSERVATION] Current Transform Inspector action geometry was not republished after canceling window close.'
    }
    $Context.Process.Refresh()
    if ($Context.Process.HasExited) {
        throw '[PRODUCT/UNSAVED_TRANSFORM_CANCEL] Canceling window close still exited the packaged editor.'
    }
    $actions = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $dirtyActionsPattern
    if ($null -eq $actions) { throw '[PRODUCT/UNSAVED_TRANSFORM_CANCEL] The pending Transform state disappeared after Cancel.' }
    $revertOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath `
        -X ((Convert-HenkaAutomationNumber $actions.Groups['revertX'].Value) +
            (Convert-HenkaAutomationNumber $actions.Groups['revertWidth'].Value) * 0.5) `
        -Y ((Convert-HenkaAutomationNumber $actions.Groups['revertY'].Value) +
            (Convert-HenkaAutomationNumber $actions.Groups['revertHeight'].Value) * 0.5)
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $cleanActionsPattern `
            -StartingOffset $revertOffset -TimeoutMilliseconds 5000)) {
        throw '[PRODUCT/TRANSFORM_REVERT] The packaged editor could not revert the regression draft through its real control.'
    }
    Write-Output '[pass] Transform-only drafts were protected through New Scene, Reload, Open Scene, and window close; Cancel retained the draft and Revert cleared it.'
}

function Invoke-HenkaPackagedSceneOpenWorkflow {
    [CmdletBinding()]
    param([Parameter(Mandatory = $true)][hashtable]$Context)

    $runtimePrefix = [System.IO.Path]::GetFullPath([string]$Context.RuntimeDirectory).TrimEnd('\') + '\'
    $savedScenePath = [System.IO.Path]::GetFullPath([string]$Context.SavedScenePath)
    if (-not $savedScenePath.StartsWith($runtimePrefix, [System.StringComparison]::OrdinalIgnoreCase) -or
        -not (Test-Path -LiteralPath $savedScenePath -PathType Leaf)) {
        throw 'The Open Scene pagination fixture source was missing or outside its owned packaged runtime.'
    }
    $savedSceneHash = (Get-FileHash -LiteralPath $savedScenePath -Algorithm SHA256).Hash
    if ($savedSceneHash -ne [string]$Context.SavedSceneHash) {
        throw 'The Open Scene pagination fixture source changed after its saved-scene proof.'
    }
    $sceneDirectory = Split-Path -Parent $savedScenePath
    $fixtureNames = @('OpenCatalogPageFixture01.hscene', 'OpenCatalogPageFixture02.hscene')
    foreach ($fixtureName in $fixtureNames) {
        $fixturePath = Join-Path $sceneDirectory $fixtureName
        if (Test-Path -LiteralPath $fixturePath) {
            throw "The packaged Open Scene pagination fixture path already exists: $fixtureName"
        }
        Copy-Item -LiteralPath $savedScenePath -Destination $fixturePath
        if ((Get-FileHash -LiteralPath $fixturePath -Algorithm SHA256).Hash -ne $savedSceneHash) {
            throw "The Open Scene pagination fixture did not preserve valid scene data: $fixtureName"
        }
    }
    Write-Output '[fixture] Added two byte-verified scene documents inside the owned runtime to exercise catalog pagination.'

    $dirtySceneName = $Context.ExpectedCurrentSceneName + ' Unsaved Open Draft'
    $sceneNameControls = Get-SceneNameControls -Path $Context.StdoutPath
    if ($null -eq $sceneNameControls) {
        throw "The current scene name field was unavailable before the Open Scene dirty-state check."
    }
    Send-HenkaAutomationClickAt `
        -EventPath $Context.AutomationInputPath `
        -X ((Convert-HenkaAutomationNumber $sceneNameControls.Groups['field_x'].Value) +
            ((Convert-HenkaAutomationNumber $sceneNameControls.Groups['field_width'].Value) * 0.5)) `
        -Y ((Convert-HenkaAutomationNumber $sceneNameControls.Groups['field_y'].Value) +
            ((Convert-HenkaAutomationNumber $sceneNameControls.Groups['field_height'].Value) * 0.5))
    Clear-HenkaTextField -EventPath $Context.AutomationInputPath
    $dirtyNameInputOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationText -EventPath $Context.AutomationInputPath -Text $dirtySceneName
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern 'input record=\d+ type=text' -StartingOffset $dirtyNameInputOffset -TimeoutMilliseconds 10000)) {
        throw "The product did not consume the deliberate dirty scene-name input before the Rename action."
    }
    $sceneNameControls = Get-SceneNameControls -Path $Context.StdoutPath
    if ($null -eq $sceneNameControls) {
        throw "Fresh product-owned Scene Name geometry was unavailable immediately before Rename."
    }
    Send-HenkaAutomationClickAt `
        -EventPath $Context.AutomationInputPath `
        -X ((Convert-HenkaAutomationNumber $sceneNameControls.Groups['rename_x'].Value) +
            ((Convert-HenkaAutomationNumber $sceneNameControls.Groups['rename_width'].Value) * 0.5)) `
        -Y ((Convert-HenkaAutomationNumber $sceneNameControls.Groups['rename_y'].Value) +
            ((Convert-HenkaAutomationNumber $sceneNameControls.Groups['rename_height'].Value) * 0.5))
    $dirtyNamePattern = 'scene_name_rename result=success name=' + [Regex]::Escape($dirtySceneName) + '\.'
    if (-not (Wait-FileContains -Path $Context.StdoutPath -Pattern $dirtyNamePattern -TimeoutMilliseconds 10000)) {
        throw "The real Scene Name control did not publish the deliberately unsaved pre-Open edit."
    }

    $actions = Get-SceneDocumentActionControls -Path $Context.StdoutPath
    $panelMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $actions -or $null -eq $panelMatch) {
        throw "The product did not report Open Scene and Object Details geometry."
    }
    $panel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $panelMatch.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $panelMatch.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $panelMatch.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $panelMatch.Groups['height'].Value
    }
    Invoke-HenkaPackagedDuplicateSceneWorkflow -Context $Context
    Invoke-HenkaPackagedDeleteSceneWorkflow -Context $Context

    $actions = Get-SceneDocumentActionControls -Path $Context.StdoutPath
    $panelMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $actions -or $null -eq $panelMatch) {
        throw 'Fresh Scene Document and Object Details geometry was unavailable after Duplicate Scene completed.'
    }
    $panel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $panelMatch.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $panelMatch.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $panelMatch.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $panelMatch.Groups['height'].Value
    }
    $openButton = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $actions.Groups['open_scene_x'].Value
        Y = Convert-HenkaAutomationNumber $actions.Groups['open_scene_y'].Value
        Width = Convert-HenkaAutomationNumber $actions.Groups['open_scene_width'].Value
        Height = Convert-HenkaAutomationNumber $actions.Groups['open_scene_height'].Value
    }
    if ($openButton.Width -le 0.0 -or $openButton.Height -le 0.0 -or
        $openButton.X -lt ($panel.X - 0.5) -or $openButton.Y -lt ($panel.Y - 0.5) -or
        ($openButton.X + $openButton.Width) -gt ($panel.X + $panel.Width + 0.5) -or
        ($openButton.Y + $openButton.Height) -gt ($panel.Y + $panel.Height + 0.5)) {
        throw "Open Scene is not wholly inside the visible Object Details panel."
    }
    $openFormOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    $emptyOpenFormPattern = New-HenkaScenePathEditorStatePattern `
        -Mode 'open' `
        -RelativePath ''
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($openButton.X + ($openButton.Width * 0.5)) -Y ($openButton.Y + ($openButton.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $emptyOpenFormPattern -StartingOffset $openFormOffset -TimeoutMilliseconds 10000)) {
        throw "The real Open Scene control did not open its project-relative path editor."
    }
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $pathControls -or [int]$pathControls.Groups['relative_path_empty'].Value -ne 1) {
        throw "The Open Scene path field, Open, or Cancel control was not reported."
    }
    $initialCatalog = Get-SceneOpenCatalogControls -Path $Context.StdoutPath
    if ($null -eq $initialCatalog -or $initialCatalog.Result -ne 0 -or
        $initialCatalog.Stale -ne 0 -or $initialCatalog.Page -ne 0 -or
        $initialCatalog.Count -lt 4 -or $initialCatalog.PageCount -lt 2) {
        throw 'The real Open Scene catalog did not expose at least two current, populated pages.'
    }
    $unfilteredCatalogCount = $initialCatalog.Count
    $unfilteredCatalogPageCount = $initialCatalog.PageCount
    $unfilteredFirstPagePaths = @(
        $initialCatalog.Rows |
            Where-Object { $_.Path -and $_.Path -ne '<none>' } |
            ForEach-Object { [string]$_.Path })
    if ($unfilteredFirstPagePaths.Count -eq 0) {
        throw 'The initial unfiltered Open Scene page contained no identifiable scene rows.'
    }
    $pathRects = @(
        [pscustomobject]@{ X = Convert-HenkaAutomationNumber $pathControls.Groups['path_x'].Value; Y = Convert-HenkaAutomationNumber $pathControls.Groups['path_y'].Value; Width = Convert-HenkaAutomationNumber $pathControls.Groups['path_width'].Value; Height = Convert-HenkaAutomationNumber $pathControls.Groups['path_height'].Value },
        [pscustomobject]@{ X = Convert-HenkaAutomationNumber $pathControls.Groups['open_x'].Value; Y = Convert-HenkaAutomationNumber $pathControls.Groups['open_y'].Value; Width = Convert-HenkaAutomationNumber $pathControls.Groups['open_width'].Value; Height = Convert-HenkaAutomationNumber $pathControls.Groups['open_height'].Value },
        [pscustomobject]@{ X = Convert-HenkaAutomationNumber $pathControls.Groups['cancel_x'].Value; Y = Convert-HenkaAutomationNumber $pathControls.Groups['cancel_y'].Value; Width = Convert-HenkaAutomationNumber $pathControls.Groups['cancel_width'].Value; Height = Convert-HenkaAutomationNumber $pathControls.Groups['cancel_height'].Value })
    foreach ($rect in $pathRects) {
        if ($rect.Width -le 0.0 -or $rect.Height -le 0.0 -or $rect.X -lt ($panel.X - 0.5) -or $rect.Y -lt ($panel.Y - 0.5) -or ($rect.X + $rect.Width) -gt ($panel.X + $panel.Width + 0.5) -or ($rect.Y + $rect.Height) -gt ($panel.Y + $panel.Height + 0.5)) {
            throw "An Open Scene path-editor control escaped visible Object Details."
        }
    }

    $openRelativePath = [string]$fixtureNames[-1]
    $formScreenshot = Join-Path $Context.RuntimeDirectory "open-scene-form.png"
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory -RequestFile $Context.FrameCaptureRequestPath -Description "Packaged Open Scene catalog" -DestinationPath $formScreenshot

    $null = Invoke-SceneOpenCatalogFilter `
        -Context $Context `
        -FilterText $openRelativePath.ToUpperInvariant() `
        -ExpectedPath $openRelativePath `
        -Panel $panel
    $filteredScreenshot = Join-Path $Context.RuntimeDirectory "open-scene-filtered-catalog.png"
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory -RequestFile $Context.FrameCaptureRequestPath -Description "Packaged Open Scene filtered catalog" -DestinationPath $filteredScreenshot
    $filteredSelection = Invoke-SceneOpenCatalogSelection `
        -Context $Context `
        -RelativePath $openRelativePath `
        -Panel $panel
    if ($filteredSelection.Count -ne 1 -or $filteredSelection.Page -ne 0 -or
        $filteredSelection.PageCount -ne 1 -or
        $filteredSelection.RelativePath -ne $openRelativePath) {
        throw 'The filtered Open Scene row click did not select the intended canonical scene path.'
    }

    $filterCancelControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $filterCancelControls) {
        throw 'Current Open Scene Cancel geometry was unavailable after filtered selection.'
    }
    $filterCancel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $filterCancelControls.Groups['cancel_x'].Value
        Y = Convert-HenkaAutomationNumber $filterCancelControls.Groups['cancel_y'].Value
        Width = Convert-HenkaAutomationNumber $filterCancelControls.Groups['cancel_width'].Value
        Height = Convert-HenkaAutomationNumber $filterCancelControls.Groups['cancel_height'].Value
    }
    if ($filterCancel.Width -le 0.0 -or $filterCancel.Height -le 0.0 -or
        $filterCancel.X -lt ($panel.X - 0.5) -or $filterCancel.Y -lt ($panel.Y - 0.5) -or
        ($filterCancel.X + $filterCancel.Width) -gt ($panel.X + $panel.Width + 0.5) -or
        ($filterCancel.Y + $filterCancel.Height) -gt ($panel.Y + $panel.Height + 0.5)) {
        throw 'The current Open Scene Cancel hit region escaped visible Object Details.'
    }
    $filterCancelOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt `
        -EventPath $Context.AutomationInputPath `
        -X ($filterCancel.X + ($filterCancel.Width * 0.5)) `
        -Y ($filterCancel.Y + ($filterCancel.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern 'scene_path_editor_transition action=cancel mode=open open=0 relative_path_empty=1 catalog_page=0\.' `
            -StartingOffset $filterCancelOffset `
            -TimeoutMilliseconds 10000)) {
        throw 'The real Open Scene Cancel action did not publish its completed reset state.'
    }

    $actions = Get-SceneDocumentActionControls -Path $Context.StdoutPath
    $panelMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $actions -or $null -eq $panelMatch) {
        throw 'Fresh Open Scene and Object Details geometry was unavailable after canceling the filter dialog.'
    }
    $panel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $panelMatch.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $panelMatch.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $panelMatch.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $panelMatch.Groups['height'].Value
    }
    $openButton = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $actions.Groups['open_scene_x'].Value
        Y = Convert-HenkaAutomationNumber $actions.Groups['open_scene_y'].Value
        Width = Convert-HenkaAutomationNumber $actions.Groups['open_scene_width'].Value
        Height = Convert-HenkaAutomationNumber $actions.Groups['open_scene_height'].Value
    }
    if ($openButton.Width -le 0.0 -or $openButton.Height -le 0.0 -or
        $openButton.X -lt ($panel.X - 0.5) -or $openButton.Y -lt ($panel.Y - 0.5) -or
        ($openButton.X + $openButton.Width) -gt ($panel.X + $panel.Width + 0.5) -or
        ($openButton.Y + $openButton.Height) -gt ($panel.Y + $panel.Height + 0.5)) {
        throw 'The refreshed Open Scene action escaped visible Object Details.'
    }
    $reopenOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt `
        -EventPath $Context.AutomationInputPath `
        -X ($openButton.X + ($openButton.Width * 0.5)) `
        -Y ($openButton.Y + ($openButton.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern $emptyOpenFormPattern `
            -StartingOffset $reopenOffset `
            -TimeoutMilliseconds 10000)) {
        throw 'Open Scene did not reopen with a fresh empty path after the filter dialog was canceled.'
    }
    $initialCatalog = Get-SceneOpenCatalogControls -Path $Context.StdoutPath
    if ($null -eq $initialCatalog -or $initialCatalog.Result -ne 0 -or
        $initialCatalog.Stale -ne 0 -or
        $initialCatalog.Count -ne $unfilteredCatalogCount -or
        $initialCatalog.Page -ne 0 -or
        $initialCatalog.PageCount -ne $unfilteredCatalogPageCount -or
        $initialCatalog.RelativePathEmpty -ne 1 -or
        $initialCatalog.RelativePath -ne '') {
        throw 'Cancel/reopen did not restore the complete, unfiltered Open Scene catalog.'
    }
    $initialPagePaths = @($initialCatalog.Rows | ForEach-Object { $_.Path })
    if ($initialPagePaths.Count -ne $unfilteredFirstPagePaths.Count -or
        [string]::Join("`n", [string[]]$initialPagePaths) -cne
            [string]::Join("`n", [string[]]$unfilteredFirstPagePaths)) {
        throw 'Cancel/reopen changed the visible first-page scene membership or order.'
    }

    $secondCatalogPage = Invoke-SceneOpenCatalogPage `
        -Context $Context `
        -Panel $panel `
        -Direction 'next'
    $secondPagePaths = @($secondCatalogPage.Rows | ForEach-Object { $_.Path })
    $visibleCatalogPaths = @($initialPagePaths + $secondPagePaths | Where-Object { $_ -and $_ -ne '<none>' })
    $uniqueVisibleCatalogPaths = @($visibleCatalogPaths | Select-Object -Unique)
    if ($secondCatalogPage.Page -ne 1 -or
        $uniqueVisibleCatalogPaths.Count -ne $initialCatalog.Count -or
        @($fixtureNames | Where-Object { $visibleCatalogPaths -notcontains $_ }).Count -ne 0) {
        throw 'The reopened product catalog did not expose every scene, including both pagination fixtures, across its current pages.'
    }
    $returnedToFirstPage = Invoke-SceneOpenCatalogPage `
        -Context $Context `
        -Panel $panel `
        -Direction 'previous'
    $returnedFirstPagePaths = @($returnedToFirstPage.Rows | ForEach-Object { $_.Path })
    if ($returnedToFirstPage.Page -ne 0 -or
        $returnedToFirstPage.RelativePathEmpty -ne 1 -or
        $returnedToFirstPage.RelativePath -ne '' -or
        $returnedFirstPagePaths.Count -ne $unfilteredFirstPagePaths.Count -or
        [string]::Join("`n", [string[]]$returnedFirstPagePaths) -cne
            [string]::Join("`n", [string[]]$unfilteredFirstPagePaths)) {
        throw 'The real Open Scene Previous control did not restore the first unfiltered page.'
    }
    Write-Output '[pass] Packaged Open Scene traversed Previous and Next on the live unfiltered catalog.'

    $catalogSelection = Invoke-SceneOpenCatalogSelection `
        -Context $Context `
        -RelativePath $openRelativePath `
        -Panel $panel
    $catalogScreenshot = Join-Path $Context.RuntimeDirectory "open-scene-catalog-selection.png"
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory -RequestFile $Context.FrameCaptureRequestPath -Description "Packaged Open Scene selected catalog entry" -DestinationPath $catalogScreenshot
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $pathControls) {
        throw "Current product-owned Open Scene geometry was unavailable after selecting a catalog row."
    }
    if ($catalogSelection.RelativePathEmpty -ne 0 -or
        $catalogSelection.RelativePath -ne $openRelativePath) {
        throw "The selected catalog entry did not populate the Open Scene path field."
    }
    if ($catalogSelection.SelectedFromPage -ne 1 -or
        $catalogSelection.SelectedFromPageCount -lt 2 -or
        $catalogSelection.Page -ne 0 -or $catalogSelection.PageCount -ne 1) {
        throw 'The target packaged scene was not selected from the product-reachable second catalog page.'
    }
    $openRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $pathControls.Groups['open_x'].Value
        Y = Convert-HenkaAutomationNumber $pathControls.Groups['open_y'].Value
        Width = Convert-HenkaAutomationNumber $pathControls.Groups['open_width'].Value
        Height = Convert-HenkaAutomationNumber $pathControls.Groups['open_height'].Value
    }
    $pendingPattern = 'open_scene_confirmation_pending relative_path=' + [Regex]::Escape($openRelativePath) + '\.'
    $pendingOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($openRect.X + ($openRect.Width * 0.5)) -Y ($openRect.Y + ($openRect.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $pendingPattern -StartingOffset $pendingOffset -TimeoutMilliseconds 10000) -or
        -not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern 'scene_transition_dialog available=1 action=open' -StartingOffset $pendingOffset -TimeoutMilliseconds 10000)) {
        throw "The Open button did not request confirmation for the entered scene."
    }
    $confirmation = Get-SceneTransitionDialogControls -Path $Context.StdoutPath -Action 'open'
    if ($null -eq $confirmation) {
        throw "Open Scene confirmation did not expose product-owned Cancel and Open hit regions."
    }
    $cancel = [pscustomobject]@{ X = Convert-HenkaAutomationNumber $confirmation.Groups['cancel_x'].Value; Y = Convert-HenkaAutomationNumber $confirmation.Groups['cancel_y'].Value; Width = Convert-HenkaAutomationNumber $confirmation.Groups['cancel_width'].Value; Height = Convert-HenkaAutomationNumber $confirmation.Groups['cancel_height'].Value }
    $confirm = [pscustomobject]@{ X = Convert-HenkaAutomationNumber $confirmation.Groups['discard_x'].Value; Y = Convert-HenkaAutomationNumber $confirmation.Groups['discard_y'].Value; Width = Convert-HenkaAutomationNumber $confirmation.Groups['discard_width'].Value; Height = Convert-HenkaAutomationNumber $confirmation.Groups['discard_height'].Value }
    $contentWidth = Convert-HenkaAutomationNumber $confirmation.Groups['content_width'].Value
    $contentHeight = Convert-HenkaAutomationNumber $confirmation.Groups['content_height'].Value
    foreach ($rect in @($cancel, $confirm)) {
        if ($rect.Width -le 0.0 -or $rect.Height -le 0.0 -or $rect.X -lt -0.5 -or $rect.Y -lt -0.5 -or ($rect.X + $rect.Width) -gt ($contentWidth + 0.5) -or ($rect.Y + $rect.Height) -gt ($contentHeight + 0.5)) {
            throw "An Open Scene confirmation hit region escaped the visible application content."
        }
    }
    $dialogState = [pscustomobject]@{
        Name = $confirmation.Groups['active_name'].Value
        Path = $confirmation.Groups['active_path'].Value
        ObjectCount = $confirmation.Groups['object_count'].Value
        SelectedEntity = $confirmation.Groups['selected_entity'].Value
        SceneDirty = $confirmation.Groups['scene_dirty'].Value
        TerrainDirtyRegions = $confirmation.Groups['terrain_dirty_regions'].Value
        DirtyQueryResult = $confirmation.Groups['scene_dirty_query_result'].Value
        TerrainDirtyQueryResult = $confirmation.Groups['terrain_dirty_query_result'].Value
    }
    $null = Assert-HenkaStructuredState `
        -Description 'Open Scene dirty-document test precondition' `
        -Actual $dialogState `
        -MismatchClassification 'TEST_PRECONDITION_UNMET' `
        -Expected @{
            Name = $dirtySceneName
            SceneDirty = '1'
            DirtyQueryResult = '0'
            TerrainDirtyQueryResult = '0'
        }
    $cancelOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($cancel.X + ($cancel.Width * 0.5)) -Y ($cancel.Y + ($cancel.Height * 0.5))
    $cancelledDecision = Get-HenkaSceneTransitionDecisionAfterOffset -Path $Context.StdoutPath -Action 'open' -Choice 'cancel' -StartingOffset $cancelOffset -TimeoutMilliseconds 10000
    $null = Assert-HenkaStructuredState `
        -Description 'Cancel Open Scene preserves the exact prior document and selection' `
        -Actual $cancelledDecision `
        -Expected @{
            SceneRetained = '1'
            SceneDirty = $dialogState.SceneDirty
            TerrainDirtyRegions = $dialogState.TerrainDirtyRegions
            ActiveName = $dialogState.Name
            ActivePath = $dialogState.Path
            ObjectCount = $dialogState.ObjectCount
            SelectedEntity = $dialogState.SelectedEntity
        }
    $retryOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $pathControls) {
        throw "Product-owned Open Scene geometry was unavailable after canceling the confirmation."
    }
    $retryOpenRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $pathControls.Groups['open_x'].Value
        Y = Convert-HenkaAutomationNumber $pathControls.Groups['open_y'].Value
        Width = Convert-HenkaAutomationNumber $pathControls.Groups['open_width'].Value
        Height = Convert-HenkaAutomationNumber $pathControls.Groups['open_height'].Value
    }
    $retryPanel = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $retryPanel) { throw "Current Object Details bounds were unavailable before retrying Open Scene." }
    $retryPanelRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $retryPanel.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $retryPanel.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $retryPanel.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $retryPanel.Groups['height'].Value
    }
    if ($retryOpenRect.Width -le 0.0 -or $retryOpenRect.Height -le 0.0 -or
        $retryOpenRect.X -lt ($retryPanelRect.X - 0.5) -or $retryOpenRect.Y -lt ($retryPanelRect.Y - 0.5) -or
        ($retryOpenRect.X + $retryOpenRect.Width) -gt ($retryPanelRect.X + $retryPanelRect.Width + 0.5) -or
        ($retryOpenRect.Y + $retryOpenRect.Height) -gt ($retryPanelRect.Y + $retryPanelRect.Height + 0.5)) {
        throw "The refreshed Open Scene retry hit region escaped visible Object Details."
    }
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($retryOpenRect.X + ($retryOpenRect.Width * 0.5)) -Y ($retryOpenRect.Y + ($retryOpenRect.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $pendingPattern -StartingOffset $retryOffset -TimeoutMilliseconds 10000) -or
        -not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern 'scene_transition_dialog available=1 action=open' -StartingOffset $retryOffset -TimeoutMilliseconds 10000)) {
        throw "Canceling confirmation did not retain the entered path for retry."
    }
    $confirmation = Get-SceneTransitionDialogControls -Path $Context.StdoutPath -Action 'open'
    if ($null -eq $confirmation) {
        throw "The retried Open Scene confirmation did not expose its controls."
    }
    $confirmX = Convert-HenkaAutomationNumber $confirmation.Groups['discard_x'].Value
    $confirmY = Convert-HenkaAutomationNumber $confirmation.Groups['discard_y'].Value
    $confirmWidth = Convert-HenkaAutomationNumber $confirmation.Groups['discard_width'].Value
    $confirmHeight = Convert-HenkaAutomationNumber $confirmation.Groups['discard_height'].Value
    $openAttemptOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($confirmX + ($confirmWidth * 0.5)) -Y ($confirmY + ($confirmHeight * 0.5))
    $openedAttempt = Get-HenkaSceneOpenAttemptAfterOffset -Path $Context.StdoutPath -StartingOffset $openAttemptOffset -TimeoutMilliseconds 15000
    $null = Assert-HenkaStructuredState `
        -Description 'Open Scene active-document result after the real confirmation click' `
        -Actual $openedAttempt `
        -Expected @{
            Result = '0'
            RelativePathEmpty = '0'
            ActiveName = $Context.SceneName
            ActiveRelativePath = $openRelativePath
        }
    if ([int]$openedAttempt.ActiveDocumentObjectCount -le 0) {
        throw "[HENKA_VALIDATION_CLASS=PRODUCT_STATE_MISMATCH] Open Scene reported an empty active document after loading the saved scene."
    }
    if ($openedAttempt.SelectionPresent -notin @('0', '1')) {
        throw "[HENKA_VALIDATION_CLASS=UNCLASSIFIED_OBSERVATION_GAP] Open Scene reported an invalid selection-presence value."
    }
    $openedDocument = Get-HenkaSceneOpenedAfterOffset -Path $Context.StdoutPath -StartingOffset $openAttemptOffset -TimeoutMilliseconds 10000
    $null = Assert-HenkaStructuredState `
        -Description 'Open Scene completion diagnostic agrees with the active document' `
        -Actual $openedDocument `
        -Expected @{
            Action = 'scene_opened'
            Name = $openedAttempt.ActiveName
            RelativePath = $openedAttempt.ActiveRelativePath
            RelativePathEmpty = '0'
            DocumentObjectCount = $openedAttempt.ActiveDocumentObjectCount
        }
    if ((Get-FileHash -LiteralPath $Context.SavedScenePath -Algorithm SHA256).Hash -ne $Context.SavedSceneHash -or (Get-FileHash -LiteralPath $Context.ProjectManifestPath -Algorithm SHA256).Hash -ne $Context.ProjectManifestHash) {
        throw "Opening the explicit scene changed its source file or project startup manifest."
    }
    $openedScreenshot = Join-Path $Context.RuntimeDirectory "open-scene-loaded.png"
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory -RequestFile $Context.FrameCaptureRequestPath -Description "Packaged Open Scene loaded document" -DestinationPath $openedScreenshot

    $rowPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_authority entity=(?<entity>\d+) name=(?:Ground|New Cube) .*? row_x=(?<x>-?(?:\d+(?:\.\d*)?|\.\d+)) row_y=(?<y>-?(?:\d+(?:\.\d*)?|\.\d+)) row_width=(?<width>-?(?:\d+(?:\.\d*)?|\.\d+)) row_height=(?<height>-?(?:\d+(?:\.\d*)?|\.\d+)) .*? clicked=[01]\.$'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $rowPattern -StartingOffset $openAttemptOffset -TimeoutMilliseconds 15000)) {
        throw "The opened scene did not report a real Scene Objects row for selection proof."
    }
    $row = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $rowPattern
    if ($null -eq $row) {
        throw "The opened scene's product-owned Scene Objects row geometry could not be read."
    }
    # Use the CLR type name because the [ulong] accelerator is not available
    # consistently in the Windows PowerShell 5.1 validation host.
    $rowEntity = [System.UInt64]::Parse($row.Groups['entity'].Value)
    $rowX = Convert-HenkaAutomationNumber $row.Groups['x'].Value
    $rowY = Convert-HenkaAutomationNumber $row.Groups['y'].Value
    $rowWidth = Convert-HenkaAutomationNumber $row.Groups['width'].Value
    $rowHeight = Convert-HenkaAutomationNumber $row.Groups['height'].Value
    if ($rowWidth -le 0.0 -or $rowHeight -le 0.0) {
        throw "The product-reported Scene Objects row has no usable hit area."
    }
    $selectionOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($rowX + ($rowWidth * 0.5)) -Y ($rowY + ($rowHeight * 0.5))
    $selectionPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_click entity=' +
        $rowEntity + ' name=.* hidden=[01] selected_entity=' + $rowEntity + ' selected=1\.'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $selectionPattern -StartingOffset $selectionOffset -TimeoutMilliseconds 10000)) {
        throw "A real Scene Objects row click did not select its canonical opened-scene entity."
    }
    Invoke-HenkaTransformDraftTransitionRegression `
        -Context $Context `
        -Entity $rowEntity `
        -OpenSceneRelativePath $openRelativePath

    # Ground is the scene's environmental surface. Exercise the post-open
    # action context with a product-authored finite mesh, then select it through
    # its actual Scene Objects row before invoking Focus Camera.
    $addCubePattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_control id=add_cube available=1 asset_open=0 rect=(?<x>-?(?:\d+(?:\.\d*)?|\.\d+)),(?<y>-?(?:\d+(?:\.\d*)?|\.\d+)),(?<width>-?(?:\d+(?:\.\d*)?|\.\d+)),(?<height>-?(?:\d+(?:\.\d*)?|\.\d+))\.'
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern $addCubePattern `
            -StartingOffset $openAttemptOffset `
            -TimeoutMilliseconds 10000)) {
        throw "The opened scene did not expose the real Add Cube control."
    }
    $addCube = Get-LastLogRegexMatch `
        -Path $Context.StdoutPath `
        -Pattern $addCubePattern
    $sceneObjectsMatch = Get-SceneObjectsGeometry -Path $Context.StdoutPath
    if ($null -eq $addCube -or $null -eq $sceneObjectsMatch) {
        throw "The product-owned Add Cube control or Scene Objects panel geometry was unavailable."
    }
    $addCubeX = Convert-HenkaAutomationNumber $addCube.Groups['x'].Value
    $addCubeY = Convert-HenkaAutomationNumber $addCube.Groups['y'].Value
    $addCubeWidth = Convert-HenkaAutomationNumber $addCube.Groups['width'].Value
    $addCubeHeight = Convert-HenkaAutomationNumber $addCube.Groups['height'].Value
    $sceneObjectsX = Convert-HenkaAutomationNumber $sceneObjectsMatch.Groups['x'].Value
    $sceneObjectsY = Convert-HenkaAutomationNumber $sceneObjectsMatch.Groups['y'].Value
    $sceneObjectsWidth = Convert-HenkaAutomationNumber $sceneObjectsMatch.Groups['width'].Value
    $sceneObjectsHeight = Convert-HenkaAutomationNumber $sceneObjectsMatch.Groups['height'].Value
    if ($addCubeWidth -le 0.0 -or $addCubeHeight -le 0.0 -or
        $addCubeX -lt ($sceneObjectsX - 0.5) -or $addCubeY -lt ($sceneObjectsY - 0.5) -or
        ($addCubeX + $addCubeWidth) -gt ($sceneObjectsX + $sceneObjectsWidth + 0.5) -or
        ($addCubeY + $addCubeHeight) -gt ($sceneObjectsY + $sceneObjectsHeight + 0.5)) {
        throw "The product-reported Add Cube hit area escaped the visible Scene Objects panel."
    }
    $addCubeOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt `
        -EventPath $Context.AutomationInputPath `
        -X ($addCubeX + ($addCubeWidth * 0.5)) `
        -Y ($addCubeY + ($addCubeHeight * 0.5))
    $newSelectedRowPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row entity=(?<entity>\d+) name=(?<name>.+?) display=.*? lines=\d+ hidden=0 selected=1 x=(?<x>-?(?:\d+(?:\.\d*)?|\.\d+)) y=(?<y>-?(?:\d+(?:\.\d*)?|\.\d+)) width=(?<width>-?(?:\d+(?:\.\d*)?|\.\d+)) height=(?<height>-?(?:\d+(?:\.\d*)?|\.\d+))\.$'
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern $newSelectedRowPattern `
            -StartingOffset $addCubeOffset `
            -TimeoutMilliseconds 10000)) {
        throw "The real Add Cube action did not publish a selected canonical Scene Objects row."
    }
    $newSelectedRow = Get-LastLogRegexMatch `
        -Path $Context.StdoutPath `
        -Pattern $newSelectedRowPattern
    if ($null -eq $newSelectedRow) {
        throw "The product-created cube's selected Scene Objects row could not be read."
    }
    $cameraTargetEntity = [System.UInt64]::Parse($newSelectedRow.Groups['entity'].Value)
    $cameraTargetName = $newSelectedRow.Groups['name'].Value
    $cameraTargetRowX = Convert-HenkaAutomationNumber $newSelectedRow.Groups['x'].Value
    $cameraTargetRowY = Convert-HenkaAutomationNumber $newSelectedRow.Groups['y'].Value
    $cameraTargetRowWidth = Convert-HenkaAutomationNumber $newSelectedRow.Groups['width'].Value
    $cameraTargetRowHeight = Convert-HenkaAutomationNumber $newSelectedRow.Groups['height'].Value
    if ($cameraTargetEntity -eq $rowEntity -or $cameraTargetName -eq 'Ground' -or
        $cameraTargetRowWidth -le 0.0 -or $cameraTargetRowHeight -le 0.0) {
        throw "Add Cube did not create a distinct selectable mesh row for camera-focus proof."
    }
    $cubeSelectionOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt `
        -EventPath $Context.AutomationInputPath `
        -X ($cameraTargetRowX + ($cameraTargetRowWidth * 0.5)) `
        -Y ($cameraTargetRowY + ($cameraTargetRowHeight * 0.5))
    $cubeSelectionPattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_objects_row_click entity=' +
        $cameraTargetEntity + ' name=' + [Regex]::Escape($cameraTargetName) +
        ' hidden=0 selected_entity=' + $cameraTargetEntity + ' selected=1\.'
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern $cubeSelectionPattern `
            -StartingOffset $cubeSelectionOffset `
            -TimeoutMilliseconds 10000)) {
        throw "A real Scene Objects row click did not select the newly created cube entity."
    }
    $rowEntity = $cameraTargetEntity
    $selectionOffset = $cubeSelectionOffset

    $actionsDisclosurePattern = '^HENKA_AUTOMATION_DIAGNOSTIC object_details_disclosure id=actions entity=' +
        $rowEntity + ' x=(?<x>-?(?:\d+(?:\.\d*)?|\.\d+)) y=(?<y>-?(?:\d+(?:\.\d*)?|\.\d+)) width=(?<width>-?(?:\d+(?:\.\d*)?|\.\d+)) height=(?<height>-?(?:\d+(?:\.\d*)?|\.\d+)) expanded=(?<expanded>[01])\.'
    $detailsScrollPattern = 'HENKA_AUTOMATION_DIAGNOSTIC details-scroll frame=\d+ point=\((?<pointX>[-0-9.]+),(?<pointY>[-0-9.]+)\) content=(?<content>[-0-9.]+) viewport=(?<viewport>[-0-9.]+) delta=(?<delta>[-0-9.]+) offset=(?<before>[-0-9.]+)->(?<after>[-0-9.]+) handled=(?<handled>[01]) authored=(?<authored>[01]) document=\d+'
    $actionsDisclosure = $null
    for ($actionsScrollAttempt = 0;
         $actionsScrollAttempt -lt 12 -and $null -eq $actionsDisclosure;
         ++$actionsScrollAttempt) {
        if (Wait-FileContainsAfterOffset `
                -Path $Context.StdoutPath `
                -Pattern $actionsDisclosurePattern `
                -StartingOffset $selectionOffset `
                -TimeoutMilliseconds 300) {
            $actionsDisclosure = Get-LastLogRegexMatch `
                -Path $Context.StdoutPath `
                -Pattern $actionsDisclosurePattern
            if ($null -ne $actionsDisclosure) {
                break
            }
        }

        $detailsMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
        if ($null -eq $detailsMatch) {
            throw "The selected object's visible Object Details viewport was unavailable for normal scroll navigation."
        }
        $detailsX = Convert-HenkaAutomationNumber $detailsMatch.Groups['x'].Value
        $detailsY = Convert-HenkaAutomationNumber $detailsMatch.Groups['y'].Value
        $detailsWidth = Convert-HenkaAutomationNumber $detailsMatch.Groups['width'].Value
        $detailsHeight = Convert-HenkaAutomationNumber $detailsMatch.Groups['height'].Value
        if ($detailsWidth -le 0.0 -or $detailsHeight -le 0.0) {
            throw "The selected object's Object Details viewport has no usable scroll area."
        }

        $scrollOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        Send-HenkaAutomationScroll `
            -EventPath $Context.AutomationInputPath `
            -X ($detailsX + ($detailsWidth * 0.5)) `
            -Y ($detailsY + ($detailsHeight * 0.55)) `
            -WheelDelta -1.0
        if (-not (Wait-FileContainsAfterOffset `
                -Path $Context.StdoutPath `
                -Pattern $detailsScrollPattern `
                -StartingOffset $scrollOffset `
                -TimeoutMilliseconds 5000)) {
            throw "The product did not report consumption of the Object Details scroll used to reach Actions."
        }
        $scroll = Get-LastLogRegexMatch `
            -Path $Context.StdoutPath `
            -Pattern $detailsScrollPattern
        if ($null -eq $scroll -or $scroll.Groups['handled'].Value -ne '1') {
            throw "The visible Object Details region did not own the scroll input needed to reach Actions."
        }
        $offsetBefore = Convert-HenkaAutomationNumber $scroll.Groups['before'].Value
        $offsetAfter = Convert-HenkaAutomationNumber $scroll.Groups['after'].Value
        if ([Math]::Abs($offsetAfter - $offsetBefore) -lt 0.01) {
            throw "Object Details consumed the scroll input but its content offset did not progress toward the Actions controls."
        }
    }
    if ($null -eq $actionsDisclosure) {
        throw "Bounded normal Object Details scrolling did not expose the selected object's Actions disclosure."
    }
    $focusControlStartOffset = $selectionOffset
    if ($actionsDisclosure.Groups['expanded'].Value -ne '1') {
        $actionsX = Convert-HenkaAutomationNumber $actionsDisclosure.Groups['x'].Value
        $actionsY = Convert-HenkaAutomationNumber $actionsDisclosure.Groups['y'].Value
        $actionsWidth = Convert-HenkaAutomationNumber $actionsDisclosure.Groups['width'].Value
        $actionsHeight = Convert-HenkaAutomationNumber $actionsDisclosure.Groups['height'].Value
        if ($actionsWidth -le 0.0 -or $actionsHeight -le 0.0) {
            throw "The product-reported Actions disclosure has no usable hit area."
        }
        $actionsDisclosureOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($actionsX + ($actionsWidth * 0.5)) -Y ($actionsY + ($actionsHeight * 0.5))
        $expandedActionsPattern = '^HENKA_AUTOMATION_DIAGNOSTIC object_details_disclosure id=actions entity=' +
            $rowEntity + ' x=.* expanded=1\.'
        if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $expandedActionsPattern -StartingOffset $actionsDisclosureOffset -TimeoutMilliseconds 10000)) {
            throw "Clicking the real Actions disclosure did not expand the selected object's action controls."
        }
        $focusControlStartOffset = $actionsDisclosureOffset
    }

    $focusControlPattern = '^HENKA_AUTOMATION_DIAGNOSTIC object_details_focus_camera_control entity=' +
        $rowEntity + ' label=Focus_Camera x=(?<x>-?(?:\d+(?:\.\d*)?|\.\d+)) y=(?<y>-?(?:\d+(?:\.\d*)?|\.\d+)) width=(?<width>-?(?:\d+(?:\.\d*)?|\.\d+)) height=(?<height>-?(?:\d+(?:\.\d*)?|\.\d+))\.'
    $focusControl = $null
    $focusControlScrollCount = 0
    for ($focusScrollAttempt = 0;
         $focusScrollAttempt -lt 12 -and $null -eq $focusControl;
         ++$focusScrollAttempt) {
        if (Wait-FileContainsAfterOffset `
                -Path $Context.StdoutPath `
                -Pattern $focusControlPattern `
                -StartingOffset $focusControlStartOffset `
                -TimeoutMilliseconds 300) {
            $focusControl = Get-LastLogRegexMatch `
                -Path $Context.StdoutPath `
                -Pattern $focusControlPattern
            if ($null -ne $focusControl) {
                break
            }
        }

        $detailsMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
        if ($null -eq $detailsMatch) {
            throw "The selected object's visible Object Details viewport was unavailable while navigating to Focus Camera."
        }
        $detailsX = Convert-HenkaAutomationNumber $detailsMatch.Groups['x'].Value
        $detailsY = Convert-HenkaAutomationNumber $detailsMatch.Groups['y'].Value
        $detailsWidth = Convert-HenkaAutomationNumber $detailsMatch.Groups['width'].Value
        $detailsHeight = Convert-HenkaAutomationNumber $detailsMatch.Groups['height'].Value
        if ($detailsWidth -le 0.0 -or $detailsHeight -le 0.0) {
            throw "The selected object's Object Details viewport has no usable scroll area for Focus Camera."
        }

        $focusScrollOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        Send-HenkaAutomationScroll `
            -EventPath $Context.AutomationInputPath `
            -X ($detailsX + ($detailsWidth * 0.5)) `
            -Y ($detailsY + ($detailsHeight * 0.55)) `
            -WheelDelta -1.0
        if (-not (Wait-FileContainsAfterOffset `
                -Path $Context.StdoutPath `
                -Pattern $detailsScrollPattern `
                -StartingOffset $focusScrollOffset `
                -TimeoutMilliseconds 5000)) {
            throw "The product did not report consumption of the Object Details scroll used to reach Focus Camera."
        }
        $focusScroll = Get-LastLogRegexMatch `
            -Path $Context.StdoutPath `
            -Pattern $detailsScrollPattern
        if ($null -eq $focusScroll -or $focusScroll.Groups['handled'].Value -ne '1') {
            throw "The visible Object Details region did not own the scroll input needed to reach Focus Camera."
        }
        $focusScrollBefore = Convert-HenkaAutomationNumber $focusScroll.Groups['before'].Value
        $focusScrollAfter = Convert-HenkaAutomationNumber $focusScroll.Groups['after'].Value
        if ($focusScrollAfter -le ($focusScrollBefore + 0.01)) {
            throw "Object Details reached its current scroll boundary before exposing the real Focus Camera control."
        }
        $focusControlScrollCount++
    }
    if ($null -eq $focusControl) {
        throw "Bounded normal Object Details scrolling did not expose the real Focus Camera control."
    }
    $detailsMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $focusControl -or $null -eq $detailsMatch) {
        throw "Focus Camera geometry or its visible Object Details panel was unavailable."
    }
    $focusX = Convert-HenkaAutomationNumber $focusControl.Groups['x'].Value
    $focusY = Convert-HenkaAutomationNumber $focusControl.Groups['y'].Value
    $focusWidth = Convert-HenkaAutomationNumber $focusControl.Groups['width'].Value
    $focusHeight = Convert-HenkaAutomationNumber $focusControl.Groups['height'].Value
    $detailsX = Convert-HenkaAutomationNumber $detailsMatch.Groups['x'].Value
    $detailsY = Convert-HenkaAutomationNumber $detailsMatch.Groups['y'].Value
    $detailsWidth = Convert-HenkaAutomationNumber $detailsMatch.Groups['width'].Value
    $detailsHeight = Convert-HenkaAutomationNumber $detailsMatch.Groups['height'].Value
    if ($focusWidth -le 0.0 -or $focusHeight -le 0.0 -or
        $focusX -lt ($detailsX - 0.5) -or $focusY -lt ($detailsY - 0.5) -or
        ($focusX + $focusWidth) -gt ($detailsX + $detailsWidth + 0.5) -or
        ($focusY + $focusHeight) -gt ($detailsY + $detailsHeight + 0.5)) {
        throw "The product-reported Focus Camera control escaped visible Object Details."
    }
    $focusActionOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($focusX + ($focusWidth * 0.5)) -Y ($focusY + ($focusHeight * 0.5))
    $focusActionPattern = '^HENKA_AUTOMATION_DIAGNOSTIC camera_focus_action entity=' +
        $rowEntity + ' result=(?<result>[01]) camera_changed=(?<changed>[01]) position_x=.*\.'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $focusActionPattern -StartingOffset $focusActionOffset -TimeoutMilliseconds 10000)) {
        throw "The actual Focus Camera click did not report the product action and resulting camera state."
    }
    $focusAction = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $focusActionPattern
    if ($null -eq $focusAction -or $focusAction.Groups['result'].Value -ne '1' -or
        $focusAction.Groups['changed'].Value -ne '1') {
        throw "Focus Camera did not change the authoritative camera for the selected opened-scene entity."
    }
    $focusScreenshot = Join-Path $Context.RuntimeDirectory "open-scene-camera-focused.png"
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory -RequestFile $Context.FrameCaptureRequestPath -Description "Packaged Open Scene camera focused on selected entity" -DestinationPath $focusScreenshot
    Write-Output "[pass] Packaged Focus Camera was reached through $focusControlScrollCount consumed Object Details scroll event(s) and changed the selected entity's camera framing."

    $expectedLiveCount = [int]$openedAttempt.ActiveDocumentObjectCount + 1
    $actionsPattern = 'scene_document_action_controls visible=1 document_object_count=' + $expectedLiveCount + ' selection_present=1 relative_path_empty=0 .* open_scene_rect='
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern $actionsPattern `
            -StartingOffset $addCubeOffset `
            -TimeoutMilliseconds 10000)) {
        throw "The product did not report the opened scene plus one newly authored cube and its active selection."
    }
    $liveActions = Get-SceneDocumentActionControls -Path $Context.StdoutPath
    if ($null -eq $liveActions -or
        [int]$liveActions.Groups['document_object_count'].Value -ne $expectedLiveCount -or
        $liveActions.Groups['selection_present'].Value -ne '1') {
        throw "The product scene-action controls did not expose the current post-cube document state."
    }
    $loadedCount = $expectedLiveCount
    $loadedSelection = '1'
    $actions = Get-SceneDocumentActionControls -Path $Context.StdoutPath
    $panelMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $actions -or $null -eq $panelMatch) {
        throw "Open Scene did not restore its product-owned action geometry."
    }
    $panel = [pscustomobject]@{ X = Convert-HenkaAutomationNumber $panelMatch.Groups['x'].Value; Y = Convert-HenkaAutomationNumber $panelMatch.Groups['y'].Value; Width = Convert-HenkaAutomationNumber $panelMatch.Groups['width'].Value; Height = Convert-HenkaAutomationNumber $panelMatch.Groups['height'].Value }
    $openButton = [pscustomobject]@{ X = Convert-HenkaAutomationNumber $actions.Groups['open_scene_x'].Value; Y = Convert-HenkaAutomationNumber $actions.Groups['open_scene_y'].Value; Width = Convert-HenkaAutomationNumber $actions.Groups['open_scene_width'].Value; Height = Convert-HenkaAutomationNumber $actions.Groups['open_scene_height'].Value }
    if ($openButton.Width -le 0.0 -or $openButton.Height -le 0.0 -or $openButton.X -lt ($panel.X - 0.5) -or $openButton.Y -lt ($panel.Y - 0.5) -or ($openButton.X + $openButton.Width) -gt ($panel.X + $panel.Width + 0.5) -or ($openButton.Y + $openButton.Height) -gt ($panel.Y + $panel.Height + 0.5)) {
        throw "The restored Open Scene hit region escaped visible Object Details."
    }
    $actions = Get-SceneDocumentActionControls -Path $Context.StdoutPath
    $panelMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $actions -or $null -eq $panelMatch -or
        $actions.Groups['relative_path_empty'].Value -ne '0') {
        throw "The invalid-path negative control requires a saved active scene."
    }
    $savePanel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $panelMatch.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $panelMatch.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $panelMatch.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $panelMatch.Groups['height'].Value
    }
    $saveButton = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $actions.Groups['save_x'].Value
        Y = Convert-HenkaAutomationNumber $actions.Groups['save_y'].Value
        Width = Convert-HenkaAutomationNumber $actions.Groups['save_width'].Value
        Height = Convert-HenkaAutomationNumber $actions.Groups['save_height'].Value
    }
    if (-not (Test-Path -LiteralPath $Context.ProjectManifestPath -PathType Leaf)) {
        throw "The successful fixture Save requires the project startup-scene manifest established by the earlier Save As workflow."
    }
    $fixtureManifestBeforeSave = Get-Content -LiteralPath $Context.ProjectManifestPath -Raw
    $fixtureStartupBeforeSave = [Regex]::Match($fixtureManifestBeforeSave, '(?m)^startup_scene=(?<path>[^\r\n]+)$')
    if (-not $fixtureStartupBeforeSave.Success) {
        throw "The project manifest did not expose its startup scene before the ordinary Save action."
    }
    $startupSceneBeforeFixtureSave = $fixtureStartupBeforeSave.Groups['path'].Value
    $activeSceneRelativePath = [string]$openedAttempt.ActiveRelativePath
    if ($activeSceneRelativePath -ne $openRelativePath) {
        throw "The Save regression precondition expected '$openRelativePath' but the active document is '$activeSceneRelativePath'."
    }
    $activeScenePath = [System.IO.Path]::GetFullPath((Join-Path $sceneDirectory $activeSceneRelativePath))
    $sceneDirectoryPrefix = $sceneDirectory + [System.IO.Path]::DirectorySeparatorChar
    if (-not $activeScenePath.StartsWith($sceneDirectoryPrefix, [System.StringComparison]::OrdinalIgnoreCase) -or
        -not (Test-Path -LiteralPath $activeScenePath -PathType Leaf)) {
        throw "The active scene Save regression target escaped the owned project scene directory: $activeSceneRelativePath"
    }
    $sceneHashBeforeFixtureSave = (Get-FileHash -LiteralPath $activeScenePath -Algorithm SHA256).Hash
    $sourceSceneHashBeforeFixtureSave = (Get-FileHash -LiteralPath $Context.SavedScenePath -Algorithm SHA256).Hash
    $fixtureSaveOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($saveButton.X + ($saveButton.Width * 0.5)) -Y ($saveButton.Y + ($saveButton.Height * 0.5))
    $fixtureSavedPattern = 'HENKA_AUTOMATION_DIAGNOSTIC scene_document_persistence action=saved name=' + [Regex]::Escape($Context.SceneName) + '\.'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $fixtureSavedPattern -StartingOffset $fixtureSaveOffset -TimeoutMilliseconds 15000)) {
        throw "The active edited scene was not saved through the real Save control before the clean-scene invalid-path check."
    }
    $activeSceneHashAfterFixtureSave = (Get-FileHash -LiteralPath $activeScenePath -Algorithm SHA256).Hash
    if ($activeSceneHashAfterFixtureSave -eq $sceneHashBeforeFixtureSave) {
        throw "Saving the product-authored Cube did not update the active scene fixture: $activeSceneRelativePath"
    }
    $sourceSceneHashAfterFixtureSave = (Get-FileHash -LiteralPath $Context.SavedScenePath -Algorithm SHA256).Hash
    if ($sourceSceneHashAfterFixtureSave -ne $sourceSceneHashBeforeFixtureSave -or
        $sourceSceneHashAfterFixtureSave -ne $Context.SavedSceneHash) {
        throw "Saving the active scene changed the preserved source fixture: $($Context.SavedScenePath)"
    }
    $fixtureManifestText = Get-Content -LiteralPath $Context.ProjectManifestPath -Raw
    $fixtureStartupScene = [Regex]::Match($fixtureManifestText, '(?m)^startup_scene=(?<path>[^\r\n]+)$')
    if (-not $fixtureStartupScene.Success -or
        $fixtureStartupScene.Groups['path'].Value -ne $startupSceneBeforeFixtureSave) {
        throw "Ordinary Save changed project startup scene from '$startupSceneBeforeFixtureSave' to '$($fixtureStartupScene.Groups['path'].Value)'."
    }
    $Context.ProjectManifestHash = (Get-FileHash -LiteralPath $Context.ProjectManifestPath -Algorithm SHA256).Hash

    $actions = Get-SceneDocumentActionControls -Path $Context.StdoutPath
    $panelMatch = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $actions -or $null -eq $panelMatch -or
        $null -eq $openedAttempt -or
        $openedAttempt.ActiveRelativePath -ne $openRelativePath) {
        throw "The last product-confirmed Open Scene path or current action geometry was unavailable before setting the project startup scene."
    }
    $expectedCurrentScenePath = [string]$openedAttempt.ActiveRelativePath
    $panel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $panelMatch.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $panelMatch.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $panelMatch.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $panelMatch.Groups['height'].Value
    }
    $openButton = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $actions.Groups['open_scene_x'].Value
        Y = Convert-HenkaAutomationNumber $actions.Groups['open_scene_y'].Value
        Width = Convert-HenkaAutomationNumber $actions.Groups['open_scene_width'].Value
        Height = Convert-HenkaAutomationNumber $actions.Groups['open_scene_height'].Value
    }
    if ($openButton.Width -le 0.0 -or $openButton.Height -le 0.0 -or
        $openButton.X -lt ($panel.X - 0.5) -or $openButton.Y -lt ($panel.Y - 0.5) -or
        ($openButton.X + $openButton.Width) -gt ($panel.X + $panel.Width + 0.5) -or
        ($openButton.Y + $openButton.Height) -gt ($panel.Y + $panel.Height + 0.5)) {
        throw "The fresh Open Scene hit region escaped visible Object Details."
    }
    $startupFormOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($openButton.X + ($openButton.Width * 0.5)) -Y ($openButton.Y + ($openButton.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $emptyOpenFormPattern -StartingOffset $startupFormOffset -TimeoutMilliseconds 10000)) {
        throw "Open Scene did not open for the startup-scene workflow."
    }
    $startupTargetRelativePath = $fixtureNames[0]
    $currentManifestText = Get-Content -LiteralPath $Context.ProjectManifestPath -Raw
    $currentStartupScene = [Regex]::Match($currentManifestText, '(?m)^startup_scene=(?<path>[^\r\n]+)$')
    if (-not $currentStartupScene.Success) {
        throw 'The project manifest did not expose its current startup scene before the product action.'
    }
    if ($currentStartupScene.Groups['path'].Value -eq $startupTargetRelativePath) {
        $startupTargetRelativePath = $fixtureNames[1]
    }
    $startupSelection = Invoke-SceneOpenCatalogSelection `
        -Context $Context `
        -RelativePath $startupTargetRelativePath `
        -Panel $panel
    if ($startupSelection.RelativePath -ne $startupTargetRelativePath) {
        throw 'The real Open Scene catalog did not select the intended startup-scene target.'
    }
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $pathControls) {
        throw 'The Open Scene form did not report the real Set Startup control.'
    }
    $startupButton = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $pathControls.Groups['startup_x'].Value
        Y = Convert-HenkaAutomationNumber $pathControls.Groups['startup_y'].Value
        Width = Convert-HenkaAutomationNumber $pathControls.Groups['startup_width'].Value
        Height = Convert-HenkaAutomationNumber $pathControls.Groups['startup_height'].Value
    }
    if ($startupButton.Width -le 0.0 -or $startupButton.Height -le 0.0 -or
        $startupButton.X -lt ($panel.X - 0.5) -or $startupButton.Y -lt ($panel.Y - 0.5) -or
        ($startupButton.X + $startupButton.Width) -gt ($panel.X + $panel.Width + 0.5) -or
        ($startupButton.Y + $startupButton.Height) -gt ($panel.Y + $panel.Height + 0.5)) {
        throw 'The product-reported Set Startup hit target escaped visible Object Details.'
    }
    $sceneHashBeforeStartupSelection = (Get-FileHash -LiteralPath $Context.SavedScenePath -Algorithm SHA256).Hash
    $startupActionOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($startupButton.X + ($startupButton.Width * 0.5)) -Y ($startupButton.Y + ($startupButton.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern 'HENKA_AUTOMATION_DIAGNOSTIC scene_startup_scene action=set' -StartingOffset $startupActionOffset -TimeoutMilliseconds 10000)) {
        throw 'The real Set Startup control produced no product-owned action result.'
    }
    $startupAction = Get-SceneStartupSelectionResult -Path $Context.StdoutPath
    if ($null -eq $startupAction -or [int]$startupAction.result -ne 0 -or
        $startupAction.relative_path -ne $startupTargetRelativePath -or
        $startupAction.current_scene_path -ne $expectedCurrentScenePath -or
        $startupAction.pending -ne '1') {
        throw "Set Startup did not preserve the active scene while selecting the requested startup scene."
    }
    $stagedManifestText = Get-Content -LiteralPath $Context.ProjectManifestPath -Raw
    $stagedStartupScene = [Regex]::Match($stagedManifestText, '(?m)^startup_scene=(?<path>[^\r\n]+)$')
    if (-not $stagedStartupScene.Success -or
        $stagedStartupScene.Groups['path'].Value -ne $currentStartupScene.Groups['path'].Value) {
        throw 'The real Set Startup action changed persisted project settings before Save.'
    }
    if ((Get-FileHash -LiteralPath $Context.ProjectManifestPath -Algorithm SHA256).Hash -ne $Context.ProjectManifestHash) {
        throw 'The pending startup-scene selection changed the saved project manifest before a Save transition.'
    }
    if ((Get-FileHash -LiteralPath $Context.SavedScenePath -Algorithm SHA256).Hash -ne $sceneHashBeforeStartupSelection) {
        throw 'Set Startup changed the currently saved scene instead of only updating project startup state.'
    }
    $Context.ProjectManifestHash = (Get-FileHash -LiteralPath $Context.ProjectManifestPath -Algorithm SHA256).Hash
    $startupScreenshot = Join-Path $Context.RuntimeDirectory 'open-scene-startup-selection.png'
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory -RequestFile $Context.FrameCaptureRequestPath -Description 'Packaged Open Scene startup selection' -DestinationPath $startupScreenshot

    # Prove a Discarded project-settings draft survives an Open that fails
    # after confirmation. The target is a run-owned copy of the already saved
    # scene; remove it only after the product has validated it and opened the
    # real transition prompt, so the failure occurs during the actual load.
    $failedOpenRelativePath = 'startup-discard-failure.hscene'
    $runtimeRoot = [System.IO.Path]::GetFullPath($Context.RuntimeDirectory).TrimEnd('\') + '\'
    $failedOpenPath = [System.IO.Path]::GetFullPath(
        (Join-Path (Split-Path -Parent $Context.SavedScenePath) $failedOpenRelativePath))
    if (-not $failedOpenPath.StartsWith($runtimeRoot, [System.StringComparison]::OrdinalIgnoreCase) -or
        (Test-Path -LiteralPath $failedOpenPath)) {
        throw 'The run-owned failed-Open fixture path is outside the packaged runtime or already exists.'
    }
    Copy-Item -LiteralPath $Context.SavedScenePath -Destination $failedOpenPath
    if (-not (Test-Path -LiteralPath $failedOpenPath -PathType Leaf) -or
        (Get-FileHash -LiteralPath $failedOpenPath -Algorithm SHA256).Hash -ne
            (Get-FileHash -LiteralPath $Context.SavedScenePath -Algorithm SHA256).Hash) {
        throw 'The run-owned failed-Open fixture did not preserve the saved scene bytes.'
    }
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $pathControls) {
        throw 'Current product-owned Open Scene controls were unavailable before the failed-transition check.'
    }
    $pathRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $pathControls.Groups['path_x'].Value
        Y = Convert-HenkaAutomationNumber $pathControls.Groups['path_y'].Value
        Width = Convert-HenkaAutomationNumber $pathControls.Groups['path_width'].Value
        Height = Convert-HenkaAutomationNumber $pathControls.Groups['path_height'].Value
    }
    $openRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $pathControls.Groups['open_x'].Value
        Y = Convert-HenkaAutomationNumber $pathControls.Groups['open_y'].Value
        Width = Convert-HenkaAutomationNumber $pathControls.Groups['open_width'].Value
        Height = Convert-HenkaAutomationNumber $pathControls.Groups['open_height'].Value
    }
    if ($pathRect.Width -le 0.0 -or $pathRect.Height -le 0.0 -or
        $openRect.Width -le 0.0 -or $openRect.Height -le 0.0) {
        throw 'The real Open Scene path or Open control had no usable hit area.'
    }
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($pathRect.X + ($pathRect.Width * 0.5)) -Y ($pathRect.Y + ($pathRect.Height * 0.5))
    Clear-HenkaTextField -EventPath $Context.AutomationInputPath
    $failedPathInputOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationText -EventPath $Context.AutomationInputPath -Text $failedOpenRelativePath
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern 'input record=\d+ type=text' -StartingOffset $failedPathInputOffset -TimeoutMilliseconds 10000)) {
        throw 'The product did not consume the run-owned failed-Open path.'
    }
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $pathControls -or
        $pathControls.Groups['relative_path'].Value -ne $failedOpenRelativePath) {
        throw 'The Open Scene form did not retain the run-owned target path.'
    }
    $openRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $pathControls.Groups['open_x'].Value
        Y = Convert-HenkaAutomationNumber $pathControls.Groups['open_y'].Value
        Width = Convert-HenkaAutomationNumber $pathControls.Groups['open_width'].Value
        Height = Convert-HenkaAutomationNumber $pathControls.Groups['open_height'].Value
    }
    $failedOpenPromptOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($openRect.X + ($openRect.Width * 0.5)) -Y ($openRect.Y + ($openRect.Height * 0.5))
    # Game Authoring's dirty query includes both scene-content changes and
    # project-settings drafts. The scene was saved immediately before staging
    # this startup-scene draft, so the aggregate dirty state is expected to be
    # true even though no scene-content edit occurred during this scenario.
    $startupDraftPrompt = '^HENKA_AUTOMATION_DIAGNOSTIC scene_transition_prompt_pending action=open dirty=1 scene_dirty=1 script_dirty=0 transform_dirty=0 '
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $startupDraftPrompt -StartingOffset $failedOpenPromptOffset -TimeoutMilliseconds 10000)) {
        throw 'Open did not ask how to handle the pending startup-scene draft before loading the validated target.'
    }
    $failedOpenDialog = Get-SceneTransitionDialogControls -Path $Context.StdoutPath -Action 'open'
    if ($null -eq $failedOpenDialog -or
        $failedOpenDialog.Groups['active_path'].Value -ne $openRelativePath -or
        $failedOpenDialog.Groups['scene_dirty'].Value -ne '1') {
        throw 'The failed-Open confirmation did not report the active scene and aggregate dirty state for the staged startup-scene draft.'
    }
    $expectedFailedSelection = $failedOpenDialog.Groups['selected_entity'].Value
    if ($expectedFailedSelection -notmatch '^\d+$') {
        throw 'The failed-Open confirmation did not report a canonical selected entity ID.'
    }
    $expectedFailedSelectionPresent = if ($expectedFailedSelection -eq '0') { '0' } else { '1' }
    $failedDiscardRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $failedOpenDialog.Groups['discard_x'].Value
        Y = Convert-HenkaAutomationNumber $failedOpenDialog.Groups['discard_y'].Value
        Width = Convert-HenkaAutomationNumber $failedOpenDialog.Groups['discard_width'].Value
        Height = Convert-HenkaAutomationNumber $failedOpenDialog.Groups['discard_height'].Value
    }
    if ($failedDiscardRect.Width -le 0.0 -or $failedDiscardRect.Height -le 0.0) {
        throw 'The real Discard control was unavailable for the failed-Open transition.'
    }
    Remove-Item -LiteralPath $failedOpenPath
    if (Test-Path -LiteralPath $failedOpenPath) {
        throw 'The run-owned target file remained after removal for the controlled load failure.'
    }
    $failedOpenResultOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($failedDiscardRect.X + ($failedDiscardRect.Width * 0.5)) -Y ($failedDiscardRect.Y + ($failedDiscardRect.Height * 0.5))
    $failedOpenAttempt = Get-HenkaSceneOpenAttemptAfterOffset -Path $Context.StdoutPath -StartingOffset $failedOpenResultOffset -TimeoutMilliseconds 15000
    if ($null -eq $failedOpenAttempt -or [int]$failedOpenAttempt.Result -eq 0 -or
        $failedOpenAttempt.ActiveName -ne $failedOpenDialog.Groups['active_name'].Value -or
        $failedOpenAttempt.ActiveRelativePath -ne $openRelativePath -or
        $failedOpenAttempt.ActiveDocumentObjectCount -ne $failedOpenDialog.Groups['object_count'].Value -or
        $failedOpenAttempt.SelectionPresent -ne $expectedFailedSelectionPresent -or
        $failedOpenAttempt.SelectedEntity -ne $expectedFailedSelection) {
        throw 'A failed Open after Discard did not retain the same active scene, objects, and selection.'
    }
    if ((Get-FileHash -LiteralPath $Context.ProjectManifestPath -Algorithm SHA256).Hash -ne $Context.ProjectManifestHash -or
        (Get-FileHash -LiteralPath $Context.SavedScenePath -Algorithm SHA256).Hash -ne $Context.SavedSceneHash) {
        throw 'The failed Open changed the saved project manifest or active scene file.'
    }

    # A fresh transition prompt is the product-owned proof that the startup
    # draft survived the failed Discard. Cancel it without changing the draft.
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $pathControls) {
        throw 'The Open Scene form was not restored after the failed transition.'
    }
    $pathRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $pathControls.Groups['path_x'].Value
        Y = Convert-HenkaAutomationNumber $pathControls.Groups['path_y'].Value
        Width = Convert-HenkaAutomationNumber $pathControls.Groups['path_width'].Value
        Height = Convert-HenkaAutomationNumber $pathControls.Groups['path_height'].Value
    }
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($pathRect.X + ($pathRect.Width * 0.5)) -Y ($pathRect.Y + ($pathRect.Height * 0.5))
    Clear-HenkaTextField -EventPath $Context.AutomationInputPath
    $retainedPathOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationText -EventPath $Context.AutomationInputPath -Text $openRelativePath
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern 'input record=\d+ type=text' -StartingOffset $retainedPathOffset -TimeoutMilliseconds 10000)) {
        throw 'The product did not consume the valid path for verifying the retained startup-scene draft.'
    }
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $pathControls) {
        throw 'Fresh product-owned Open Scene geometry was unavailable after restoring the valid retry path.'
    }
    $retainedOpenRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $pathControls.Groups['open_x'].Value
        Y = Convert-HenkaAutomationNumber $pathControls.Groups['open_y'].Value
        Width = Convert-HenkaAutomationNumber $pathControls.Groups['open_width'].Value
        Height = Convert-HenkaAutomationNumber $pathControls.Groups['open_height'].Value
    }
    if ($retainedOpenRect.Width -le 0.0 -or $retainedOpenRect.Height -le 0.0) {
        throw 'The refreshed Open control had no usable hit area for the retained-draft check.'
    }
    $retainedPromptOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($retainedOpenRect.X + ($retainedOpenRect.Width * 0.5)) -Y ($retainedOpenRect.Y + ($retainedOpenRect.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $startupDraftPrompt -StartingOffset $retainedPromptOffset -TimeoutMilliseconds 10000)) {
        throw 'The startup-scene draft was lost after the failed Open and Discard decision.'
    }
    $retainedDialog = Get-SceneTransitionDialogControls -Path $Context.StdoutPath -Action 'open'
    if ($null -eq $retainedDialog -or
        $retainedDialog.Groups['active_path'].Value -ne $openRelativePath -or
        $retainedDialog.Groups['scene_dirty'].Value -ne '1') {
        throw 'The retry prompt did not report the retained startup-scene draft and active scene.'
    }
    $retainedCancel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $retainedDialog.Groups['cancel_x'].Value
        Y = Convert-HenkaAutomationNumber $retainedDialog.Groups['cancel_y'].Value
        Width = Convert-HenkaAutomationNumber $retainedDialog.Groups['cancel_width'].Value
        Height = Convert-HenkaAutomationNumber $retainedDialog.Groups['cancel_height'].Value
    }
    $retainedCancelOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($retainedCancel.X + ($retainedCancel.Width * 0.5)) -Y ($retainedCancel.Y + ($retainedCancel.Height * 0.5))
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern '^HENKA_AUTOMATION_DIAGNOSTIC scene_path_editor_controls visible=1 mode=open ' -StartingOffset $retainedCancelOffset -TimeoutMilliseconds 10000) -or
        $null -eq $pathControls -or
        $pathControls.Groups['relative_path'].Value -ne $openRelativePath) {
        throw 'Cancel did not restore the Open Scene form and active-scene path after preserving the startup-scene draft.'
    }
    $retainedPathRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $pathControls.Groups['path_x'].Value
        Y = Convert-HenkaAutomationNumber $pathControls.Groups['path_y'].Value
        Width = Convert-HenkaAutomationNumber $pathControls.Groups['path_width'].Value
        Height = Convert-HenkaAutomationNumber $pathControls.Groups['path_height'].Value
    }
    if ($retainedPathRect.Width -le 0.0 -or $retainedPathRect.Height -le 0.0) {
        throw 'The restored Open Scene path field had no usable hit area.'
    }
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($retainedPathRect.X + ($retainedPathRect.Width * 0.5)) -Y ($retainedPathRect.Y + ($retainedPathRect.Height * 0.5))
    Clear-HenkaTextField -EventPath $Context.AutomationInputPath
    $startupPathOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationText -EventPath $Context.AutomationInputPath -Text $startupTargetRelativePath
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern 'input record=\d+ type=text' -StartingOffset $startupPathOffset -TimeoutMilliseconds 10000)) {
        throw 'The product did not consume the startup-scene path before the invalid-path negative control.'
    }
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $pathControls -or
        $pathControls.Groups['relative_path'].Value -ne $startupTargetRelativePath) {
        throw 'The Open Scene form did not retain the startup-scene path entered after Cancel.'
    }
    Write-Output '[pass] Packaged Open Scene retained a startup-scene draft when a validated target disappeared before the confirmed load; Cancel retained the active scene and restored the picker, and the saved scene and manifest remained unchanged.'

    $pathRect = [pscustomobject]@{ X = Convert-HenkaAutomationNumber $pathControls.Groups['path_x'].Value; Y = Convert-HenkaAutomationNumber $pathControls.Groups['path_y'].Value; Width = Convert-HenkaAutomationNumber $pathControls.Groups['path_width'].Value; Height = Convert-HenkaAutomationNumber $pathControls.Groups['path_height'].Value }
    $openRect = [pscustomobject]@{ X = Convert-HenkaAutomationNumber $pathControls.Groups['open_x'].Value; Y = Convert-HenkaAutomationNumber $pathControls.Groups['open_y'].Value; Width = Convert-HenkaAutomationNumber $pathControls.Groups['open_width'].Value; Height = Convert-HenkaAutomationNumber $pathControls.Groups['open_height'].Value }
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($pathRect.X + ($pathRect.Width * 0.5)) -Y ($pathRect.Y + ($pathRect.Height * 0.5))
    Clear-HenkaTextField -EventPath $Context.AutomationInputPath
    $invalidPath = '../escape.hscene'
    $invalidTextOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationText -EventPath $Context.AutomationInputPath -Text $invalidPath
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern 'input record=\d+ type=text' -StartingOffset $invalidTextOffset -TimeoutMilliseconds 10000)) {
        throw "The invalid Open Scene path text was not consumed by the product."
    }
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $pathControls) {
        throw "Fresh Open Scene path geometry was unavailable after entering the invalid path."
    }
    $openRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $pathControls.Groups['open_x'].Value
        Y = Convert-HenkaAutomationNumber $pathControls.Groups['open_y'].Value
        Width = Convert-HenkaAutomationNumber $pathControls.Groups['open_width'].Value
        Height = Convert-HenkaAutomationNumber $pathControls.Groups['open_height'].Value
    }
    $invalidPendingOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($openRect.X + ($openRect.Width * 0.5)) -Y ($openRect.Y + ($openRect.Height * 0.5))
    $rejected = Get-HenkaSceneOpenAttemptAfterOffset -Path $Context.StdoutPath -StartingOffset $invalidPendingOffset -TimeoutMilliseconds 15000
    if ($null -eq $rejected) {
        throw "The invalid Open request did not publish a complete product-owned scene-open result after the current action boundary."
    }
    if (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern 'scene_transition_prompt_pending action=open' -StartingOffset $invalidPendingOffset -TimeoutMilliseconds 100) {
        throw "A rejected Open path incorrectly entered the unsaved-change transition prompt."
    }
    if ([int]$rejected.Result -eq 0 -or
        $rejected.RelativePathEmpty -ne '0' -or
        $rejected.ActiveName -ne $Context.SceneName -or
        $rejected.ActiveRelativePath -ne $openRelativePath -or
        [int]$rejected.ActiveDocumentObjectCount -ne $loadedCount -or
        $rejected.SelectionPresent -ne $loadedSelection) {
        throw "Rejected Open changed authoritative active scene state: result=$($rejected.Result) path_empty=$($rejected.RelativePathEmpty) name='$($rejected.ActiveName)' path='$($rejected.ActiveRelativePath)' objects=$($rejected.ActiveDocumentObjectCount) selection=$($rejected.SelectionPresent); expected the pre-operation scene/document/selection state to remain unchanged."
    }
    $invalidTargetPath = [System.IO.Path]::GetFullPath((Join-Path (Split-Path -Parent $Context.SavedScenePath) '..\escape.hscene'))
    if (Test-Path -LiteralPath $invalidTargetPath) {
        throw "Rejected Open created an out-of-project scene file at '$invalidTargetPath'."
    }
    $actualSavedSceneHash = (Get-FileHash -LiteralPath $Context.SavedScenePath -Algorithm SHA256).Hash
    if ($actualSavedSceneHash -ne $Context.SavedSceneHash) {
        throw "Rejected Open modified the saved source scene (expected SHA256 $($Context.SavedSceneHash), actual $actualSavedSceneHash)."
    }
    $actualProjectManifestHash = (Get-FileHash -LiteralPath $Context.ProjectManifestPath -Algorithm SHA256).Hash
    if ($actualProjectManifestHash -ne $Context.ProjectManifestHash) {
        throw "Rejected Open modified the startup manifest (expected SHA256 $($Context.ProjectManifestHash), actual $actualProjectManifestHash)."
    }
    $failureScreenshot = Join-Path $Context.RuntimeDirectory "open-scene-rejected.png"
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory -RequestFile $Context.FrameCaptureRequestPath -Description "Packaged rejected Open Scene path" -DestinationPath $failureScreenshot
    $invalidCancelOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    $pathControls = Get-SceneOpenControls -Path $Context.StdoutPath
    if ($null -eq $pathControls) {
        throw "Fresh Open Scene path geometry was unavailable before canceling the rejected path."
    }
    $cancelRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $pathControls.Groups['cancel_x'].Value
        Y = Convert-HenkaAutomationNumber $pathControls.Groups['cancel_y'].Value
        Width = Convert-HenkaAutomationNumber $pathControls.Groups['cancel_width'].Value
        Height = Convert-HenkaAutomationNumber $pathControls.Groups['cancel_height'].Value
    }
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($cancelRect.X + ($cancelRect.Width * 0.5)) -Y ($cancelRect.Y + ($cancelRect.Height * 0.5))
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern 'scene_document_action_controls visible=1 ' -StartingOffset $invalidCancelOffset -TimeoutMilliseconds 10000)) {
        throw "Canceling the rejected Open path did not return to the current scene controls."
    }

    $closeDraftName = 'Close Draft'
    # Scene Name geometry is published only when its bounds change. Closing the
    # path overlay restores the scene action controls, but the unchanged name
    # rectangle is intentionally not emitted again. Read its latest
    # product-owned geometry immediately before the next real interaction.
    $closeNameControls = Get-SceneNameControls -Path $Context.StdoutPath
    if ($null -eq $closeNameControls) {
        throw "The loaded scene name control was unavailable for the close-protection workflow."
    }
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ((Convert-HenkaAutomationNumber $closeNameControls.Groups['field_x'].Value) + ((Convert-HenkaAutomationNumber $closeNameControls.Groups['field_width'].Value) * 0.5)) -Y ((Convert-HenkaAutomationNumber $closeNameControls.Groups['field_y'].Value) + ((Convert-HenkaAutomationNumber $closeNameControls.Groups['field_height'].Value) * 0.5))
    Clear-HenkaTextField -EventPath $Context.AutomationInputPath
    $closeDraftInputOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationText -EventPath $Context.AutomationInputPath -Text $closeDraftName
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern 'input record=\d+ type=text' -StartingOffset $closeDraftInputOffset -TimeoutMilliseconds 10000)) {
        throw "The product did not consume the deliberate close-test name before the Rename action."
    }
    $closeNameControls = Get-SceneNameControls -Path $Context.StdoutPath
    if ($null -eq $closeNameControls) {
        throw "Fresh product-owned Scene Name geometry was unavailable immediately before the close-test Rename."
    }
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ((Convert-HenkaAutomationNumber $closeNameControls.Groups['rename_x'].Value) + ((Convert-HenkaAutomationNumber $closeNameControls.Groups['rename_width'].Value) * 0.5)) -Y ((Convert-HenkaAutomationNumber $closeNameControls.Groups['rename_y'].Value) + ((Convert-HenkaAutomationNumber $closeNameControls.Groups['rename_height'].Value) * 0.5))
    $closeDraftPattern = 'HENKA_AUTOMATION_DIAGNOSTIC scene_name_rename result=success name=' + [Regex]::Escape($closeDraftName) + '\.'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $closeDraftPattern -StartingOffset $invalidCancelOffset -TimeoutMilliseconds 10000)) {
        throw "The real Scene Name control did not publish the deliberate unsaved close-test edit."
    }
    $savedSceneHashBeforeClose = (Get-FileHash -LiteralPath $Context.SavedScenePath -Algorithm SHA256).Hash

    $closeRequestOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    if (-not $Context.Process.CloseMainWindow()) {
        throw "Windows did not deliver the normal close request to the packaged Henka window."
    }
    $closePendingPattern = 'HENKA_AUTOMATION_DIAGNOSTIC scene_document_persistence action=close_confirmation_pending name=' + [Regex]::Escape($closeDraftName) + ' script_dirty=0 transform_dirty=0\.'
    $closeDirtyPattern = 'HENKA_AUTOMATION_DIAGNOSTIC scene_transition_prompt_pending action=close dirty=1 scene_dirty=1 script_dirty=0 transform_dirty=0 scene_dirty_query_result=0 terrain_dirty_query_result=0 terrain_dirty_regions=0 target_path=' + [Regex]::Escape($openRelativePath) + '\.'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $closePendingPattern -StartingOffset $closeRequestOffset -TimeoutMilliseconds 10000) -or
        -not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $closeDirtyPattern -StartingOffset $closeRequestOffset -TimeoutMilliseconds 10000)) {
        throw "The normal window-close message did not produce the expected dirty-scene protection state."
    }
    $closeDialog = Get-SceneTransitionDialogControls -Path $Context.StdoutPath -Action 'close'
    if ($null -eq $closeDialog -or $closeDialog.Groups['active_name'].Value -ne $closeDraftName -or
        $closeDialog.Groups['active_path'].Value -ne $openRelativePath -or
        $closeDialog.Groups['scene_dirty'].Value -ne '1' -or
        $closeDialog.Groups['transform_dirty'].Value -ne '0' -or
        [int]$closeDialog.Groups['terrain_dirty_regions'].Value -ne 0) {
        throw "The close prompt did not expose the current canonical scene and separate dirty-state authorities."
    }
    $closeContentWidth = [int]$closeDialog.Groups['content_width'].Value
    $closeContentHeight = [int]$closeDialog.Groups['content_height'].Value
    $closeCancel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $closeDialog.Groups['cancel_x'].Value
        Y = Convert-HenkaAutomationNumber $closeDialog.Groups['cancel_y'].Value
        Width = Convert-HenkaAutomationNumber $closeDialog.Groups['cancel_width'].Value
        Height = Convert-HenkaAutomationNumber $closeDialog.Groups['cancel_height'].Value
    }
    if ($closeCancel.Width -le 0.0 -or $closeCancel.Height -le 0.0 -or
        $closeCancel.X -lt -0.5 -or $closeCancel.Y -lt -0.5 -or
        ($closeCancel.X + $closeCancel.Width) -gt ($closeContentWidth + 0.5) -or
        ($closeCancel.Y + $closeCancel.Height) -gt ($closeContentHeight + 0.5)) {
        throw "The close dialog Cancel target escaped the visible application content."
    }
    $closePromptScreenshot = Join-Path $Context.RuntimeDirectory 'close-unsaved-scene.png'
    $null = Save-HenkaProductFramebufferScreenshot -Process $Context.Process -StdoutPath $Context.StdoutPath -CaptureDirectory $Context.FrameCaptureDirectory -RequestFile $Context.FrameCaptureRequestPath -Description 'Packaged close unsaved-scene prompt' -DestinationPath $closePromptScreenshot
    $closeCancelOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaAutomationClickAt -EventPath $Context.AutomationInputPath -X ($closeCancel.X + ($closeCancel.Width * 0.5)) -Y ($closeCancel.Y + ($closeCancel.Height * 0.5))
    $closeCancelledDecision = Get-HenkaSceneTransitionDecisionAfterOffset -Path $Context.StdoutPath -Action 'close' -Choice 'cancel' -StartingOffset $closeCancelOffset -TimeoutMilliseconds 10000
    if ($null -eq $closeCancelledDecision -or
        $closeCancelledDecision.SceneRetained -ne '1' -or
        $closeCancelledDecision.SceneDirty -ne $closeDialog.Groups['scene_dirty'].Value -or
        $closeCancelledDecision.TransformDirty -ne '0' -or
        $closeCancelledDecision.TerrainDirtyRegions -ne $closeDialog.Groups['terrain_dirty_regions'].Value -or
        $closeCancelledDecision.ActiveName -ne $closeDraftName -or
        $closeCancelledDecision.ActivePath -ne $openRelativePath -or
        $closeCancelledDecision.ObjectCount -ne $closeDialog.Groups['object_count'].Value -or
        $closeCancelledDecision.SelectedEntity -ne $closeDialog.Groups['selected_entity'].Value) {
        throw "Canceling the window-close prompt did not retain the same scene identity and selection."
    }
    if ((Get-FileHash -LiteralPath $Context.ProjectManifestPath -Algorithm SHA256).Hash -ne $Context.ProjectManifestHash) {
        throw 'Canceling the window-close transition changed the saved project manifest.'
    }
    $Context.Process.Refresh()
    if ($Context.Process.HasExited) {
        throw "Canceling the window-close prompt still exited the packaged editor."
    }

    if ($loadedCount -lt 1 -or $loadedSelection -ne '1') {
        throw "[FIXTURE/PRECONDITION] Close Save while Play requires the already-proven opened scene with its authored Cube selected."
    }
    $expectedPlayEntity = [string]$closeCancelledDecision.SelectedEntity
    if ($expectedPlayEntity -notmatch '^\d+$' -or $expectedPlayEntity -eq '0') {
        throw "[FIXTURE/PRECONDITION] The retained scene did not report one canonical selected entity for the Play workflow."
    }
    $Context.SceneName = $closeDraftName
    Invoke-HenkaPackagedScriptEditorUnsavedChangeWorkflow -Context $Context
    if ([string]$Context.ScriptEditorEntity -ne $expectedPlayEntity) {
        throw "[HARNESS/PRECONDITION] Script Editor setup selected entity $($Context.ScriptEditorEntity), while the retained Play selection is $expectedPlayEntity."
    }
    Invoke-HenkaPackagedScriptEditorDirtySourceEdit -Context $Context -Entity ([UInt64]$expectedPlayEntity)
    $savedSceneHashBeforeClose = (Get-FileHash -LiteralPath $Context.SavedScenePath -Algorithm SHA256).Hash

    $physicsDisclosurePattern = 'HENKA_AUTOMATION_DIAGNOSTIC game_authoring_physics_disclosure [^\r\n]*\.'
    $playControlsPattern = 'HENKA_AUTOMATION_DIAGNOSTIC game_authoring_play_controls [^\r\n]*\.'
    $playControls = $null
    $detailsForPlay = $null
    $playControlsFresh = $false
    $physicsDisclosureOpened = $false

    # Closing the unsaved-scene prompt is a state transition. The last Physics
    # row report may predate that transition, so refresh its product-owned hit
    # geometry through ordinary Object Details scrolling before using it.
    $physicsBeforeRefresh = Get-GameAuthoringPhysicsDisclosureControls `
        -Path $Context.StdoutPath
    if ($null -eq $physicsBeforeRefresh -or
        $null -eq $physicsBeforeRefresh.Fields -or
        $physicsBeforeRefresh.Fields.entity_id -ne $expectedPlayEntity) {
        throw "[HARNESS/OBSERVATION] Physics row identity was unavailable before refreshing post-cancel geometry for entity $expectedPlayEntity."
    }
    $detailsBeforePhysicsRefresh = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $detailsBeforePhysicsRefresh) {
        throw '[HARNESS/OBSERVATION] Current Object Details geometry was unavailable before refreshing Physics row geometry.'
    }
    $physicsAfterGeometryRefresh = $null
    $physicsRefreshScrollCount = 0
    for ($physicsScrollAttempt = 0;
         $physicsScrollAttempt -lt 12 -and $null -eq $physicsAfterGeometryRefresh;
         ++$physicsScrollAttempt) {
        $detailsBeforePhysicsRefresh = Get-DetailsPanelGeometry -Path $Context.StdoutPath
        if ($null -eq $detailsBeforePhysicsRefresh) {
            throw '[HARNESS/OBSERVATION] Current Object Details geometry became unavailable while navigating to Physics.'
        }
        $currentDetailsRect = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $detailsBeforePhysicsRefresh.Groups['x'].Value
            Y = Convert-HenkaAutomationNumber $detailsBeforePhysicsRefresh.Groups['y'].Value
            Width = Convert-HenkaAutomationNumber $detailsBeforePhysicsRefresh.Groups['width'].Value
            Height = Convert-HenkaAutomationNumber $detailsBeforePhysicsRefresh.Groups['height'].Value
        }
        if ($currentDetailsRect.Width -le 0.0 -or $currentDetailsRect.Height -le 0.0) {
            throw '[HARNESS/OBSERVATION] Current Object Details viewport has no usable scroll area while navigating to Physics.'
        }
        $physicsRefreshOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        Send-HenkaAutomationScroll `
            -EventPath $Context.AutomationInputPath `
            -X ($currentDetailsRect.X + ($currentDetailsRect.Width * 0.5)) `
            -Y ($currentDetailsRect.Y + ($currentDetailsRect.Height * 0.5)) `
            -WheelDelta -1.0
        if (-not (Wait-FileContainsAfterOffset `
                -Path $Context.StdoutPath `
                -Pattern $detailsScrollPattern `
                -StartingOffset $physicsRefreshOffset `
                -TimeoutMilliseconds 5000)) {
            throw '[HARNESS/OBSERVATION] The product did not report consumption of the Object Details scroll used to refresh Physics geometry.'
        }
        $physicsGeometryRefreshScroll = Get-LastLogRegexMatch `
            -Path $Context.StdoutPath `
            -Pattern $detailsScrollPattern
        if ($null -eq $physicsGeometryRefreshScroll -or
            $physicsGeometryRefreshScroll.Groups['handled'].Value -ne '1') {
            throw '[PRODUCT/UI] Object Details did not own the scroll used to refresh Physics geometry.'
        }
        $physicsRefreshScrollBefore = Convert-HenkaAutomationNumber $physicsGeometryRefreshScroll.Groups['before'].Value
        $physicsRefreshScrollAfter = Convert-HenkaAutomationNumber $physicsGeometryRefreshScroll.Groups['after'].Value
        if ($physicsRefreshScrollAfter -le $physicsRefreshScrollBefore) {
            throw "[HARNESS/REACHABILITY] Object Details scroll did not progress toward the later Physics controls from offset $physicsRefreshScrollAfter."
        }
        $physicsRefreshScrollCount++

        # The disclosure reports geometry only while its row participates in
        # the visible draw path. Keep scrolling only while product telemetry
        # proves that the real Details content continues toward that row.
        if (Wait-FileContainsAfterOffset `
                -Path $Context.StdoutPath `
                -Pattern $physicsDisclosurePattern `
                -StartingOffset $physicsRefreshOffset `
                -TimeoutMilliseconds 1000) {
            $candidatePhysicsGeometry = Get-GameAuthoringPhysicsDisclosureControls `
                -Path $Context.StdoutPath
            if ($null -eq $candidatePhysicsGeometry -or
                $null -eq $candidatePhysicsGeometry.Fields) {
                throw '[HARNESS/OBSERVATION] The fresh Physics geometry report could not be parsed.'
            }
            if ($candidatePhysicsGeometry.Fields.entity_id -ne $expectedPlayEntity) {
                throw "[PRODUCT/STATE] Fresh Physics disclosure geometry belongs to entity $($candidatePhysicsGeometry.Fields.entity_id), not retained selection $expectedPlayEntity."
            }
            if ($candidatePhysicsGeometry.Fields.rect -ne $physicsBeforeRefresh.Fields.rect) {
                $physicsAfterGeometryRefresh = $candidatePhysicsGeometry
            }
        }
    }
    if ($null -eq $physicsAfterGeometryRefresh) {
        throw '[HARNESS/OBSERVATION] Bounded, consumed Object Details scrolling did not produce a fresh Physics disclosure rectangle for the retained entity.'
    }
    $detailsAfterPhysicsRefresh = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $detailsAfterPhysicsRefresh) {
        throw '[HARNESS/OBSERVATION] Current Object Details bounds were unavailable after Physics geometry refresh.'
    }
    $detailsAfterPhysicsRefreshRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $detailsAfterPhysicsRefresh.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $detailsAfterPhysicsRefresh.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $detailsAfterPhysicsRefresh.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $detailsAfterPhysicsRefresh.Groups['height'].Value
    }
    $freshPhysicsRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $physicsAfterGeometryRefresh.Groups['disclosure_x'].Value
        Y = Convert-HenkaAutomationNumber $physicsAfterGeometryRefresh.Groups['disclosure_y'].Value
        Width = Convert-HenkaAutomationNumber $physicsAfterGeometryRefresh.Groups['disclosure_width'].Value
        Height = Convert-HenkaAutomationNumber $physicsAfterGeometryRefresh.Groups['disclosure_height'].Value
    }
    if ($freshPhysicsRect.Width -le 0.0 -or $freshPhysicsRect.Height -le 0.0 -or
        $freshPhysicsRect.X -lt ($detailsAfterPhysicsRefreshRect.X - 0.5) -or
        $freshPhysicsRect.Y -lt ($detailsAfterPhysicsRefreshRect.Y - 0.5) -or
        ($freshPhysicsRect.X + $freshPhysicsRect.Width) -gt ($detailsAfterPhysicsRefreshRect.X + $detailsAfterPhysicsRefreshRect.Width + 0.5) -or
        ($freshPhysicsRect.Y + $freshPhysicsRect.Height) -gt ($detailsAfterPhysicsRefreshRect.Y + $detailsAfterPhysicsRefreshRect.Height + 0.5)) {
        throw '[PRODUCT/UI] Fresh Physics disclosure geometry escaped the visible Object Details panel.'
    }
    Write-Output "[pass] Refreshed Physics row bounds through $physicsRefreshScrollCount consumed Object Details scroll event(s) after canceling the scene-close prompt."

    for ($navigation = 0; $navigation -lt 24; ++$navigation) {
        $physicsDisclosure = Get-GameAuthoringPhysicsDisclosureControls -Path $Context.StdoutPath
        if ($null -eq $physicsDisclosure -or $null -eq $physicsDisclosure.Fields) {
            throw "[HARNESS/OBSERVATION] The product did not report current Physics disclosure state and geometry."
        }
        if ($physicsDisclosure.Fields.entity_id -ne $expectedPlayEntity) {
            throw "[PRODUCT/STATE] Physics disclosure telemetry belongs to entity $($physicsDisclosure.Fields.entity_id), not retained selection $expectedPlayEntity."
        }
        if ($physicsDisclosure.Fields.expanded -eq '1') {
            $physicsDisclosureOpened = $true
        }
        $detailsForPlay = Get-DetailsPanelGeometry -Path $Context.StdoutPath
        if ($null -eq $detailsForPlay) {
            throw "[HARNESS/OBSERVATION] Object Details geometry was unavailable while opening Physics and locating Play."
        }
        $detailsRect = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $detailsForPlay.Groups['x'].Value
            Y = Convert-HenkaAutomationNumber $detailsForPlay.Groups['y'].Value
            Width = Convert-HenkaAutomationNumber $detailsForPlay.Groups['width'].Value
            Height = Convert-HenkaAutomationNumber $detailsForPlay.Groups['height'].Value
        }
        $physicsRect = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $physicsDisclosure.Groups['disclosure_x'].Value
            Y = Convert-HenkaAutomationNumber $physicsDisclosure.Groups['disclosure_y'].Value
            Width = Convert-HenkaAutomationNumber $physicsDisclosure.Groups['disclosure_width'].Value
            Height = Convert-HenkaAutomationNumber $physicsDisclosure.Groups['disclosure_height'].Value
        }
        $physicsRectVisible = $physicsRect.Width -gt 0.0 -and $physicsRect.Height -gt 0.0 -and
            $physicsRect.X -ge ($detailsRect.X - 0.5) -and
            $physicsRect.Y -ge ($detailsRect.Y - 0.5) -and
            ($physicsRect.X + $physicsRect.Width) -le ($detailsRect.X + $detailsRect.Width + 0.5) -and
            ($physicsRect.Y + $physicsRect.Height) -le ($detailsRect.Y + $detailsRect.Height + 0.5)

        if ($physicsDisclosure.Fields.expanded -eq '0' -and $physicsRectVisible) {
            $physicsToggleOffset = Get-FileLengthSafe -Path $Context.StdoutPath
            Send-HenkaObservedAutomationClick `
                -EventPath $Context.AutomationInputPath `
                -StdoutPath $Context.StdoutPath `
                -X ($physicsRect.X + ($physicsRect.Width * 0.5)) `
                -Y ($physicsRect.Y + ($physicsRect.Height * 0.5)) `
                -Purpose 'Game Authoring Physics disclosure' | Out-Null
            if (-not (Wait-FileContainsAfterOffset `
                    -Path $Context.StdoutPath `
                    -Pattern $physicsDisclosurePattern `
                    -StartingOffset $physicsToggleOffset `
                    -TimeoutMilliseconds 5000)) {
                throw "[HARNESS/OBSERVATION] The Physics click was consumed, but the product did not report the disclosure state transition."
            }
            $physicsAfterClick = Get-GameAuthoringPhysicsDisclosureControls -Path $Context.StdoutPath
            if ($null -eq $physicsAfterClick -or
                $physicsAfterClick.Fields.entity_id -ne $expectedPlayEntity -or
                $physicsAfterClick.Fields.expanded -ne '1') {
                throw "[PRODUCT/UI] The real Physics disclosure click did not expand Physics for the retained selected entity."
            }
            $physicsDisclosureOpened = $true
            if (Wait-FileContainsAfterOffset `
                    -Path $Context.StdoutPath `
                    -Pattern $playControlsPattern `
                    -StartingOffset $physicsToggleOffset `
                    -TimeoutMilliseconds 250) {
                $playControlsFresh = $true
            }
            Write-Output "[pass] Expanded Physics for selected entity $expectedPlayEntity through its current product hit rectangle."
            continue
        }

        $playControls = Get-GameAuthoringPlayControls -Path $Context.StdoutPath
        if ($playControlsFresh -and $null -ne $playControls -and $null -ne $playControls.Fields) {
            if ($playControls.Fields.entity_id -ne $expectedPlayEntity -or
                $playControls.Fields.play_state -ne '0') {
                throw "[PRODUCT/STATE] The visible Play controls did not report the retained selected entity in the stopped state."
            }
            $playRect = [pscustomobject]@{
                X = Convert-HenkaAutomationNumber $playControls.Groups['play_x'].Value
                Y = Convert-HenkaAutomationNumber $playControls.Groups['play_y'].Value
                Width = Convert-HenkaAutomationNumber $playControls.Groups['play_width'].Value
                Height = Convert-HenkaAutomationNumber $playControls.Groups['play_height'].Value
            }
            $playRectVisible = $playRect.Width -gt 0.0 -and $playRect.Height -gt 0.0 -and
                $playRect.X -ge ($detailsRect.X - 0.5) -and
                $playRect.Y -ge ($detailsRect.Y - 0.5) -and
                ($playRect.X + $playRect.Width) -le ($detailsRect.X + $detailsRect.Width + 0.5) -and
                ($playRect.Y + $playRect.Height) -le ($detailsRect.Y + $detailsRect.Height + 0.5)
            if ($playRectVisible) {
                break
            }
        }

        $scrollOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        $detailsForPlayScrollX = $detailsRect.X + ($detailsRect.Width * 0.5)
        $detailsForPlayScrollY = $detailsRect.Y + ($detailsRect.Height * 0.5)
        Send-HenkaAutomationScroll `
            -EventPath $Context.AutomationInputPath `
            -X $detailsForPlayScrollX `
            -Y $detailsForPlayScrollY `
            -WheelDelta -1.0
        if (-not (Wait-FileContainsAfterOffset `
                -Path $Context.StdoutPath `
                -Pattern $detailsScrollPattern `
                -StartingOffset $scrollOffset `
                -TimeoutMilliseconds 5000)) {
            throw "[HARNESS/OBSERVATION] The product did not report consumption and result of the bounded Details scroll."
        }
        $scrollReport = Get-LastLogRegexMatch `
            -Path $Context.StdoutPath `
            -Pattern $detailsScrollPattern
        if ($null -eq $scrollReport -or $scrollReport.Groups['handled'].Value -ne '1') {
            throw "[PRODUCT/UI] Object Details did not own the scroll input needed to reach Physics or Play."
        }
        $scrollBefore = Convert-HenkaAutomationNumber $scrollReport.Groups['before'].Value
        $scrollAfter = Convert-HenkaAutomationNumber $scrollReport.Groups['after'].Value
        if ($scrollAfter -le $scrollBefore) {
            throw "[PRODUCT/UI] Object Details reached scroll offset $scrollAfter without progress toward the Physics disclosure or Play controls."
        }
        if (-not (Wait-FileContainsAfterOffset `
                -Path $Context.StdoutPath `
                -Pattern $physicsDisclosurePattern `
                -StartingOffset $scrollOffset `
                -TimeoutMilliseconds 3000)) {
            throw "[HARNESS/OBSERVATION] The Details scroll progressed, but the product did not refresh Physics disclosure geometry."
        }
        if (Wait-FileContainsAfterOffset `
                -Path $Context.StdoutPath `
                -Pattern $playControlsPattern `
                -StartingOffset $scrollOffset `
                -TimeoutMilliseconds 250) {
            $playControlsFresh = $true
        }
    }
    if ($null -eq $playControls -or -not $playControlsFresh -or -not $physicsDisclosureOpened) {
        $physicsState = if ($null -eq $physicsDisclosure) { 'unreported' } else { $physicsDisclosure.Fields.expanded }
        throw "[PRODUCT/UI] Bounded product navigation did not expose fresh Play controls for entity $expectedPlayEntity (Physics expanded=$physicsState)."
    }
    $detailsForPlay = Get-DetailsPanelGeometry -Path $Context.StdoutPath
    if ($null -eq $detailsForPlay) {
        throw "[HARNESS/OBSERVATION] Current Object Details geometry was unavailable immediately before starting Play."
    }
    $playControls = Get-GameAuthoringPlayControls -Path $Context.StdoutPath
    if ($null -eq $playControls -or $null -eq $playControls.Fields) {
        throw "[HARNESS/OBSERVATION] Fresh Play control state and geometry were unavailable immediately before interaction."
    }
    if ($playControls.Fields.entity_id -notmatch '^\d+$' -or
        $playControls.Fields.play_state -ne '0') {
        throw "[PRODUCT/STATE] The selected authored object's Play state changed before the packaged interaction."
    }
    $playRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $playControls.Groups['play_x'].Value
        Y = Convert-HenkaAutomationNumber $playControls.Groups['play_y'].Value
        Width = Convert-HenkaAutomationNumber $playControls.Groups['play_width'].Value
        Height = Convert-HenkaAutomationNumber $playControls.Groups['play_height'].Value
    }
    $detailsRect = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $detailsForPlay.Groups['x'].Value
        Y = Convert-HenkaAutomationNumber $detailsForPlay.Groups['y'].Value
        Width = Convert-HenkaAutomationNumber $detailsForPlay.Groups['width'].Value
        Height = Convert-HenkaAutomationNumber $detailsForPlay.Groups['height'].Value
    }
    if ($playRect.Width -le 0.0 -or $playRect.Height -le 0.0 -or
        $playRect.X -lt ($detailsRect.X - 0.5) -or
        $playRect.Y -lt ($detailsRect.Y - 0.5) -or
        ($playRect.X + $playRect.Width) -gt ($detailsRect.X + $detailsRect.Width + 0.5) -or
        ($playRect.Y + $playRect.Height) -gt ($detailsRect.Y + $detailsRect.Height + 0.5)) {
        throw "[PRODUCT/UI] The selected object's Play hit target was not wholly inside visible Object Details."
    }
    $playStartOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaObservedAutomationClick `
        -EventPath $Context.AutomationInputPath `
        -StdoutPath $Context.StdoutPath `
        -X ($playRect.X + ($playRect.Width * 0.5)) `
        -Y ($playRect.Y + ($playRect.Height * 0.5)) `
        -Purpose 'Game Authoring Start Play' | Out-Null
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern 'HENKA_AUTOMATION_DIAGNOSTIC game_authoring_play_controls [^\r\n]*\.' `
            -StartingOffset $playStartOffset `
            -TimeoutMilliseconds 10000)) {
        throw "[HARNESS/OBSERVATION] The real Play click was consumed, but no post-action Play-state report was emitted; control activation and product reporting cannot be distinguished."
    }
    $runningPlayControls = Get-GameAuthoringPlayControls -Path $Context.StdoutPath
    if ($null -eq $runningPlayControls -or $null -eq $runningPlayControls.Fields) {
        throw "[HARNESS/OBSERVATION] The post-action Play report arrived but could not be parsed into structured state."
    }
    if ($runningPlayControls.Fields.entity_id -ne $playControls.Fields.entity_id -or
        $runningPlayControls.Fields.play_state -ne '1') {
        throw "[PRODUCT/STATE] The real Play control did not start the same selected authored entity."
    }
    Write-Output "[pass] Started Play for selected entity $($runningPlayControls.Fields.entity_id) through the real Object Details button."

    $scriptPlayStatePattern = 'HENKA_AUTOMATION_DIAGNOSTIC script_editor_play_state [^\r\n]*\.'
    $scriptPlayStateOffset = $playStartOffset
    $scriptPlayState = $null
    for ($scriptScrollAttempt = 0;
         $scriptScrollAttempt -lt 12 -and $null -eq $scriptPlayState;
         ++$scriptScrollAttempt) {
        if (Wait-FileContainsAfterOffset `
                -Path $Context.StdoutPath `
                -Pattern $scriptPlayStatePattern `
                -StartingOffset $scriptPlayStateOffset `
                -TimeoutMilliseconds 250) {
            $scriptPlayStateLine = Get-LastLogRegexMatch `
                -Path $Context.StdoutPath `
                -Pattern $scriptPlayStatePattern
            if ($null -ne $scriptPlayStateLine) {
                $candidateScriptPlayState = ConvertFrom-HenkaScriptEditorPlayStateLine `
                    -Line $scriptPlayStateLine.Value
                if ($null -ne $candidateScriptPlayState -and
                    $candidateScriptPlayState.Entity -eq [UInt64]$Context.ScriptEditorEntity -and
                    [string]::Equals(
                        $candidateScriptPlayState.AssetPath,
                        [string]$Context.ScriptEditorAssetPath,
                        [StringComparison]::Ordinal) -and
                    $candidateScriptPlayState.AuthoringPlayLocked -eq 1 -and
                    $candidateScriptPlayState.EditorPlayActive -eq 1 -and
                    $candidateScriptPlayState.Dirty -eq 1) {
                    $scriptPlayState = $candidateScriptPlayState
                    break
                }
            }
        }

        if ($scriptScrollAttempt -ge 11) {
            break
        }
        $detailsForScript = Get-DetailsPanelGeometry -Path $Context.StdoutPath
        if ($null -eq $detailsForScript) {
            throw '[HARNESS/GEOMETRY] Current Object Details geometry was unavailable while returning to the Script Editor during Play.'
        }
        $scriptDetailsRect = [pscustomobject]@{
            X = Convert-HenkaAutomationNumber $detailsForScript.Groups['x'].Value
            Y = Convert-HenkaAutomationNumber $detailsForScript.Groups['y'].Value
            Width = Convert-HenkaAutomationNumber $detailsForScript.Groups['width'].Value
            Height = Convert-HenkaAutomationNumber $detailsForScript.Groups['height'].Value
        }
        if ($scriptDetailsRect.Width -le 0.0 -or $scriptDetailsRect.Height -le 0.0) {
            throw '[HARNESS/GEOMETRY] Object Details had no usable viewport while returning to the Script Editor during Play.'
        }
        $scriptScrollOffset = Get-FileLengthSafe -Path $Context.StdoutPath
        Send-HenkaAutomationScroll `
            -EventPath $Context.AutomationInputPath `
            -X ($scriptDetailsRect.X + ($scriptDetailsRect.Width * 0.5)) `
            -Y ($scriptDetailsRect.Y + ($scriptDetailsRect.Height * 0.45)) `
            -WheelDelta 1.0
        if (-not (Wait-FileContainsAfterOffset `
                -Path $Context.StdoutPath `
                -Pattern $detailsScrollPattern `
                -StartingOffset $scriptScrollOffset `
                -TimeoutMilliseconds 5000)) {
            throw '[HARNESS/INPUT] Object Details did not report consumption of the bounded upward scroll toward Script Editor.'
        }
        $scriptScroll = Get-LastLogRegexMatch `
            -Path $Context.StdoutPath `
            -Pattern $detailsScrollPattern
        if ($null -eq $scriptScroll -or $scriptScroll.Groups['handled'].Value -ne '1') {
            throw '[PRODUCT/SCROLL] Object Details did not own the upward scroll used to return to Script Editor.'
        }
        $scriptScrollBefore = Convert-HenkaAutomationNumber $scriptScroll.Groups['before'].Value
        $scriptScrollAfter = Convert-HenkaAutomationNumber $scriptScroll.Groups['after'].Value
        if ($scriptScrollAfter -ge ($scriptScrollBefore - 0.01)) {
            throw '[PRODUCT/REACHABILITY] Object Details consumed upward scrolling without moving toward Script Editor.'
        }
        $scriptPlayStateOffset = $scriptScrollOffset
    }
    if ($null -eq $scriptPlayState) {
        throw '[PRODUCT/SCRIPT_EDITOR] Packaged Play did not expose the same dirty Script Editor with both authoritative Play locks active after bounded product scrolling.'
    }
    Write-Output '[pass] The real Script Editor remained visible and dirty during Play; both Game Authoring and Script Editor reported their active locks for the same asset.'

    $playCancelRequestOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    if (-not $Context.Process.CloseMainWindow()) {
        throw 'The Play-active close request was not delivered to the owned packaged editor process.'
    }
    $playClosePendingPattern = 'HENKA_AUTOMATION_DIAGNOSTIC scene_document_persistence action=close_confirmation_pending name=' +
        [Regex]::Escape($closeDraftName) + ' script_dirty=1 transform_dirty=0\.'
    # HENKA_ERROR_INVALID_STATE while Play owns the scene snapshot: scene dirty state is unknown until Save stops Play.
    $playCloseDirtyPattern = 'HENKA_AUTOMATION_DIAGNOSTIC scene_transition_prompt_pending action=close dirty=1 scene_dirty=0 script_dirty=1 transform_dirty=0 scene_dirty_query_result=9 terrain_dirty_query_result=0 terrain_dirty_regions=0 target_path=' +
        [Regex]::Escape($openRelativePath) + '\.'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $playClosePendingPattern -StartingOffset $playCancelRequestOffset -TimeoutMilliseconds 10000) -or
        -not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $playCloseDirtyPattern -StartingOffset $playCancelRequestOffset -TimeoutMilliseconds 10000)) {
        throw '[PRODUCT/UNSAVED_PROTECTION] Closing during Play did not expose the dirty Script Editor and clean scene state.'
    }
    $playCloseDialog = Get-SceneTransitionDialogControls -Path $Context.StdoutPath -Action 'close'
    if ($null -eq $playCloseDialog -or
        $playCloseDialog.Groups['active_name'].Value -ne $closeDraftName -or
        $playCloseDialog.Groups['active_path'].Value -ne $openRelativePath -or
        $playCloseDialog.Groups['scene_dirty'].Value -ne '0' -or
        $playCloseDialog.Groups['scene_dirty_query_result'].Value -ne '9' -or
        $playCloseDialog.Groups['script_dirty'].Value -ne '1' -or
        $playCloseDialog.Groups['transform_dirty'].Value -ne '0' -or
        $playCloseDialog.Groups['selected_entity'].Value -ne [string]$Context.ScriptEditorEntity) {
        throw '[HARNESS/OBSERVATION] The Play-active close prompt did not retain the canonical scene, selected script entity, and separate dirty authorities.'
    }
    $playCloseCancel = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $playCloseDialog.Groups['cancel_x'].Value
        Y = Convert-HenkaAutomationNumber $playCloseDialog.Groups['cancel_y'].Value
        Width = Convert-HenkaAutomationNumber $playCloseDialog.Groups['cancel_width'].Value
        Height = Convert-HenkaAutomationNumber $playCloseDialog.Groups['cancel_height'].Value
    }
    $playCloseContentWidth = [int]$playCloseDialog.Groups['content_width'].Value
    $playCloseContentHeight = [int]$playCloseDialog.Groups['content_height'].Value
    if ($playCloseCancel.Width -le 0.0 -or $playCloseCancel.Height -le 0.0 -or
        $playCloseCancel.X -lt -0.5 -or $playCloseCancel.Y -lt -0.5 -or
        ($playCloseCancel.X + $playCloseCancel.Width) -gt ($playCloseContentWidth + 0.5) -or
        ($playCloseCancel.Y + $playCloseCancel.Height) -gt ($playCloseContentHeight + 0.5)) {
        throw '[PRODUCT/GEOMETRY] The Play-active close Cancel hit target escaped the visible application content.'
    }
    $playClosePromptScreenshot = Join-Path $Context.RuntimeDirectory 'close-play-save-cancel-prompt.png'
    $null = Save-HenkaProductFramebufferScreenshot `
        -Process $Context.Process `
        -StdoutPath $Context.StdoutPath `
        -CaptureDirectory $Context.FrameCaptureDirectory `
        -RequestFile $Context.FrameCaptureRequestPath `
        -Description 'Packaged Play-active close prompt with dirty Script Editor source' `
        -DestinationPath $playClosePromptScreenshot
    $playCancelDecisionOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaObservedAutomationClick `
        -EventPath $Context.AutomationInputPath `
        -StdoutPath $Context.StdoutPath `
        -X ($playCloseCancel.X + ($playCloseCancel.Width * 0.5)) `
        -Y ($playCloseCancel.Y + ($playCloseCancel.Height * 0.5)) `
        -Purpose 'Cancel close while Play and the dirty Script Editor draft remain active' | Out-Null
    $playCancelledDecision = Get-HenkaSceneTransitionDecisionAfterOffset `
        -Path $Context.StdoutPath `
        -Action 'close' `
        -Choice 'cancel' `
        -StartingOffset $playCancelDecisionOffset `
        -TimeoutMilliseconds 10000
    if ($null -eq $playCancelledDecision -or
        $playCancelledDecision.SceneRetained -ne '1' -or
        $playCancelledDecision.SceneDirty -ne '0' -or
        $playCancelledDecision.ScriptDirty -ne '1' -or
        $playCancelledDecision.TransformDirty -ne '0' -or
        $playCancelledDecision.ActiveName -ne $closeDraftName -or
        $playCancelledDecision.ActivePath -ne $openRelativePath -or
        $playCancelledDecision.SelectedEntity -ne [string]$Context.ScriptEditorEntity -or
        $playCancelledDecision.ScriptEntity -ne [string]$Context.ScriptEditorEntity -or
        $playCancelledDecision.AuthoringPlayLocked -ne '1' -or
        $playCancelledDecision.EditorPlayActive -ne '1' -or
        -not [string]::Equals(
            $playCancelledDecision.ScriptAssetPath,
            [string]$Context.ScriptEditorAssetPath,
            [StringComparison]::Ordinal)) {
        throw '[PRODUCT/RECOVERY] Cancel during Play did not preserve the same scene, selection, and dirty Script Editor draft.'
    }
    $Context.Process.Refresh()
    if ($Context.Process.HasExited) {
        throw '[PRODUCT/RECOVERY] Cancel during Play exited the packaged editor.'
    }
    if (-not [string]::Equals(
            [IO.File]::ReadAllText([string]$Context.ScriptEditorAssetFile),
            [string]$Context.ScriptEditorSavedSource,
            [StringComparison]::Ordinal)) {
        throw '[PRODUCT/RECOVERY] Cancel during Play changed the saved source file instead of retaining only the unsaved editor draft.'
    }
    Write-Output "[pass] Packaged Cancel during Play retained the dirty script and both active Play locks. Prompt capture: $playClosePromptScreenshot"

    $saveCloseOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    if (-not $Context.Process.CloseMainWindow()) {
        throw 'The post-Cancel normal window-close request was not delivered.'
    }
    $saveClosePendingPattern = 'HENKA_AUTOMATION_DIAGNOSTIC scene_document_persistence action=close_confirmation_pending name=' +
        [Regex]::Escape($closeDraftName) + ' script_dirty=1 transform_dirty=0\.'
    # The second Play-active close remains unknown for the same production-state reason; Save resolves it after stopping Play.
    $saveCloseDirtyPattern = 'HENKA_AUTOMATION_DIAGNOSTIC scene_transition_prompt_pending action=close dirty=1 scene_dirty=0 script_dirty=1 transform_dirty=0 scene_dirty_query_result=9 terrain_dirty_query_result=0 terrain_dirty_regions=0 target_path=' +
        [Regex]::Escape($openRelativePath) + '\.'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $saveClosePendingPattern -StartingOffset $saveCloseOffset -TimeoutMilliseconds 10000) -or
        -not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $saveCloseDirtyPattern -StartingOffset $saveCloseOffset -TimeoutMilliseconds 10000)) {
        throw "The second window-close request did not restore the unsaved-scene prompt."
    }
    $saveCloseDialog = Get-SceneTransitionDialogControls -Path $Context.StdoutPath -Action 'close'
    if ($null -eq $saveCloseDialog -or
        $saveCloseDialog.Groups['scene_dirty'].Value -ne '0' -or
        $saveCloseDialog.Groups['scene_dirty_query_result'].Value -ne '9' -or
        $saveCloseDialog.Groups['script_dirty'].Value -ne '1' -or
        $saveCloseDialog.Groups['transform_dirty'].Value -ne '0') {
        throw "[HARNESS/OBSERVATION] The close prompt did not expose clean scene state plus the current dirty Script Editor state."
    }
    $saveCloseContentWidth = [int]$saveCloseDialog.Groups['content_width'].Value
    $saveCloseContentHeight = [int]$saveCloseDialog.Groups['content_height'].Value
    $closeSave = [pscustomobject]@{
        X = Convert-HenkaAutomationNumber $saveCloseDialog.Groups['save_x'].Value
        Y = Convert-HenkaAutomationNumber $saveCloseDialog.Groups['save_y'].Value
        Width = Convert-HenkaAutomationNumber $saveCloseDialog.Groups['save_width'].Value
        Height = Convert-HenkaAutomationNumber $saveCloseDialog.Groups['save_height'].Value
    }
    if ($closeSave.Width -le 0.0 -or $closeSave.Height -le 0.0 -or
        $closeSave.X -lt -0.5 -or $closeSave.Y -lt -0.5 -or
        ($closeSave.X + $closeSave.Width) -gt ($saveCloseContentWidth + 0.5) -or
        ($closeSave.Y + $closeSave.Height) -gt ($saveCloseContentHeight + 0.5)) {
        throw "The close dialog Save target escaped the visible application content."
    }
    $closeSaveDecisionOffset = Get-FileLengthSafe -Path $Context.StdoutPath
    Send-HenkaObservedAutomationClick `
        -EventPath $Context.AutomationInputPath `
        -StdoutPath $Context.StdoutPath `
        -X ($closeSave.X + ($closeSave.Width * 0.5)) `
        -Y ($closeSave.Y + ($closeSave.Height * 0.5)) `
        -Purpose 'Close Save while Play is active' | Out-Null
    $closePlaySavePattern = 'HENKA_AUTOMATION_DIAGNOSTIC scene_close_play_save [^\r\n]*\.'
    if (-not (Wait-FileContainsAfterOffset `
            -Path $Context.StdoutPath `
            -Pattern $closePlaySavePattern `
            -StartingOffset $closeSaveDecisionOffset `
            -TimeoutMilliseconds 10000)) {
        throw "[HARNESS/OBSERVATION] The consumed Close Save click produced no Play-lock report, so the save/stop result cannot be classified."
    }
    $closePlaySaveLine = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $closePlaySavePattern
    if ($null -eq $closePlaySaveLine) {
        throw "[HARNESS/OBSERVATION] The Close Save state report disappeared after its readiness check."
    }
    $closePlaySave = ConvertFrom-HenkaClosePlaySaveLine -Line $closePlaySaveLine.Value
    if ($null -eq $closePlaySave) {
        throw "[HARNESS/OBSERVATION] The emitted Close Save Play-lock report could not be parsed into structured state."
    }
    if ([int]$closePlaySave.result -ne 0 -or
        [int]$closePlaySave.play_stop_result -ne 0 -or
        [int]$closePlaySave.scene_dirty_query_result -ne 0 -or
        [int]$closePlaySave.scene_dirty_state -ne 1 -or
        $closePlaySave.play_locked_before -ne '1' -or
        $closePlaySave.play_locked_after -ne '0' -or
        $closePlaySave.editor_play_active_before -ne '1' -or
        $closePlaySave.editor_play_active_after -ne '0') {
        throw "[PRODUCT/STATE] Close Save did not stop and synchronize both Play locks before saving a clean scene (result=$($closePlaySave.result), stop=$($closePlaySave.play_stop_result), scene-query=$($closePlaySave.scene_dirty_query_result)/$($closePlaySave.scene_dirty_state), authoring=$($closePlaySave.play_locked_before)->$($closePlaySave.play_locked_after), script-editor=$($closePlaySave.editor_play_active_before)->$($closePlaySave.editor_play_active_after))."
    }
    $closeScriptSavePattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_transition_script_save action=close result=-?\d+ dirty_before=1 dirty_after=[01] path_available=1\.$'
    if (-not (Wait-FileContainsAfterOffset -Path $Context.StdoutPath -Pattern $closeScriptSavePattern -StartingOffset $closeSaveDecisionOffset -TimeoutMilliseconds 15000)) {
        throw '[HARNESS/OBSERVATION] Close Save emitted no script-save outcome for the dirty Script Editor.'
    }
    $closeScriptSaveLine = Get-LastLogRegexMatch -Path $Context.StdoutPath -Pattern $closeScriptSavePattern
    $closeScriptSave = if ($null -eq $closeScriptSaveLine) { $null } else { ConvertFrom-HenkaSceneTransitionScriptSaveLine -Line $closeScriptSaveLine.Value }
    if ($null -eq $closeScriptSave -or
        $closeScriptSave.Action -ne 'close' -or
        $closeScriptSave.Result -ne '0' -or
        $closeScriptSave.DirtyBefore -ne '1' -or
        $closeScriptSave.DirtyAfter -ne '0' -or
        $closeScriptSave.PathAvailable -ne '1') {
        $failedScriptSaveLine = if ($null -eq $closeScriptSaveLine) { 'missing' } else { $closeScriptSaveLine.Value }
        throw "[PRODUCT/PERSISTENCE] Close Save failed to persist the dirty script before exit (line=$failedScriptSaveLine)."
    }
    $terrainSave = Get-HenkaSceneTransitionTerrainSaveAfterOffset -Path $Context.StdoutPath -StartingOffset $closeSaveDecisionOffset -TimeoutMilliseconds 15000
    if ($null -eq $terrainSave) {
        throw "[HARNESS/OBSERVATION] Close Save emitted no parseable Terrain persistence report."
    }
    if ($terrainSave.Result -ne '0' -or
        $terrainSave.DirtyBefore -ne '0' -or
        $terrainSave.Saved -ne '0' -or
        $terrainSave.DirtyAfter -ne '0') {
        throw "[PRODUCT/STATE] Saving before close did not report the expected clean terrain persistence state."
    }
    $closedResult = Get-HenkaSceneTransitionResultAfterOffset -Path $Context.StdoutPath -Action 'close' -StartingOffset $closeSaveDecisionOffset -TimeoutMilliseconds 15000
    if ($null -eq $closedResult) {
        throw "[HARNESS/OBSERVATION] Close Save emitted no parseable completed scene-close report."
    }
    if ($closedResult.Result -ne '0' -or
        $closedResult.ActiveName -ne $closeDraftName -or
        $closedResult.ActivePath -ne $openRelativePath -or
        [int]$closedResult.ObjectCount -ne $loadedCount) {
        throw "[PRODUCT/STATE] Saving before close did not complete the normal editor-close transition."
    }
    $processExitedWithinWindow = $Context.Process.WaitForExit(15000)
    $Context.Process.Refresh()
    $processExitCode = if ($Context.Process.HasExited) {
        [string]$Context.Process.ExitCode
    } else {
        'still-running'
    }
    if (-not $processExitedWithinWindow -or $processExitCode -ne '0') {
        throw "[PRODUCT/LIFECYCLE] Packaged editor shutdown did not complete cleanly after saved close (waited=$processExitedWithinWindow, exit=$processExitCode)."
    }
    if ((Get-FileHash -LiteralPath $Context.SavedScenePath -Algorithm SHA256).Hash -ne $savedSceneHashBeforeClose) {
        throw "Close Save unexpectedly changed the already-saved scene while persisting only the dirty script."
    }
    if (-not [string]::Equals(
            [IO.File]::ReadAllText([string]$Context.ScriptEditorAssetFile),
            [string]$Context.ScriptEditorExpectedSource,
            [StringComparison]::Ordinal)) {
        throw '[PRODUCT/PERSISTENCE] Close Save did not persist the exact dirty Script Editor source before exit.'
    }
    if (-not (Test-Path -LiteralPath $Context.ProjectManifestPath -PathType Leaf) -or
        (Get-Content -LiteralPath $Context.ProjectManifestPath -Raw) -notmatch ('(?m)^startup_scene=' + [Regex]::Escape($startupTargetRelativePath) + '$')) {
        throw "The later Save transition did not persist the pending project startup-scene selection."
    }
    Write-Output "[pass] Packaged Open Scene staged '$startupTargetRelativePath' through the real Set Startup control while preserving the active scene; rejected Open and Close Cancel retained the saved manifest; a later Save transition persisted the startup selection and dirty script after Play stopped. Close prompt screenshot: $closePromptScreenshot"
    Write-Output "[pass] Open Scene visual evidence: $formScreenshot, $catalogScreenshot, $openedScreenshot, $focusScreenshot, $failureScreenshot, $startupScreenshot"
}
