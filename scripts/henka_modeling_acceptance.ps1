# Dot sourced inside the disposable product fixture. All positions must be
# present in the same completed layout and belong to the selected entity.
$panel = Get-LastMatch -Path $stdoutPath -Pattern 'Workspace UI geometry: .*details=(?<x>[-0-9.]+),(?<y>[-0-9.]+),(?<width>[-0-9.]+),(?<height>[-0-9.]+)\.'
$px = [double]$panel.Groups['x'].Value
$py = [double]$panel.Groups['y'].Value
$pw = [double]$panel.Groups['width'].Value
$ph = [double]$panel.Groups['height'].Value
$ownerId = ''
$framePattern = '(?m)^MODEL_FRAME (\d+) (\d+) (\d+) ([01]) (\d+) (\d+) (\d+) ([a-f0-9]+) ([0-9a-f,]+) ([0-9a-f,]+) ([01]) (none|[a-f0-9]+) (\d+) ([01]) (\d+) (\d+) (\d+) (\d+) (\d+) (\d+) ([a-f0-9]+)\r?$'

# Read only the most recent complete layouts. Grow the window if even one
# submitted frame spans the initial read buffer. Never truncate the evidence log.
function Read-ModelTail([long]$From = -1) {
    $stream = [IO.File]::Open($stdoutPath,'Open','Read','ReadWrite')
    try {
        $end = $stream.Length
        $window = [long]65536
        do {
            $begin = if ($From -ge 0) { $From } else { [Math]::Max([long]0,$end-$window) }
            $stream.Position = $begin
            $reader = [IO.StreamReader]::new($stream,[Text.Encoding]::UTF8,$false,4096,$true)
            try { $data = $reader.ReadToEnd() } finally { $reader.Dispose() }
            $window *= 2
        } while ($From -lt 0 -and $begin -gt 0 -and [regex]::Matches($data,'MODEL_FRAME ').Count -lt 3)
        return $data
    } finally { $stream.Dispose() }
}

function Wait-ModelAck([long]$Start,[string]$Pattern,[string]$Id) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        $ack = [regex]::Match((Read-ModelTail $Start),$Pattern)
        if ($ack.Success) { return $ack }
        Start-Sleep -Milliseconds 75
    } while ($timer.Elapsed.TotalSeconds -lt 5)
    $last = Read-ModelFrame
    throw "Missing product acknowledgement for $Id ($Pattern). $($last.Line) Controls $($last.Controls.Keys -join ',')"
}

function Read-ModelFrame([long]$After = -1) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        $log = Read-ModelTail
        $start = $log.LastIndexOf("MODEL_FRAME ",[StringComparison]::Ordinal)
        if ($start -ge 0) {
            $m = [regex]::Match($log.Substring($start),$framePattern)
            if ($m.Success -and [long]$m.Groups[1].Value -gt $After) {
                if ($ownerId -and $m.Groups[2].Value -ne $ownerId) { throw 'Modeling owner changed.' }
                $frameId = $m.Groups[1].Value
                $controls = @{}
                $previous = $log.LastIndexOf('MODEL_FRAME ', $start - 1, [StringComparison]::Ordinal)
                $layout = $log.Substring([Math]::Max(0,$previous))
                foreach ($r in [regex]::Matches($layout,"(?m)^MODEL_RECT $frameId (\w+) ([-.0-9]+) ([-.0-9]+) ([.0-9]+) ([.0-9]+) [01]\r?$")) {
                    $x = [double]$r.Groups[2].Value
                    $y = [double]$r.Groups[3].Value
                    $w = [double]$r.Groups[4].Value
                    $h = [double]$r.Groups[5].Value
                    if ($w -gt 0 -and $h -gt 0 -and $x -ge $px -and $y -ge $py -and
                        $x+$w -le $px+$pw+0.01 -and $y+$h -le $py+$ph+0.01) {
                        $controls[$r.Groups[1].Value] = @{X=($x+$w/2);Y=($y+$h/2);W=$w;H=$h}
                    }
                }
                return @{Frame=[long]$frameId;Owner=$m.Groups[2].Value;Revision=$m.Groups[3].Value
                    Preview=[int]$m.Groups[4].Value;Selected=[int]$m.Groups[5].Value
                    Count=[int]$m.Groups[6].Value;Kind=[int]$m.Groups[7].Value
                    Paint=$m.Groups[8].Value;Source=$m.Groups[9].Value;View=$m.Groups[10].Value
                    Owned=[int]$m.Groups[11].Value;Applied=$m.Groups[12].Value
                    Bones=[int]$m.Groups[13].Value;Bound=[int]$m.Groups[14].Value
                    Slot=[long]$m.Groups[15].Value;Slots=[long]$m.Groups[16].Value;KeyCount=[long]$m.Groups[17].Value
                    Coverage=[int]$m.Groups[18].Value;Layers=[long]$m.Groups[19].Value;Layer=[long]$m.Groups[20].Value
                    World=$m.Groups[21].Value;Controls=$controls;Line=$m.Value}
            }
        }
        Start-Sleep -Milliseconds 75
    } while ($timer.Elapsed.TotalSeconds -lt 10)
    throw "No completed modeling layout after $After."
}

