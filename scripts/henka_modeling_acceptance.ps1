# Dot sourced inside the disposable product fixture. All positions must be
# present in the same completed layout and belong to the selected entity.
$panel = Get-LastMatch -Path $stdoutPath -Pattern 'Workspace UI geometry: .*details=(?<x>[-0-9.]+),(?<y>[-0-9.]+),(?<width>[-0-9.]+),(?<height>[-0-9.]+)\.'
$px = [double]$panel.Groups['x'].Value
$py = [double]$panel.Groups['y'].Value
$pw = [double]$panel.Groups['width'].Value
$ph = [double]$panel.Groups['height'].Value
$ownerId = ''
$framePattern = '(?m)^MODEL_FRAME (\d+) (\d+) (\d+) ([01]) (\d+) (\d+) (\d+) ([a-f0-9]+) ([0-9a-f,]+) ([0-9a-f,]+)\r?$'

function Read-ModelFrame([long]$After = -1) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        $log = Read-SharedLogText -Path $stdoutPath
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
                    Controls=$controls;Line=$m.Value}
            }
        }
        Start-Sleep -Milliseconds 75
    } while ($timer.Elapsed.TotalSeconds -lt 10)
    throw "No completed modeling layout after $After."
}

function Find-ModelControl([string]$Id) {
    $state = Read-ModelFrame
    $progress = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC details-scroll .* offset=(?<before>[-0-9.]+)->(?<after>[-0-9.]+) handled=1\b.*$'
    $first = if ($Id -match '^(authoring_(undo|redo|select_all_top)|native_modifier_(preview|add|apply|cancel|clear)|sculpt_(pinch|spread|relax|polish|crease|ridge|trim_px|twist_px)|uv_affine)') { -1 } else { 1 }
    foreach ($direction in @($first,(-$first))) {
        $clock = [Diagnostics.Stopwatch]::StartNew()
        do {
            if ($state.Controls.ContainsKey($Id)) { return $state }
            $count = Get-LogMatchCount -Path $stdoutPath -Pattern $progress
            Send-HenkaAutomationScroll -EventPath $automationInputPath -X ($px+$pw/2) -Y ($py+$ph/2) -WheelDelta $direction
            if (-not (Wait-LogMatchCountIncrease -Path $stdoutPath -InitialCount $count -Pattern $progress -TimeoutMilliseconds 5000)) {
                throw "Details did not acknowledge scroll for $Id."
            }
            $ack = Get-LastMatch -Path $stdoutPath -Pattern $progress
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
    $before = Get-LogMatchCount -Path $stdoutPath -Pattern $clicked
    Send-HenkaAutomationClick -EventPath $automationInputPath -X $rect.X -Y $rect.Y
    if (-not (Wait-LogMatchCountIncrease -Path $stdoutPath -Pattern $clicked -InitialCount $before -TimeoutMilliseconds 5000)) {
        throw "No product activation for $Id in layout $($state.Frame)."
    }
    $ack = Get-LastMatch -Path $stdoutPath -Pattern $clicked
    $updated = Read-ModelFrame -After ([long]$ack.Groups[1].Value)
    Write-Host "$Id $($updated.Line)"
    return $updated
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

$original = Read-ModelFrame
$ownerId = $original.Owner
Write-Host "Initial $($original.Line)"
Save-ModelFrame 'initial'
$null = Invoke-ModelControl native_modifier_expand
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
Save-ModelFrame 'relax'
Assert-ModelSource (Invoke-ModelControl native_modifier_cancel) $refined.Source
$null = Invoke-ModelControl native_modifier_clear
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
    Save-ModelFrame $brush
    Assert-ModelSource (Invoke-ModelControl native_sculpt_cancel) $refined.Source
}
$stroke = Invoke-ModelControl sculpt_ridge
Assert-ModelPreview $stroke $refined.Source
Assert-ModelSource (Invoke-ModelControl native_sculpt_apply) $stroke.View
$null = Invoke-ModelControl native_sculpt_expand
$null = Invoke-ModelControl authoring_priority_mode_face
Assert-ModelSource (Invoke-ModelControl authoring_undo) $refined.Source
Assert-ModelSource (Invoke-ModelControl authoring_redo) $stroke.View
Write-Host '[pass] Eight selected sculpt brushes, cancel, commit and history.'
Send-HenkaAutomationClick -EventPath $automationInputPath -X $initialPickX -Y $initialPickY
$face = Read-ModelFrame -After (Read-ModelFrame).Frame
if ($face.Selected -ne 1) { throw 'Viewport did not pick one refined triangle.' }
$null = Invoke-ModelControl native_uv_atlas_expand
$rotate = Invoke-ModelControl uv_affine_face_rotate
Assert-ModelPreview $rotate $stroke.View
if ($rotate.View.Split(',')[4] -ne $stroke.View.Split(',')[4]) { throw 'UV preview moved vertices.' }
Save-ModelFrame 'uv-rotate'
Assert-ModelSource (Invoke-ModelControl uv_atlas_cancel) $stroke.View
$null = Invoke-ModelControl uv_paint_mode
$canvas = Find-ModelControl atlas_canvas
$tile = $canvas.Controls['atlas_canvas']
Send-HenkaAutomationUiDrag -EventPath $automationInputPath -StartX ($tile.X-$tile.W/4) -StartY ($tile.Y-$tile.H/4) -EndX ($tile.X+$tile.W/4) -EndY ($tile.Y+$tile.H/4) -EditorScalePercent 100
$painted = Read-ModelFrame -After (Read-ModelFrame).Frame
if ($painted.Paint -eq $canvas.Paint) { throw 'No committed paint.' }
Assert-ModelSource $painted $stroke.View
Save-ModelFrame 'paint'
if ((Invoke-ModelControl uv_undo).Paint -ne $canvas.Paint) { throw 'Texture undo failed.' }
if ((Invoke-ModelControl uv_undo).Paint -ne $painted.Paint) { throw 'Texture redo failed.' }
$null = Invoke-ModelControl uv_tga
$null = Invoke-ModelControl native_uv_atlas_expand
Write-Host '[pass] UV rotate preview and cancellation, texture drag and history.'

$files = @{}
foreach ($format in @('source','ply','stl')) {
    $null = Invoke-ModelControl ("authoring_export_" + $format)
    $export = Get-LastMatch -Path $stdoutPath -Pattern ("(?i)Native authoring " + $format + ' export: name=.*? path=(?<path>.+?) result=success source_state=')
    $path = $export.Groups['path'].Value
    if (![IO.Path]::IsPathRooted($path)) { $path = Join-Path $runtimeDirectory $path }
    $files[$format] = [IO.File]::ReadAllBytes($path)
    if ($files[$format].Length -eq 0) { throw "$format export was empty." }
    Write-Host "Export $format SHA256 $((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash)"
}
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
$null = Invoke-ModelControl authoring_save_project_footer
$changed = Invoke-ModelControl authoring_undo
if ($changed.Source -eq $stroke.View) { throw 'No difference before reload.' }
$restored = Invoke-ModelControl authoring_reload_project_footer
Assert-ModelSource $restored $stroke.View
if ($restored.Paint -ne $painted.Paint) { throw 'Texture was not restored.' }
Save-ModelFrame 'reload'
Write-Host '[pass] HAMS export, PLY and STL parity, modeling project reload.'
