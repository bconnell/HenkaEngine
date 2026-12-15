Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_ui_automation_helpers.ps1")

if (-not (Get-Command -Name Get-HenkaFreshVisibleControlMatch -ErrorAction SilentlyContinue)) {
    throw "The UI automation helpers do not expose a freshness-aware visible-control selector."
}

$controlPattern = 'Native authoring face material region controls: name=Test face=(?<face>\d+) region=(?<region>\d+) increase_x=(?<x>[-0-9.]+) decrease_x=(?<decrease>[-0-9.]+) y=(?<y>[-0-9.]+) width=58.0 height=24.0\.'
$historyPattern = 'Native authoring face material history controls: name=Test entity=(?<entity>\d+) visible=(?<visible>[01]) undo_x=(?<x>[-0-9.]+) redo_x=(?<redo>[-0-9.]+) y=(?<y>[-0-9.]+) row_x=(?<rowx>[-0-9.]+) row_width=(?<rowwidth>[-0-9.]+) width=140.0 height=24\.0\.'
$panel = @{
    PanelX = 1000.0
    PanelY = 80.0
    PanelWidth = 280.0
    PanelHeight = 420.0
}

function Assert-ControlMatch {
    param(
        [Parameter(Mandatory = $true)][AllowEmptyString()][string]$LogText,
        [Parameter(Mandatory = $true)][bool]$ExpectedMatch,
        [Parameter(Mandatory = $true)][string]$Reason
    )

    $match = Get-HenkaFreshVisibleControlMatch `
        -LogText $LogText `
        -Pattern $controlPattern `
        -PanelX $panel.PanelX -PanelY $panel.PanelY `
        -PanelWidth $panel.PanelWidth -PanelHeight $panel.PanelHeight
    if (($null -ne $match) -ne $ExpectedMatch) {
        throw $Reason
    }
    return $match
}

$control = 'Native authoring face material region controls: name=Test face=394 region=0 increase_x=1145.0 decrease_x=1207.0 y=100.0 width=58.0 height=24.0.'
$scrollMoved = 'HENKA_AUTOMATION_DIAGNOSTIC details-scroll frame=12 point=(1048.0,228.9) content=3054.0 viewport=339.9 delta=48.0 offset=1248.0->1296.0 handled=1 authored=1 document=3'
$scrollAtBoundary = 'HENKA_AUTOMATION_DIAGNOSTIC details-scroll frame=13 point=(1048.0,228.9) content=3054.0 viewport=339.9 delta=48.0 offset=1296.0->1296.0 handled=1 authored=1 document=3'

$null = Assert-ControlMatch -LogText "$control`n$scrollMoved" -ExpectedMatch $false `
    -Reason "A control position logged before a later content scroll was accepted as current."
$null = Assert-ControlMatch -LogText "$control`n$scrollMoved`n$scrollAtBoundary" -ExpectedMatch $false `
    -Reason "A no-op boundary scroll incorrectly revived geometry made stale by an earlier content scroll."
$fresh = Assert-ControlMatch -LogText "$scrollMoved`n$control" -ExpectedMatch $true `
    -Reason "Freshly reported control geometry after the content scroll was rejected."
if ([int]$fresh.Groups['face'].Value -ne 394 -or [int]$fresh.Groups['region'].Value -ne 0) {
    throw "The fresh control selector returned a different face/region identity."
}
$freshAtBoundary = Assert-ControlMatch -LogText "$scrollMoved`n$control`n$scrollAtBoundary" -ExpectedMatch $true `
    -Reason "A no-op scroll at the boundary invalidated unchanged, current control geometry."