function Find-ModelControl([string]$Id) {
    $state = Read-ModelFrame
    $progress = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC details-scroll .* offset=(?<before>[-0-9.]+)->(?<after>[-0-9.]+) handled=1\b.*$'
    $first = if ($Id -match '^(native_rig_(add|bind)|native_clip_(create|record|delete_key)|uv_numeric_(face|island)|uv_face_|uv_component_split|atlas_canvas|authoring_(undo|redo|select_all_top)|native_modifier_(preview|add|apply|cancel|clear)|sculpt_(pinch|spread|relax|polish|crease|ridge|trim_px|twist_px)|uv_affine)') { -1 } else { 1 }
    foreach ($direction in @($first,(-$first))) {
        $clock = [Diagnostics.Stopwatch]::StartNew()
        do {
            if ($state.Controls.ContainsKey($Id)) { return $state }
            $cursor = (Get-Item -LiteralPath $stdoutPath).Length
            Send-HenkaAutomationScroll -EventPath $automationInputPath -X ($px+$pw/2) -Y ($py+$ph/2) -WheelDelta $direction
            $ack = Wait-ModelAck $cursor $progress $Id
            $state = Read-ModelFrame -After (Read-ModelFrame).Frame
            if ($state.Controls.ContainsKey($Id)) { return $state }
            if ($ack.Groups['before'].Value -eq $ack.Groups['after'].Value) { break }
        } while ($clock.Elapsed.TotalSeconds -lt 45)
    }
    throw "Unreachable control $Id. $($state.Line) Visible $($state.Controls.Keys -join ',')"
}

function Invoke-ModelControl([string]$Id) {
    $state = Find-ModelControl $Id
    $rect = $state.Controls[$Id]
    $clicked = '(?m)^MODEL_RECT (\d+) ' + [regex]::Escape($Id) + ' [^\r\n]+ 1\r?$'
    $cursor = (Get-Item -LiteralPath $stdoutPath).Length
    Send-HenkaAutomationClick -EventPath $automationInputPath -X $rect.X -Y $rect.Y
    $ack = Wait-ModelAck $cursor $clicked $Id
    $updated = Read-ModelFrame -After ([long]$ack.Groups[1].Value)
    Write-Host "$Id $($updated.Line)"
    return $updated
}