$historyVisible = 'Native authoring face material history controls: name=Test entity=17 visible=1 undo_x=1080.0 redo_x=1228.0 y=120.0 row_x=1010.0 row_width=400.0 width=140.0 height=24.0.'
$historyHidden = $historyVisible -replace 'visible=1', 'visible=0'
$visibleHistoryMatch = Get-HenkaFreshVisibleControlMatch -LogText $historyVisible -Pattern $historyPattern -PanelX $panel.PanelX -PanelY $panel.PanelY -PanelWidth $panel.PanelWidth -PanelHeight $panel.PanelHeight
if ($null -eq $visibleHistoryMatch -or $visibleHistoryMatch.Groups['visible'].Value -ne '1') {
    throw "Current visible history-control geometry was rejected."
}
$staleHistoryMatch = Get-HenkaFreshVisibleControlMatch -LogText ($historyVisible + [Environment]::NewLine + $historyHidden) -Pattern $historyPattern -PanelX $panel.PanelX -PanelY $panel.PanelY -PanelWidth $panel.PanelWidth -PanelHeight $panel.PanelHeight
if ($null -ne $staleHistoryMatch) {
    throw "A prior visible history rectangle survived a newer product report that the control is hidden."
}

$outsidePanelControl = $control -replace 'increase_x=1145\.0', 'increase_x=1300.0'
$null = Assert-ControlMatch -LogText $outsidePanelControl -ExpectedMatch $false `
    -Reason "A control centered outside the visible panel was accepted."

$topologyPattern = 'Native authoring Edge selection control: name=Test x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=88.0 height=24.0\.'
$edgeBefore = 'Native authoring Edge selection control: name=Test x=1100.0 y=100.0 width=88.0 height=24.0.'
$edgeAfter = 'Native authoring Edge selection control: name=Test x=1100.0 y=148.0 width=88.0 height=24.0.'
$edgeClipped = 'Native authoring Edge selection control: name=Test x=1250.0 y=490.0 width=88.0 height=24.0.'
$topologyArgs = @{
    Pattern = $topologyPattern
    PanelX = $panel.PanelX
    PanelY = $panel.PanelY
    PanelWidth = $panel.PanelWidth
    PanelHeight = $panel.PanelHeight
    ControlWidth = 88.0
    ControlHeight = 24.0
}
if ($null -ne (Get-HenkaFreshVisibleControlMatch @topologyArgs -LogText "$edgeBefore`n$scrollMoved")) {
    throw "An Edge mode coordinate from before Smooth Vertices scrolling was accepted."
}
$edgeMatch = Get-HenkaFreshVisibleControlMatch @topologyArgs -LogText "$edgeBefore`n$scrollMoved`n$edgeAfter"
if ($null -eq $edgeMatch -or $edgeMatch.Groups['y'].Value -ne '148.0') {
    throw "The current Edge mode geometry was not recovered after scrolling."
}
if ($null -ne (Get-HenkaFreshVisibleControlMatch @topologyArgs -LogText $edgeClipped)) {
    throw "A partially clipped topology mode rectangle was accepted."
}
Write-Output "[pass] UI control telemetry rejects stale geometry after real scrolling, preserves current geometry at a no-op boundary, rejects hidden-state geometry and enforces visible panel bounds."
Write-Output "[pass] Topology mode navigation rejects pre-scroll coordinates and clipped rectangles and accepts current geometry."