function Invoke-ModelGestureInput([string]$Event,[string]$Type,[string]$Button,[string]$Release,[string]$Label) {
    $before = Read-ModelFrame
    $record = [long][IO.File]::ReadAllLines($automationInputPath).Length + 1L
    $cursor = (Get-Item -LiteralPath $stdoutPath).Length
    Send-HenkaAutomationEvent -EventPath $automationInputPath -EventLine $Event -SettleMilliseconds 0
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        $log = Read-ModelTail $cursor
        $ack = Get-HenkaModelInputFrameReceipt -Log $log -Record $record -Type $Type -Button $Button `
            -ReleaseConsumed $Release -AfterFrame $before.Frame -ModelFramePattern $framePattern
        if ($null -ne $ack) {
            # The next submitted layout proves the acknowledged frame completed
            # the synchronous engine/render loop. No later input is queued yet.
            $frameMatch = [regex]::Match($ack.Line,$framePattern)
            if ($ownerId -and $frameMatch.Groups[2].Value -ne $ownerId) { throw 'Gesture acknowledgement changed modeling owner.' }
            $completed = Read-ModelFrame -After $ack.Frame
            $reasons = [regex]::Matches((Read-ModelTail $cursor),'(?m)^MODEL_SCULPT [^\r\n]+') | ForEach-Object { $_.Value }
            Write-Host "$Label input=$record acknowledged=$($ack.Line) completed=$($completed.Line) $($reasons -join '; ')"
            return $completed
        }
        Start-Sleep -Milliseconds 75
    } while ($clock.Elapsed.TotalSeconds -lt 5)
    $observed = Read-ModelFrame
    $reasons = [regex]::Matches($log,'(?m)^MODEL_SCULPT [^\r\n]+') | ForEach-Object { $_.Value }
    throw "No completed $Label receipt for input $record ($Event), after frame $($before.Frame). $($observed.Line) $($reasons -join '; ')"
}

function Save-ModelFrame([string]$Label) {
    $path = Join-Path $runtimeDirectory ("model-" + $Label + ".png")
    Save-ProbeWindowScreenshot -Handle $capturedProcess.Process.MainWindowHandle -Path $path
    Write-Host "Framebuffer $Label SHA256 $((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash)"
}

function Assert-ModelSource($Observed,[string]$Expected) {
    if ($Observed.Preview -or $Observed.Source -ne $Expected -or $Observed.View -ne $Expected) {
        throw "Expected committed $Expected. $($Observed.Line)"
    }
}

function Assert-ModelPreview($Observed,[string]$Expected) {
    if (!$Observed.Preview -or $Observed.Source -ne $Expected -or $Observed.View -eq $Expected) {
        throw "Expected isolated preview over $Expected. $($Observed.Line)"
    }
}

function Assert-ModelNoopPreview($Observed,[string]$Expected) {
    if (!$Observed.Preview -or $Observed.Source -ne $Expected -or $Observed.View -ne $Expected) {
        throw "Expected isolated no-op preview over $Expected. $($Observed.Line)"
    }
}

$original = Read-ModelFrame
$ownerId = $original.Owner
Write-Host "Initial $($original.Line)"
Save-ModelFrame 'initial'
$null = Invoke-ModelControl native_modifier_expand
# A sheared cube has an improving diagonal on one of the two opposite
# XY faces. All operations here go through the visible editor controls.
function Select-ModelModifier([int]$Kind) {
    $visited = @{}
    $observed = Read-ModelFrame
    while ($observed.Kind -ne $Kind) {
        if ($visited.ContainsKey($observed.Kind)) { throw "Modifier $Kind unreachable." }
        $visited[$observed.Kind] = $true
        $observed = Invoke-ModelControl native_modifier_type
    }
}
Select-ModelModifier 2
$null = Invoke-ModelControl native_modifier_add
Select-ModelModifier 6
$setup = Invoke-ModelControl native_modifier_add
if ($setup.Count -ne 2) { throw 'Missing shear or triangulation.' }
$prepared = Invoke-ModelControl native_modifier_preview
Assert-ModelPreview $prepared $original.Source
$skewed = Invoke-ModelControl native_modifier_apply
Assert-ModelSource $skewed $prepared.View
$null = Invoke-ModelControl authoring_priority_mode_face
$regionFaces = Invoke-ModelControl authoring_select_all_top
if ($regionFaces.Selected -ne [int]($skewed.Source.Split(',')[2])) { throw 'Face selection is incomplete.' }
# Verify the editable source and its scene owner independently.
function Wait-ComponentTransform([long]$After, [bool]$Preview, [string]$World) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        $sample = Read-ModelFrame $After
        if ($sample.World -ne $World) { throw "Component command moved the entity. $($sample.Line)" }
        if ([bool]$sample.Preview -eq $Preview) { return $sample }
        $After = $sample.Frame
    } while ($clock.Elapsed.TotalSeconds -lt 10)
    throw "Component preview state did not settle. $($sample.Line)"
}
foreach ($hotkey in @('R','S')) {
    $x0 = Format-HenkaAutomationFloat -Value $initialPickX
    $x1 = Format-HenkaAutomationFloat -Value ($initialPickX + $viewportWidth * 0.08)
    $y0 = Format-HenkaAutomationFloat -Value $initialPickY
    foreach ($finish in @('Escape','Enter')) {
        Send-HenkaAutomationEvent -EventPath $automationInputPath -EventLine "move $x0 $y0"
        $before = Read-ModelFrame
        Assert-ModelSource $before $skewed.Source
        Send-HenkaAutomationKey -EventPath $automationInputPath -KeyName $hotkey
        Send-HenkaAutomationKey -EventPath $automationInputPath -KeyName 'Y'
        Send-HenkaAutomationEvent -EventPath $automationInputPath -EventLine "move $x1 $y0"
        $moving = Wait-ComponentTransform $before.Frame $true $before.World
        Assert-ModelPreview $moving $before.Source
        Save-ModelFrame "component-$hotkey-$finish"
        Send-HenkaAutomationKey -EventPath $automationInputPath -KeyName $finish
        $done = Wait-ComponentTransform $moving.Frame $false $before.World
        if ($finish -eq 'Escape') {
            Assert-ModelSource $done $before.Source
            if ($done.Revision -ne $before.Revision) { throw 'Cancel changed geometry revision.' }
        } else {
            Assert-ModelSource $done $moving.View
            Assert-ModelSource (Invoke-ModelControl authoring_undo) $before.Source
            Assert-ModelSource (Invoke-ModelControl authoring_redo) $moving.View
            Assert-ModelSource (Invoke-ModelControl authoring_undo) $before.Source
        }
    }
}
$regionFaces = Invoke-ModelControl authoring_select_all_top
if ($regionFaces.Selected -ne [int]($skewed.Source.Split(',')[2])) { throw 'Face selection lost after history.' }
Select-ModelModifier 16
$quadPreview = Invoke-ModelControl native_region_preview
Assert-ModelPreview $quadPreview $skewed.Source
$splitCounts = $skewed.Source.Split(',')
$mergedCounts = $quadPreview.View.Split(',')
$recovered = [int]$splitCounts[2] - [int]$mergedCounts[2]
if ($recovered -le 0 -or ([int]$splitCounts[1] - [int]$mergedCounts[1]) -ne $recovered -or
    $splitCounts[0] -ne $mergedCounts[0] -or $splitCounts[4] -ne $mergedCounts[4] -or
    $quadPreview.World -ne $regionFaces.World) {
    throw "Selected quad recovery changed positions, owner transform or unexpected topology. $($quadPreview.Line)"
}
Save-ModelFrame 'region-quads'
$cancelQuads = Invoke-ModelControl native_region_cancel
Assert-ModelSource $cancelQuads $skewed.Source
if ($cancelQuads.Selected -ne $regionFaces.Selected -or $cancelQuads.Revision -ne $regionFaces.Revision) {
    throw 'Cancelling quad recovery changed the selection or source revision.'
}
Select-ModelModifier 15
$localPass = Invoke-ModelControl native_region_preview
Assert-ModelPreview $localPass $skewed.Source
$beforeParts = $skewed.Source.Split(',')
$afterParts = $localPass.View.Split(',')
for ($field=0; $field -lt 5; ++$field) {
    if ($beforeParts[$field] -ne $afterParts[$field]) { throw 'Region changed counts or positions.' }
}
if ($beforeParts[5] -eq $afterParts[5]) { throw 'No diagonal replacement observed.' }
Save-ModelFrame 'region-preview'
Assert-ModelSource (Invoke-ModelControl native_region_cancel) $skewed.Source
$repeatRegion = Invoke-ModelControl native_region_preview
Assert-ModelPreview $repeatRegion $skewed.Source
if ($repeatRegion.View -ne $localPass.View) { throw 'Region changed after cancellation.' }
Assert-ModelSource (Invoke-ModelControl native_region_apply) $localPass.View
Assert-ModelSource (Invoke-ModelControl authoring_undo) $skewed.Source
Assert-ModelSource (Invoke-ModelControl authoring_redo) $localPass.View
Assert-ModelSource (Invoke-ModelControl authoring_undo) $skewed.Source
Assert-ModelSource (Invoke-ModelControl authoring_undo) $original.Source
Write-Host '[pass] Selected face retopology preview, cancellation, application and history.'

$stack = Invoke-ModelControl native_refine_smooth
if ($stack.Count -ne 2) { throw 'Expected triangulation followed by Loop.' }
$trial = Invoke-ModelControl native_modifier_preview
Assert-ModelPreview $trial $original.Source
if ([int]($trial.View.Split(',')[2]) -ne 4*[int]($original.Source.Split(',')[3])) { throw 'Unexpected triangle count.' }
Save-ModelFrame 'refine'
Assert-ModelSource (Invoke-ModelControl native_modifier_cancel) $original.Source
$again = Invoke-ModelControl native_modifier_preview
Assert-ModelPreview $again $original.Source
if ($again.View -ne $trial.View) { throw 'Refinement was not deterministic.' }
$refined = Invoke-ModelControl native_modifier_apply
Assert-ModelSource $refined $trial.View
Assert-ModelSource (Invoke-ModelControl authoring_undo) $original.Source
Assert-ModelSource (Invoke-ModelControl authoring_redo) $refined.Source
Save-ModelFrame 'redo'
Write-Host '[pass] Refine, cancel, repeat, apply, undo, redo.'

# The type selector cycles the published modifier enum. Verify the transition
# itself instead of assuming an arbitrary number of clicks was accepted.
$seen = @{}
$current = Read-ModelFrame
while ($current.Kind -ne 13) {
    if ($seen.ContainsKey($current.Kind)) { throw 'Relax was not reachable.' }
    $seen[$current.Kind] = $true
    $current = Invoke-ModelControl native_modifier_type
}
$null = Invoke-ModelControl native_modifier_add
$relax = Invoke-ModelControl native_modifier_preview
Assert-ModelPreview $relax $refined.Source
if ($relax.View.Split(',')[5] -ne $refined.Source.Split(',')[5]) { throw 'Relax changed topology or UVs.' }
Save-ModelFrame 'modifier-relax'
Assert-ModelSource (Invoke-ModelControl native_modifier_cancel) $refined.Source
$null = Invoke-ModelControl native_modifier_clear
# The safe default is the current tessellated triangle count with zero
# displacement budgets, so a user must explicitly request reduction.
$simplify = Invoke-ModelControl native_simplify_choose
if ($simplify.Kind -ne 18) { throw 'Simplify was not reachable from the direct control.' }
$null = Invoke-ModelControl native_modifier_add
$simplifyNoop = Invoke-ModelControl native_modifier_preview
Assert-ModelNoopPreview $simplifyNoop $refined.Source
Assert-ModelSource (Invoke-ModelControl native_modifier_cancel) $refined.Source
$null = Invoke-ModelControl native_modifier_clear
Write-Host '[pass] Native Simplify control and no-reduction default preserve source.'
$null = Invoke-ModelControl native_modifier_expand
$null = Invoke-ModelControl authoring_priority_mode_vertex
$all = Invoke-ModelControl authoring_select_all_top
if ($all.Selected -ne [int]$refined.Source.Split(',')[0]) { throw 'Vertex selection incomplete.' }
$null = Invoke-ModelControl native_sculpt_expand
$null = Invoke-ModelControl native_sculpt_features
foreach ($brush in @('pinch','spread','relax','polish','crease','ridge','twist_px','trim_px')) {
    $trial = Invoke-ModelControl ("sculpt_" + $brush)
    Assert-ModelPreview $trial $refined.Source
    if ($trial.View.Split(',')[5] -ne $refined.Source.Split(',')[5]) { throw "$brush changed surface attributes." }
    Save-ModelFrame ("brush-" + $brush)
    Assert-ModelSource (Invoke-ModelControl native_sculpt_cancel) $refined.Source
}
$null = Invoke-ModelControl sculpt_symmetry_x
$null = Invoke-ModelControl sculpt_input_mode
$armCursor = (Get-Item -LiteralPath $stdoutPath).Length
$null = Invoke-ModelControl sculpt_inflate
$armed = Wait-ModelAck $armCursor '(?m)^MODEL_SCULPT \d+ armed owner=\d+ revision=\d+ brush=sculpt_inflate [^\r\n]+' 'sculpt viewport arm'
Write-Host $armed.Value
if ($armed.Value -notmatch ' symmetry=1 select=1$') { throw "Viewport sculpt did not capture local X symmetry and acquire Select after Scale." }
$sx = Format-HenkaAutomationFloat -Value $initialPickX
$sy = Format-HenkaAutomationFloat -Value $initialPickY
$ex = Format-HenkaAutomationFloat -Value ($initialPickX + $viewportWidth * 0.025)
$null = Invoke-ModelGestureInput "move $sx $sy" move none 0 'sculpt approach'
try {
    $pressed = Invoke-ModelGestureInput "button left down $sx $sy" button-down left 0 'sculpt press'
    Assert-ModelPreview $pressed $refined.Source
    $held = Invoke-ModelGestureInput "move $ex $sy" move none 0 'sculpt held move'
    Assert-ModelPreview $held $refined.Source
    $steady = Read-ModelFrame -After $held.Frame
    Assert-ModelPreview $steady $refined.Source
    if ($steady.View -ne $held.View) { throw 'Stationary pointer repeated a sculpt dab.' }
    Save-ModelFrame 'live-inflate'
} catch {
    Write-Host "Sculpt gesture failed before release: $_"
    throw
} finally {
    $surface = Invoke-ModelGestureInput "button left up $ex $sy" button-up left 1 'sculpt release'
}
Assert-ModelPreview $surface $refined.Source
Save-ModelFrame 'viewport-inflate'
Assert-ModelSource (Invoke-ModelControl native_sculpt_cancel) $refined.Source
$null = Invoke-ModelControl sculpt_symmetry_x
$null = Invoke-ModelControl sculpt_input_mode
$stroke = Invoke-ModelControl sculpt_ridge
Assert-ModelPreview $stroke $refined.Source
Assert-ModelSource (Invoke-ModelControl native_sculpt_apply) $stroke.View
$null = Invoke-ModelControl native_sculpt_expand
$null = Invoke-ModelControl authoring_priority_mode_face
Assert-ModelSource (Invoke-ModelControl authoring_undo) $refined.Source
# Undo restores the selection mode of the saved checkpoint, including Vertex.
$null = Invoke-ModelControl authoring_priority_mode_face
Assert-ModelSource (Invoke-ModelControl authoring_redo) $stroke.View
$null = Invoke-ModelControl authoring_priority_mode_face
Write-Host '[pass] Eight selected sculpt brushes, local-X viewport symmetry, cancel, commit and history.'
Send-HenkaAutomationClick -EventPath $automationInputPath -X $initialPickX -Y $initialPickY
$face = Read-ModelFrame -After (Read-ModelFrame).Frame
if ($face.Selected -ne 1) { throw 'Viewport did not pick one refined triangle.' }
$null = Invoke-ModelControl native_uv_atlas_expand
$rotate = Invoke-ModelControl uv_affine_face_rotate
Assert-ModelPreview $rotate $stroke.View
if ($rotate.View.Split(',')[4] -ne $stroke.View.Split(',')[4]) { throw 'UV preview moved vertices.' }
Save-ModelFrame 'uv-rotate'
Assert-ModelSource (Invoke-ModelControl uv_atlas_cancel) $stroke.View
$null = Invoke-ModelControl uv_numeric_toggle
$null = Invoke-ModelControl uv_face_pivot
$null = Invoke-ModelControl uv_face_center
$numeric = Invoke-ModelControl uv_numeric_face
Assert-ModelPreview $numeric $stroke.View
Save-ModelFrame 'uv-numeric'
Assert-ModelSource (Invoke-ModelControl uv_atlas_cancel) $stroke.View
$null = Invoke-ModelControl uv_numeric_toggle
$island = Invoke-ModelControl uv_affine_scale_down
Assert-ModelPreview $island $stroke.View
Save-ModelFrame 'uv-island'
Assert-ModelSource (Invoke-ModelControl uv_atlas_cancel) $stroke.View
# Use the product export to locate an interior triangle, a corner and an edge.
# All three targets are recomputed in the currently visible canvas rectangle.
$null = Invoke-ModelControl authoring_export_ply
$uvPath = Join-Path $runtimeDirectory ('exports/sandbox3d_{0:x}.ply' -f [long]$ownerId)
$geometry = [IO.File]::ReadAllBytes($uvPath)
$records = [Text.Encoding]::ASCII.GetString($geometry).IndexOf("end_header`n",[StringComparison]::Ordinal)+11
if ($records -le 10) { throw 'Missing UV source header.' }
$records += 12*[int]$stroke.View.Split(',')[0]
$targets = @{}
for ($t=0; $t -lt [int]$stroke.View.Split(',')[2]; $t++) {
    $record = $records+49*$t
    if ([BitConverter]::ToUInt32($geometry,$record) -ne 3 -or [BitConverter]::ToUInt32($geometry,$record+16) -ne 6) {
        throw 'Expected three UV corners on each refined triangle.'
    }
    $u = @()
    $v = @()
    foreach ($k in 0,1,2) {
        $u += [double][BitConverter]::ToSingle($geometry,$record+20+8*$k)
        $v += [double][BitConverter]::ToSingle($geometry,$record+24+8*$k)
    }
    $area = ($u[1]-$u[0])*($v[2]-$v[0])-($u[2]-$u[0])*($v[1]-$v[0])
    if ([Math]::Abs($area) -lt 0.000001) { continue }
    $targets['face'] = @( (($u[0]+$u[1]+$u[2])/3), (($v[0]+$v[1]+$v[2])/3) )
    foreach ($k in 0,1,2) {
        if ($u[$k] -gt 0 -and $u[$k] -lt 1 -and $v[$k] -gt 0 -and $v[$k] -lt 1) {
            $targets['corner'] = @($u[$k],$v[$k])
        }
        $next = ($k+1)%3
        $a = ($u[$k]+$u[$next])/2
        $b = ($v[$k]+$v[$next])/2
        if ($a -gt 0 -and $a -lt 1 -and $b -gt 0 -and $b -lt 1) { $targets['edge'] = @($a,$b) }
    }
}
if ($targets.Count -ne 3) { throw 'No valid UV drag targets.' }
function Invoke-AtlasGesture([string]$Kind,[string]$Label,[bool]$Leave) {
    $canvas = Find-ModelControl atlas_canvas
    $tile = $canvas.Controls['atlas_canvas']
    $startX = $tile.X + ($targets[$Kind][0]-0.5)*$tile.W
    $startY = $tile.Y - ($targets[$Kind][1]-0.5)*$tile.H
    $endX = if ($Leave) { $tile.X+$tile.W/2+3 } else { $startX+$tile.W/24 }
    $endY = $startY+$tile.H/32
    $startText = (Format-HenkaAutomationFloat -Value $startX) + ' ' + (Format-HenkaAutomationFloat -Value $startY)
    $endText = (Format-HenkaAutomationFloat -Value $endX) + ' ' + (Format-HenkaAutomationFloat -Value $endY)
    Send-HenkaAutomationEvent -EventPath $automationInputPath -EventLine "move $startText"
    Send-HenkaAutomationEvent -EventPath $automationInputPath -EventLine "button left down $startText"
    try {
        Send-HenkaAutomationEvent -EventPath $automationInputPath -EventLine "move $endText"
        Assert-ModelSource (Read-ModelFrame -After (Read-ModelFrame).Frame) $stroke.View
        if (!$Leave) { Save-ModelFrame ("guide-" + $Label) }
    } finally {
        Send-HenkaAutomationEvent -EventPath $automationInputPath -EventLine "button left up $endText"
    }
    $outcome = Read-ModelFrame -After (Read-ModelFrame).Frame
    if ($Leave) { Assert-ModelSource $outcome $stroke.View; return }
    Assert-ModelPreview $outcome $stroke.View
    if ($outcome.View.Split(',')[4] -ne $stroke.View.Split(',')[4]) { throw 'UV drag changed positions.' }
    Save-ModelFrame ("preview-" + $Label)
    Assert-ModelSource (Invoke-ModelControl uv_atlas_cancel) $stroke.View
}
Invoke-AtlasGesture face leave $true
Invoke-AtlasGesture face face $false
$null = Invoke-ModelControl uv_drag_scope
Invoke-AtlasGesture face island $false
foreach ($kind in @('corner','edge')) {
    $null = Invoke-ModelControl uv_atlas_component_mode
    Invoke-AtlasGesture $kind ($kind+'-welded') $false
    $null = Invoke-ModelControl uv_component_split
    Invoke-AtlasGesture $kind ($kind+'-split') $false
    $null = Invoke-ModelControl uv_component_split
}
$null = Invoke-ModelControl uv_atlas_component_mode
Write-Host '[pass] Atlas drag guide, isolation, release, cancellation and component modes.'
$cleanPaint = Invoke-ModelControl uv_paint_mode
if ($cleanPaint.Coverage -ne 0) { throw 'Expected a clean projection target.' }
$null = Invoke-ModelControl uv_project
$null = Invoke-ModelGestureInput "move $sx $sy" move none 0 'projection approach'
try {
    $wet = Invoke-ModelGestureInput "button left down $sx $sy" button-down left 0 'projection press'
    if ($wet.Paint -ne $cleanPaint.Paint) { throw 'Projection published before release.' }
} finally {
    $projected = Invoke-ModelGestureInput "button left up $sx $sy" button-up left 1 'projection release'
}
Assert-ModelSource $projected $stroke.View
if ($projected.Coverage -lt 1 -or $projected.Paint -eq $cleanPaint.Paint) {
    throw 'Surface projection did not reach the active paint layer.'
}
Save-ModelFrame 'projected-ink'
if ((Invoke-ModelControl uv_undo).Paint -ne $cleanPaint.Paint) { throw 'Projection undo failed.' }
if ((Invoke-ModelControl uv_redo).Paint -ne $projected.Paint) { throw 'Projection redo failed.' }
if ((Invoke-ModelControl uv_undo).Paint -ne $cleanPaint.Paint) { throw 'Projection cleanup failed.' }
$null = Invoke-ModelControl uv_larger
$diskCanvas = Find-ModelControl atlas_canvas
if ($diskCanvas.Coverage -ne 0) { throw 'Expected a clean paint fixture.' }
$diskRect = $diskCanvas.Controls['atlas_canvas']
Send-HenkaAutomationClick -EventPath $automationInputPath -X $diskRect.X -Y $diskRect.Y
$disk = Read-ModelFrame -After (Read-ModelFrame).Frame
if ($disk.Coverage -ne 5) { throw 'Radius one should paint exactly five texels.' }
if ((Invoke-ModelControl uv_undo).Paint -ne $diskCanvas.Paint) { throw 'Brush footprint undo failed.' }
$null = Invoke-ModelControl uv_radius_reset
$canvas = Find-ModelControl atlas_canvas
$tile = $canvas.Controls['atlas_canvas']
Send-HenkaAutomationUiDrag -EventPath $automationInputPath -StartX ($tile.X-$tile.W/4) -StartY ($tile.Y-$tile.H/4) -EndX ($tile.X+$tile.W/4) -EndY ($tile.Y+$tile.H/4) -EditorScalePercent 100
$painted = Read-ModelFrame -After (Read-ModelFrame).Frame
if ($painted.Paint -eq $canvas.Paint) { throw 'No committed paint.' }
Assert-ModelSource $painted $stroke.View
Save-ModelFrame 'paint'
$null = Invoke-ModelControl uv_fill
$fillCanvas = Find-ModelControl atlas_canvas
$fillRect = $fillCanvas.Controls['atlas_canvas']
Send-HenkaAutomationClick -EventPath $automationInputPath -X ($fillRect.X+$fillRect.W/4) -Y ($fillRect.Y-$fillRect.H/4)
$filled = Read-ModelFrame -After (Read-ModelFrame).Frame
if ($filled.Paint -eq $painted.Paint) { throw 'Region fill did not commit.' }
Assert-ModelSource $filled $stroke.View
Save-ModelFrame 'region-fill'
if ((Invoke-ModelControl uv_undo).Paint -ne $painted.Paint) { throw 'Fill undo failed.' }
if ((Invoke-ModelControl uv_undo).Paint -ne $canvas.Paint) { throw 'Texture undo failed.' }
if ((Invoke-ModelControl uv_redo).Paint -ne $painted.Paint) { throw 'Texture redo failed.' }
if ((Invoke-ModelControl uv_redo).Paint -ne $filled.Paint) { throw 'Fill redo failed.' }
if ((Invoke-ModelControl uv_undo).Paint -ne $painted.Paint) { throw 'Export image mismatch.' }
$null = Invoke-ModelControl uv_fill
if ((Invoke-ModelControl uv_layer_add).Paint -ne $painted.Paint) { throw 'Transparent layer changed the composite.' }
$layerCanvas = Find-ModelControl atlas_canvas
$layerRect = $layerCanvas.Controls['atlas_canvas']
Send-HenkaAutomationClick -EventPath $automationInputPath -X ($layerRect.X+$layerRect.W/4) -Y ($layerRect.Y-$layerRect.H/4)
$overlay = Read-ModelFrame -After (Read-ModelFrame).Frame
if ($overlay.Paint -eq $painted.Paint) { throw 'Layer stroke missing.' }
$emptyLayer = Invoke-ModelControl uv_layer_clear
if ($emptyLayer.Layers -ne 2 -or $emptyLayer.Layer -ne 1 -or $emptyLayer.Paint -ne $painted.Paint) {
    throw 'Clear changed the layer stack or the underlying image.'
}
if ((Invoke-ModelControl uv_undo).Paint -ne $overlay.Paint) { throw 'Clear undo failed.' }
if ((Invoke-ModelControl uv_redo).Paint -ne $painted.Paint) { throw 'Clear redo failed.' }
$null = Invoke-ModelControl uv_palette
$blue = Invoke-ModelControl uv_color_10
if ($blue.Paint -ne $painted.Paint) { throw 'Ink selection edited the image.' }
Save-ModelFrame 'palette'
$null = Invoke-ModelControl uv_palette
$blueCanvas = Find-ModelControl atlas_canvas
$blueRect = $blueCanvas.Controls['atlas_canvas']
Send-HenkaAutomationClick -EventPath $automationInputPath -X ($blueRect.X+$blueRect.W/4) -Y ($blueRect.Y-$blueRect.H/4)
$blueStroke = Read-ModelFrame -After (Read-ModelFrame).Frame
if ($blueStroke.Paint -eq $painted.Paint -or $blueStroke.Paint -eq $overlay.Paint) {
    throw 'The same stroke with a different palette entry must produce a different composite.'
}
if ((Invoke-ModelControl uv_undo).Paint -ne $painted.Paint) { throw 'Blue stroke undo failed.' }
if ((Invoke-ModelControl uv_undo).Paint -ne $overlay.Paint) { throw 'Original overlay did not return.' }
$null = Invoke-ModelControl uv_palette
$null = Invoke-ModelControl uv_color_2
$null = Invoke-ModelControl uv_palette
$copyFrame = Invoke-ModelControl uv_layer_duplicate
if ($copyFrame.Layers -ne 3 -or $copyFrame.Layer -ne 2 -or $copyFrame.Paint -ne $overlay.Paint) { throw 'Duplicate changed the composite.' }
if ((Invoke-ModelControl uv_layer_hide).Paint -ne $overlay.Paint) { throw 'Copy replaced the original.' }
$null = Invoke-ModelControl uv_undo
$null = Invoke-ModelControl uv_undo
$mergeFrame = Invoke-ModelControl uv_layer_merge
if ($mergeFrame.Layers -ne 1 -or $mergeFrame.Layer -ne 0 -or $mergeFrame.Paint -ne $overlay.Paint) { throw 'Merge changed the composite.' }
if ((Invoke-ModelControl uv_undo).Paint -ne $overlay.Paint) { throw 'Merge undo changed the composite.' }
if (!$overlay.Owned) {
    $ownedFrame = Invoke-ModelControl authoring_own_material
    if (!$ownedFrame.Owned) { throw 'Native material ownership failed.' }
}
$appliedFrame = Invoke-ModelControl uv_apply_color
if ($appliedFrame.Applied -ne $overlay.Paint) { throw 'Scene material does not contain the visible overlay.' }
$turned = Invoke-ModelControl uv_paint_right
Assert-ModelSource $turned $overlay.Source
if ($turned.Paint -eq $overlay.Paint -or $turned.Applied -ne $overlay.Paint) {
    throw 'Layer rotation failed or changed the applied material.'
}
$unturned = Invoke-ModelControl uv_paint_left
if ($unturned.Paint -ne $overlay.Paint -or $unturned.Applied -ne $overlay.Paint) {
    throw 'Inverse layer rotation did not recover the original texture.'
}
Save-ModelFrame 'material-overlay'
if ((Invoke-ModelControl uv_layer_hide).Paint -ne $painted.Paint) { throw 'Layer visibility failed.' }
if ((Invoke-ModelControl uv_undo).Paint -ne $overlay.Paint) { throw 'Layer visibility undo failed.' }
if ((Invoke-ModelControl uv_redo).Paint -ne $painted.Paint) { throw 'Layer visibility redo failed.' }
$null = Invoke-ModelControl uv_tga
$null = Invoke-ModelControl native_uv_atlas_expand
Write-Host '[pass] UV rotate preview and cancellation, texture drag and history.'

$files = @{}
foreach ($format in @('source','ply','stl')) {
    $null = Invoke-ModelControl ("authoring_export_" + $format)
    $export = Get-LastMatch -Path $stdoutPath -Pattern ("(?i)Native authoring " + $format + ' export: name=.*? path=(?<path>.+?) result=success source_state=')
    $path = $export.Groups['path'].Value
    if (![IO.Path]::IsPathRooted($path)) { $path = Join-Path $runtimeDirectory $path }
    $root = [IO.Path]::GetFullPath((Join-Path $runtimeDirectory 'exports')) + [IO.Path]::DirectorySeparatorChar
    if (![IO.Path]::GetFullPath($path).StartsWith($root,[StringComparison]::OrdinalIgnoreCase)) { throw 'Export escaped fixture.' }
    $files[$format] = [IO.File]::ReadAllBytes($path)
    if ($files[$format].Length -eq 0) { throw "$format export was empty." }
    Write-Host "Export $format SHA256 $((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash)"
}
$texture = [IO.File]::ReadAllBytes([IO.Path]::ChangeExtension($path,'tga'))
if ($texture.Length -ne 16402 -or $texture[2] -ne 2 -or $texture[16] -ne 32 -or $texture[17] -ne 40) { throw 'Invalid TGA.' }
$opaque = 0
for ($at = 21; $at -lt $texture.Length; $at += 4) {
    if ($texture[$at] -eq 255) { $opaque++ }
}
if ($opaque -lt 30 -or $opaque -gt 36) { throw "Unexpected diagonal coverage $opaque." }
$triangleCount = [int]$stroke.View.Split(',')[3]
$stl = $files['stl']
$ply = $files['ply']
if ($stl.Length -ne (84 + 50*$triangleCount) -or [BitConverter]::ToUInt32($stl,80) -ne $triangleCount) { throw 'Invalid STL size.' }
$header = [Text.Encoding]::ASCII.GetString($ply)
$offset = $header.IndexOf("end_header`n",[StringComparison]::Ordinal) + 11
if ($offset -le 10 -or !$header.StartsWith("ply`nformat binary_little_endian 1.0`n")) { throw 'Invalid PLY header.' }
$vertices = [int]$stroke.View.Split(',')[0]
$edges = [int]$stroke.View.Split(',')[1]
if ($ply.Length -ne ($offset+12*$vertices+49*$triangleCount+10*$edges)) { throw 'Invalid PLY record size.' }
for ($i=0; $i -lt $triangleCount; $i++) {
    $fp = $offset + 12*$vertices + 49*$i
    $fs = 84 + 50*$i
    if ([BitConverter]::ToUInt32($ply,$fp) -ne 3 -or [BitConverter]::ToUInt32($ply,$fp+16) -ne 6) { throw 'Invalid corner count.' }
    $length = 0.0
    for ($j=0; $j -lt 3; $j++) {
        $n = [double][BitConverter]::ToSingle($stl,$fs+4*$j)
        $length += $n*$n
        $index = [BitConverter]::ToUInt32($ply,$fp+4+4*$j)
        if ($index -ge $vertices) { throw 'Invalid vertex index.' }
        for ($k=0; $k -lt 3; $k++) {
            $a = [BitConverter]::ToSingle($ply,$offset+12*$index+4*$k)
            $b = [BitConverter]::ToSingle($stl,$fs+12+12*$j+4*$k)
            if ($a -ne $b -or [float]::IsInfinity($a) -or [float]::IsNaN($a)) { throw 'PLY/STL disagreement.' }
        }
    }
    if ([double]::IsNaN($length) -or [Math]::Abs($length-1.0) -gt 0.0001) { throw 'Invalid STL normal.' }
}
$savedFrame = Invoke-ModelControl authoring_save_project_footer
if ($savedFrame.Applied -ne $overlay.Paint -or $savedFrame.Paint -ne $painted.Paint) {
    throw 'Layer visibility changed the previously applied material.'
}
$null = Invoke-ModelControl native_uv_atlas_expand
$reappliedFrame = Invoke-ModelControl uv_apply_color
if ($reappliedFrame.Applied -ne $painted.Paint) { throw 'Second application did not change the scene texture.' }
$null = Invoke-ModelControl native_uv_atlas_expand
$changed = Invoke-ModelControl authoring_undo
if ($changed.Source -eq $stroke.View) { throw 'No difference before reload.' }
$restored = Invoke-ModelControl authoring_reload_project_footer
Assert-ModelSource $restored $stroke.View
if ($restored.Layers -ne 2 -or $restored.Layer -ne 1 -or $restored.Paint -ne $painted.Paint) { throw 'Texture was not restored.' }
if (!$restored.Owned -or $restored.Applied -ne $overlay.Paint) { throw 'Saved material overlay was not restored independently.' }
Save-ModelFrame 'reload'
Write-Host '[pass] HAMS export, PLY and STL parity, modeling project reload.'
$null = Invoke-ModelControl native_rig_expand
$rootFrame = Invoke-ModelControl native_rig_add
if ($rootFrame.Bones -ne 1) { throw 'Expected one authored root.' }
$boundFrame = Invoke-ModelControl native_rig_bind
if (!$boundFrame.Bound) { throw 'Skin binding is stale after auto bind.' }
$null = Invoke-ModelControl native_rig_expand
$null = Invoke-ModelControl native_clip_expand
$null = Invoke-ModelControl native_clip_create
$keyFrame = Invoke-ModelControl native_clip_record
if (!$keyFrame.Slots -or $keyFrame.KeyCount -ne 1) { throw 'Expected one recorded key.' }
$null = Invoke-ModelControl authoring_save_project_footer
$deletedFrame = Invoke-ModelControl native_clip_delete_key
if ($deletedFrame.KeyCount -ne 0) { throw 'Recorded key survived deletion.' }
$rigFrame = Invoke-ModelControl authoring_reload_project_footer
Assert-ModelSource $rigFrame $restored.Source
if ($rigFrame.Bones -ne 1 -or !$rigFrame.Bound -or $rigFrame.Slot -ne $keyFrame.Slot -or
    $rigFrame.Slots -ne $keyFrame.Slots -or $rigFrame.KeyCount -ne 1 -or
    $rigFrame.Paint -ne $restored.Paint -or !$rigFrame.Owned -or $rigFrame.Applied -ne $restored.Applied) {
    throw 'Project reload lost rig, clip, skin binding or material state.'
}
Save-ModelFrame 'rig-reload'
Write-Host '[pass] Bound rig and recorded clip restored with painted material.'