# Smooth Apply can reset scroll during a layout pass without a wheel event.
# A completed hidden report must invalidate the old visible row even if its
# old rectangle still lies inside the panel.
$layoutPattern = 'Native authoring topology layout: name=Test frame=(?<frame>\d+) visible=(?<visible>[01]) x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=280.0 height=24.0\.'
$layoutArgs = @{
    Pattern = $layoutPattern
    PanelX = 1000.0
    PanelY = 80.0
    PanelWidth = 320.0
    PanelHeight = 420.0
    ControlWidth = 280.0
    ControlHeight = 24.0
}
$layoutBefore = 'Native authoring topology layout: name=Test frame=21 visible=1 x=1010.0 y=148.0 width=280.0 height=24.0.'
$layoutInvalid = 'Native authoring topology layout: name=Test frame=22 visible=0 x=0.0 y=0.0 width=280.0 height=24.0.'
$layoutAfter = 'Native authoring topology layout: name=Test frame=23 visible=1 x=1010.0 y=100.0 width=280.0 height=24.0.'
$apply = 'Native authoring smooth apply: name=Test result=success.'
if ($null -ne (Get-HenkaFreshVisibleControlMatch @layoutArgs -LogText "$layoutBefore`n$apply`n$layoutInvalid")) {
    throw "A completed hidden topology layout did not invalidate pre-commit geometry."
}
$reflowed = Get-HenkaFreshVisibleControlMatch @layoutArgs -LogText "$layoutBefore`n$apply`n$layoutInvalid`n$layoutAfter"
if ($null -eq $reflowed -or $reflowed.Groups['frame'].Value -ne '23' -or
    $reflowed.Groups['y'].Value -ne '100.0') {
    throw "A completed post-commit layout did not provide the current topology row."
}
$clippedLayout = $layoutAfter -replace 'x=1010.0', 'x=1050.0'
if ($null -ne (Get-HenkaFreshVisibleControlMatch @layoutArgs -LogText $clippedLayout)) {
    throw "A topology row with a clipped Face button was accepted."
}
Write-Output "[pass] Completed layout reports reject pre-commit topology coordinates and clipped rows after programmatic reflow."

# Ownership uses completed layout, including explicit hidden state after
# an edit reflows the Details panel, and verifies the full button rectangle.
$ownershipArgs = @{
    Pattern = Get-HenkaMaterialOwnershipLayoutPattern -ObjectName 'Test.1'
    PanelX = 1000.0
    PanelY = 80.0
    PanelWidth = 320.0
    PanelHeight = 420.0
    ControlWidth = 100.0
    ControlHeight = 24.0
}
$ownBefore = 'Native authoring material ownership layout: name=Test.1 entity=17 frame=25 visible=1 x=1150.0 y=148.0 width=100.0 height=24.0.'
$ownHidden = 'Native authoring material ownership layout: name=Test.1 entity=17 frame=26 visible=0 x=0.0 y=0.0 width=100.0 height=24.0.'
$ownAfter = 'Native authoring material ownership layout: name=Test.1 entity=17 frame=27 visible=1 x=1150.0 y=100.0 width=100.0 height=24.0.'
if ($null -ne (Get-HenkaFreshVisibleControlMatch @ownershipArgs -LogText "$ownBefore`n$ownHidden")) {
    throw "A hidden post-edit ownership layout revived stale Own Material geometry."
}
if ($null -ne (Get-HenkaFreshVisibleControlMatch @ownershipArgs -LogText "$ownBefore`n$scrollMoved")) {
    throw "Own Material geometry was accepted after a later consumed scroll."
}
$ownership = Get-HenkaFreshVisibleControlMatch @ownershipArgs -LogText "$ownBefore`n$ownHidden`n$ownAfter"
if ($null -eq $ownership -or $ownership.Groups['entity'].Value -ne '17' -or
    $ownership.Groups['frame'].Value -ne '27' -or $ownership.Groups['y'].Value -ne '100.0') {
    throw "The current completed ownership layout was not recovered for the intended entity."
}
$ownClipped = $ownAfter -replace 'x=1150.0', 'x=1250.0'
if ($null -ne (Get-HenkaFreshVisibleControlMatch @ownershipArgs -LogText $ownClipped)) {
    throw "A partially clipped Own Material control was accepted."
}
$otherName = $ownAfter -replace 'Test\.1', 'TestX1'
if ($null -ne (Get-HenkaFreshVisibleControlMatch @ownershipArgs -LogText $otherName)) {
    throw "A different object was accepted by the ownership layout pattern."
}
Write-Output "[pass] Completed material ownership layout rejects hidden, stale, clipped and wrong-object geometry."
