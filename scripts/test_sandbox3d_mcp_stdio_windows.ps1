[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$SandboxPath,
    [string]$CandidateIdentity = "mcp-local-smoke",
    [string]$NativeMarketFixtureExecutable,
    [string]$StorePlayExecutable,
    [ValidateSet('market','shop','aisle','checkout','forecourt','capacity-shop')]
    [string]$MarketView = 'market',
    [ValidateRange(5, 300)]
    [int]$HardTimeoutSeconds = 45
)

$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")

$sandbox = (Resolve-Path -LiteralPath $SandboxPath).Path
if (-not (Test-Path -LiteralPath $sandbox -PathType Leaf))
{
    throw "Sandbox executable does not exist: $sandbox"
}
if ([string]::IsNullOrWhiteSpace($CandidateIdentity) -or $CandidateIdentity.Length -ge 256)
{
    throw "CandidateIdentity must be non-empty and shorter than 256 characters."
}

$process_info = [System.Diagnostics.ProcessStartInfo]::new()
$process_info.FileName = $sandbox
$process_info.Arguments = "--mcp-stdio"
$process_info.WorkingDirectory = Split-Path -Parent $sandbox
$process_info.UseShellExecute = $false
$process_info.CreateNoWindow = $true
$process_info.RedirectStandardInput = $true
$process_info.RedirectStandardOutput = $true
$process_info.RedirectStandardError = $true
$process_info.EnvironmentVariables["HENKA_CANDIDATE_ID"] = $CandidateIdentity

$process = [System.Diagnostics.Process]::new()
$process.StartInfo = $process_info

$clock = [System.Diagnostics.Stopwatch]::StartNew()
$failure = $null
$stderr_task = $null
$stderr_text = ""
$started = $false
$marketRoot = $null
$captureRoot = $null

function Get-RemainingMilliseconds
{
    $remaining = ($HardTimeoutSeconds * 1000) - $clock.ElapsedMilliseconds
    if ($remaining -le 0)
    {
        throw "MCP smoke exceeded its hard ${HardTimeoutSeconds}s deadline."
    }
    return [Math]::Max(1, [int]$remaining)
}

function Read-McpResponse
{
    $read_task = $process.StandardOutput.ReadLineAsync()
    if (-not $read_task.Wait((Get-RemainingMilliseconds)))
    {
        throw "MCP response did not arrive before the hard deadline."
    }
    $line = $read_task.Result
    if ([string]::IsNullOrWhiteSpace($line))
    {
        if ($process.HasExited)
        {
            throw "MCP stdio closed before returning a JSON-RPC response (process exit code $($process.ExitCode))."
        }
        throw "MCP stdio returned an empty response before returning a JSON-RPC response."
    }
    try
    {
        $value = $line | ConvertFrom-Json
    }
    catch
    {
        throw "MCP stdout contained non-JSON protocol output: $line"
    }
    return [pscustomobject]@{ Raw = $line; Value = $value }
}

function Send-McpRequest([string]$json)
{
    if ($process.HasExited)
    {
        throw "Sandbox exited before MCP request: $json"
    }
    $process.StandardInput.WriteLine($json)
    $process.StandardInput.Flush()
    return Read-McpResponse
}

function Assert-McpSuccess($response, [int]$expected_id, [string]$label)
{
    if ($response.Value.jsonrpc -ne "2.0" -or [int]$response.Value.id -ne $expected_id)
    {
        throw "$label returned an invalid JSON-RPC envelope: $($response.Raw)"
    }
    if ($null -ne $response.Value.PSObject.Properties['error'] -and
        $null -ne $response.Value.error)
    {
        throw "$label returned a JSON-RPC error: $($response.Raw)"
    }
    if ($null -eq $response.Value.PSObject.Properties['result'] -or
        $null -eq $response.Value.result -or
        ($null -ne $response.Value.result.PSObject.Properties['isError'] -and
         $response.Value.result.isError))
    {
        throw "$label returned a semantic MCP error: $($response.Raw)"
    }
}

function Save-StoreObservation([int]$Sequence, [string]$Label) {
    $pending = "$requestPath.stage"
    [IO.File]::WriteAllText($pending, "$Label`n", [Text.Encoding]::ASCII)
    [IO.File]::Move($pending, $requestPath)
    $frame = Join-Path $marketRoot ('frame-{0:D4}-{1}.bmp' -f $Sequence,$Label)
    while (-not [IO.File]::Exists($frame)) {
        if ($process.HasExited) { throw "Editor exited before capture of $Label." }
        $null = Get-RemainingMilliseconds
        Start-Sleep -Milliseconds 75
    }
    Add-Type -AssemblyName System.Drawing
    $bitmap = [Drawing.Bitmap]::new($frame)
    try {
        if ($bitmap.Width -ne $observe_state.framebuffer.width -or
            $bitmap.Height -ne $observe_state.framebuffer.height) { throw "Unexpected frame size for $Label." }
        $colors = @{}
        for ($y = 0; $y -lt $bitmap.Height; $y += 11) {
            for ($x = 0; $x -lt $bitmap.Width; $x += 11) {
                $colors[$bitmap.GetPixel($x,$y).ToArgb()] = $true
            }
        }
        if ($colors.Count -lt 2) { throw "Uniform frame for $Label." }
        if ($env:HENKA_STORE_FRAMES) {
            $destination = Join-Path $env:HENKA_STORE_FRAMES "$Label.png"
            $output = [IO.File]::Open($destination,'CreateNew','Write','None')
            try { $bitmap.Save($output,[Drawing.Imaging.ImageFormat]::Png) }
            finally { $output.Dispose() }
        }
    } finally { $bitmap.Dispose() }
    Write-Host "Native store $Label capture SHA256 $((Get-FileHash -LiteralPath $frame).Hash)"
}

try
{
    if (-not [string]::IsNullOrWhiteSpace($NativeMarketFixtureExecutable)) {
        $fixture = (Resolve-Path -LiteralPath $NativeMarketFixtureExecutable).Path
        $repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
        $marketRoot = New-HenkaTemporaryDirectory -RepositoryRoot $repoRoot -Purpose "mcp-kiln-court"
        $marketProject = Join-Path $marketRoot "project"
        Invoke-HenkaNative -FilePath $fixture -Arguments @("--retain-$MarketView",$marketProject) `
            -WorkingDirectory $marketRoot -Label 'Generate owned native market fixture' -TimeoutMilliseconds 15000
        if ($MarketView -eq 'checkout') {
            Invoke-HenkaNative -FilePath $StorePlayExecutable -Arguments @('--check-store',$marketProject) `
                -WorkingDirectory $PWD.Path -Label 'Reopen native store and check isolated Play' `
                -TimeoutMilliseconds (Get-RemainingMilliseconds)
        }
        if ($MarketView -notin @('market','capacity-shop')) {
            $requestPath = Join-Path $marketRoot 'request.txt'
            $process_info.EnvironmentVariables['HENKA_AUTOMATION_CAPTURE_OUTPUT_DIRECTORY'] = $marketRoot
            $process_info.EnvironmentVariables['HENKA_AUTOMATION_CAPTURE_REQUEST_FILE'] = $requestPath
        }
        $eventPath = Join-Path $marketRoot "events.txt"
        [IO.File]::WriteAllBytes($eventPath,[byte[]]@())
        $process_info.EnvironmentVariables['HENKA_AUTOMATION_INPUT_OWNED'] = '1'
        $process_info.EnvironmentVariables['HENKA_AUTOMATION_INPUT_FILE'] = $eventPath
        $process_info.EnvironmentVariables['HENKA_AUTOMATION_USER_DATA_BASE_PATH'] = $marketProject
        $process_info.EnvironmentVariables['HENKA_AUTOMATION_DIAGNOSTICS'] = '1'
        $process_info.EnvironmentVariables['HENKA_AUTOMATION_START_HIDDEN'] = '1'
    }
    if ($null -eq $marketRoot) {
        $repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
        $captureRoot = New-HenkaTemporaryDirectory -RepositoryRoot $repoRoot -Purpose "mcp-tracked-capture"
        $process_info.EnvironmentVariables['HENKA_AUTOMATION_CAPTURE_OUTPUT_DIRECTORY'] = $captureRoot
        $process_info.EnvironmentVariables['HENKA_AUTOMATION_CAPTURE_REQUEST_FILE'] = Join-Path $captureRoot 'request.txt'
    }
    $started = $process.Start()
    if (-not $started)
    {
        throw "Unable to start Sandbox executable: $sandbox"
    }
    # Drain diagnostics continuously without a PowerShell event callback. An
    # event script block may run on a thread-pool thread with no runspace and
    # can crash the harness before the protocol result is observed.
    $stderr_task = $process.StandardError.ReadToEndAsync()

    $meta = '"_meta":{"io.modelcontextprotocol/clientInfo":{"name":"henka-mcp-smoke","version":"1.0"},"protocolVersion":"2026-07-28"}'
    $discoverRequest = "{`"jsonrpc`":`"2.0`",`"id`":1,`"method`":`"server/discover`",`"params`":{$meta}}"
    $toolsRequest = "{`"jsonrpc`":`"2.0`",`"id`":2,`"method`":`"tools/list`",`"params`":{$meta}}"
    # Exercise actual pipe framing without adding requests or frames to the
    # existing smoke: write part of discovery, then coalesce its remainder
    # and the tools request. Both complete responses must arrive in order.
    $splitAt = [int][Math]::Floor($discoverRequest.Length / 2)
    $process.StandardInput.Write($discoverRequest.Substring(0, $splitAt))
    $process.StandardInput.Flush()
    $process.StandardInput.WriteLine($discoverRequest.Substring($splitAt))
    $process.StandardInput.WriteLine($toolsRequest)
    $process.StandardInput.Flush()
    $discover = Read-McpResponse
    Assert-McpSuccess $discover 1 "server/discover"
    if ($discover.Value.result.structuredContent.state.spec_version -ne "2026-07-28")
    {
        throw "server/discover did not report MCP 2026-07-28."
    }

    $tools = Read-McpResponse
    Assert-McpSuccess $tools 2 "tools/list"
    $tool_names = @($tools.Value.result.structuredContent.state.tools | ForEach-Object { $_.name })
    foreach ($required_tool in @(
        "henka.observe",
        "henka.select_object",
        "henka.focus_camera",
        "henka.authoring_set_selection_mode",
        "henka.authoring_select_face",
        "henka.authoring_extrude_faces",
        "henka.authoring_sculpt_dab",
        "henka.authoring_simplify",
        "henka.authoring_create_profile",
        "henka.authoring_undo",
        "henka.authoring_redo",
        "henka.capture_frame",
        "henka.capture_status",
        "henka.save_scene",
        "henka.reload_scene",
        "henka.exit"))
    {
        if ($tool_names -notcontains $required_tool)
        {
            throw "tools/list omitted required tool: $required_tool"
        }
    }

    $observe = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":3,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
    Assert-McpSuccess $observe 3 "henka.observe"
    $observe_state = $observe.Value.result.structuredContent.state
    if ([int]$observe_state.object_count -lt 1)
    {
        throw "henka.observe did not expose a real default scene object."
    }
    $first_object = @($observe_state.objects)[0]
    if ($null -ne $marketRoot) {
        $marketObjects = @($observe_state.objects)
        $pose = @(9,7,10)
        $subject = 'Cobalt pot'
        $expected = @('Courtyard','West display','East display','Cobalt pot','Celadon bowl','Ochre pot',
            'Clay planter','Salt bowl','Sunshade mast','Sunshade','Cash desk','Card reader',
            'Courtyard pine','Pine crown','Entry marker')
        if ($MarketView -ne 'market') {
            $expected = @(
                'Polished floor','Paint bay','Paint rack spine','Lower shelf','Upper shelf',
                'Primer','Primer lid','Blue enamel','Rust paint','Brass planter',
                'Clay planter','Fastener bay','Bin backing','Bin shelf','Nails',
                'Screws','Bolts','Sales counter','Countertop','Register',
                'Till display','West wall','East wall','Rear wall','West facade',
                'East facade','Lintel','Roof','Canopy','Fascia',
                'Tool sign','Parking','Bay line one','Bay line two','Service van',
                'Cargo shell','Cab','Cab roof','Front bumper','Left lamp',
                'Right lamp','Front left tyre','Front right tyre','Rear left tyre','Rear right tyre',
                'Meadow','West elm','East elm','Hedgerow',
                'South island','South dispenser','South meter','South readout',
                'South crown','South nozzle','South hose','South keypad',
                'South left guard','South right guard','North island','North dispenser',
                'North meter','North readout','North crown','North nozzle',
                'North hose','North keypad','North left guard','North right guard',
                'Blue lid','Rust lid','Pine stain','Pine stain lid',
                'Oak stain','Oak stain lid',
                'West header','West left pier','West right pier','West glazing',
                'West sill','West transom','West left mullion','West right mullion',
                'East header','East left pier','East right pier','East glazing',
                'East sill','East transom','East left mullion','East right mullion')
            $subject = 'Clay planter'
            if ($MarketView -eq 'capacity-shop') {
                $expected += @(0..23 | ForEach-Object { "Capacity item {0:D2}" -f $_ })
                $subject = 'Capacity item 23'
            }
            $pose = switch ($MarketView) {
                'shop' { 5; 3.2; 12 }
                'capacity-shop' { 5; 3.2; 12 }
                'aisle' { 0; 1.55; -0.55 }
                'checkout' { 0.15; 1.6; -2.85 }
                'forecourt' { 2.25; 1.65; 8.75 }
            }
        }
        if ([int]$observe_state.object_count -ne $expected.Count -or $marketObjects.Count -ne $expected.Count) {
            throw "Expected $($expected.Count) authored records. Editor reported $($observe_state.object_count) and returned $($marketObjects.Count). Names: $($marketObjects.name -join ', ')"
        }
        foreach ($name in $expected) {
            $matching = @($marketObjects | Where-Object { $_.name -ceq $name })
            if ($matching.Count -ne 1 -or $null -eq $matching[0].authoring -or
                    [int]$matching[0].authoring.topology.faces -lt 1) {
                throw "Native market object missing or not independently editable: $name"
            }
        }
        if ($null -eq $observe_state.camera -or [Math]::Abs([double]$observe_state.camera.x - $pose[0]) -gt 0.0001 -or
            [Math]::Abs([double]$observe_state.camera.y - $pose[1]) -gt 0.0001 -or
            [Math]::Abs([double]$observe_state.camera.z - $pose[2]) -gt 0.0001) {
            throw "Native market startup discarded the explicitly saved camera pose."
        }
        $first_object = $marketObjects | Where-Object { $_.name -ceq $subject } | Select-Object -First 1
    }
    if ($MarketView -notin @('market','capacity-shop')) {
        . (Join-Path $PSScriptRoot 'henka_ui_automation_helpers.ps1')
        Send-HenkaAutomationKey -EventPath $eventPath -KeyName 'F4'
        Save-StoreObservation 1 $MarketView
    }
    $document_id = [UInt64]$first_object.document_id
    if ($document_id -eq 0)
    {
        throw "henka.observe returned an invalid persistent document identity."
    }

    $select = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":4,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.select_object`",`"arguments`":{`"document_id`":$document_id},$meta}}"
    Assert-McpSuccess $select 4 "henka.select_object"
    if ([UInt64]$select.Value.result.structuredContent.state.document_id -ne $document_id)
    {
        throw "henka.select_object did not return the selected persistent identity."
    }

    $selected_observe = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":5,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
    Assert-McpSuccess $selected_observe 5 "henka.observe after selection"
    $selected_object = @($selected_observe.Value.result.structuredContent.state.objects) |
        Where-Object { [UInt64]$_.document_id -eq $document_id } |
        Select-Object -First 1
    if ($null -eq $selected_object -or -not $selected_object.selected)
    {
        throw "henka.observe did not expose the canonical selection result."
    }

    if ($null -eq $selected_object.authoring -or
        [int]$selected_object.authoring.topology.faces -lt 1 -or
        $null -eq $selected_object.authoring.first_face_id)
    {
        throw "henka.observe did not expose an authoritative face on the selected editable object."
    }
    $first_face_id = [UInt64]$selected_object.authoring.first_face_id
    if ($first_face_id -eq 0)
    {
        throw "henka.observe returned an invalid first face identity."
    }

    $mode = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":6,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_set_selection_mode`",`"arguments`":{`"document_id`":$document_id,`"mode`":`"face`"},$meta}}"
    Assert-McpSuccess $mode 6 "henka.authoring_set_selection_mode"
    if ($mode.Value.result.structuredContent.state.selection_mode -ne "face" -or
        $mode.Value.result.structuredContent.state.authoring_mode -ne "edit")
    {
        throw "Face authoring mode was not established through the live authoring path."
    }

    $face = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":7,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_select_face`",`"arguments`":{`"document_id`":$document_id,`"face_id`":$first_face_id},$meta}}"
    Assert-McpSuccess $face 7 "henka.authoring_select_face"
    if ([int]$face.Value.result.structuredContent.state.selected_components -ne 1)
    {
        throw "The authoritative face selection did not select exactly one component."
    }

    $before_extrude = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":8,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
    Assert-McpSuccess $before_extrude 8 "henka.observe before face extrusion"
    $before_object = @($before_extrude.Value.result.structuredContent.state.objects) |
        Where-Object { [UInt64]$_.document_id -eq $document_id } |
        Select-Object -First 1
    if ($null -eq $before_object.authoring)
    {
        throw "The selected object lost its authoring state before extrusion."
    }
    $revision_before = [UInt64]$before_object.authoring.geometry_revision
    $faces_before = [int]$before_object.authoring.topology.faces

    $extrude = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":9,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_extrude_faces`",`"arguments`":{`"document_id`":$document_id,`"distance`":0.18},$meta}}"
    Assert-McpSuccess $extrude 9 "henka.authoring_extrude_faces"
    $extrude_state = $extrude.Value.result.structuredContent.state
    $faces_after = [int]$extrude_state.topology_after.faces
    if ([UInt64]$extrude_state.geometry_revision_after -le $revision_before -or
        $faces_after -le $faces_before)
    {
        throw "Canonical face extrusion did not advance geometry revision and topology."
    }

    $after_extrude = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":10,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
    Assert-McpSuccess $after_extrude 10 "henka.observe after face extrusion"
    $after_object = @($after_extrude.Value.result.structuredContent.state.objects) |
        Where-Object { [UInt64]$_.document_id -eq $document_id } |
        Select-Object -First 1
    if ($null -eq $after_object -or
        [UInt64]$after_object.authoring.geometry_revision -ne [UInt64]$extrude_state.geometry_revision_after -or
        [int]$after_object.authoring.topology.faces -ne [int]$extrude_state.topology_after.faces -or
        $after_object.authoring.selection_mode -ne "face")
    {
        throw "Post-extrusion observation did not preserve the authoritative modeling result."
    }

    if ($MarketView -eq 'aisle') {
        Send-HenkaAutomationKey -EventPath $eventPath -KeyName 'F4'
        Save-StoreObservation 2 'aisle-edit'
    }
    $undo = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":11,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_undo`",`"arguments`":{`"document_id`":$document_id},$meta}}"
    Assert-McpSuccess $undo 11 "henka.authoring_undo"
    $undo_state = $undo.Value.result.structuredContent.state
    if ([UInt64]$undo_state.geometry_revision_after -le [UInt64]$extrude_state.geometry_revision_after -or
        [int]$undo_state.topology_after.faces -ne $faces_before -or
        $undo_state.operation -ne "undo")
    {
        throw "Canonical authoring undo did not restore the prior topology state."
    }

    $after_undo = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":12,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
    Assert-McpSuccess $after_undo 12 "henka.observe after authoring undo"
    $after_undo_object = @($after_undo.Value.result.structuredContent.state.objects) |
        Where-Object { [UInt64]$_.document_id -eq $document_id } |
        Select-Object -First 1
    if ($null -eq $after_undo_object -or
        [UInt64]$after_undo_object.authoring.geometry_revision -ne [UInt64]$undo_state.geometry_revision_after -or
        [int]$after_undo_object.authoring.topology.faces -ne $faces_before)
    {
        throw "Post-undo observation did not preserve the canonical prior topology state."
    }

    $redo = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":13,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_redo`",`"arguments`":{`"document_id`":$document_id},$meta}}"
    Assert-McpSuccess $redo 13 "henka.authoring_redo"
    $redo_state = $redo.Value.result.structuredContent.state
    if ([UInt64]$redo_state.geometry_revision_after -le [UInt64]$undo_state.geometry_revision_after -or
        [int]$redo_state.topology_after.faces -ne $faces_after -or
        $redo_state.operation -ne "redo")
    {
        throw "Canonical authoring redo did not restore the extruded topology state."
    }

    $after_redo = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":14,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
    Assert-McpSuccess $after_redo 14 "henka.observe after authoring redo"
    $after_redo_object = @($after_redo.Value.result.structuredContent.state.objects) |
        Where-Object { [UInt64]$_.document_id -eq $document_id } |
        Select-Object -First 1
    if ($null -eq $after_redo_object -or
        [UInt64]$after_redo_object.authoring.geometry_revision -ne [UInt64]$redo_state.geometry_revision_after -or
        [int]$after_redo_object.authoring.topology.faces -ne $faces_after)
    {
        throw "Post-redo observation did not preserve the canonical extruded topology state."
    }

    if ($MarketView -eq 'capacity-shop') {
        $capacityObjects = @($after_redo.Value.result.structuredContent.state.objects)
        if ($capacityObjects.Count -ne 115) { throw "Capacity scene lost persistent owners during authoring." }
        foreach ($other in @($observe_state.objects | Where-Object { [UInt64]$_.document_id -ne $document_id })) {
            $matches = @($capacityObjects | Where-Object { [UInt64]$_.document_id -eq [UInt64]$other.document_id })
            if ($matches.Count -ne 1 -or [UInt64]$matches[0].authoring.geometry_revision -ne [UInt64]$other.authoring.geometry_revision -or
                    ($matches[0].authoring.topology | ConvertTo-Json -Compress) -cne ($other.authoring.topology | ConvertTo-Json -Compress)) {
                throw "Capacity scene edit mutated an independent owner: $($other.name)"
            }
        }
    }

    $invalid_face = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":15,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_select_face`",`"arguments`":{`"document_id`":$document_id,`"face_id`":999999},$meta}}"
    if (-not $invalid_face.Value.result.isError)
    {
        throw "Invalid face identity was accepted by the live MCP authoring path."
    }

    $invalid_select = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":16,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.select_object`",`"arguments`":{`"document_id`":999999},$meta}}"
    if (-not $invalid_select.Value.result.isError)
    {
        throw "Invalid persistent identity was accepted by the live MCP path."
    }

    # Standard editor fixture: actual native symmetric sculpt and transactional
    # history, without changing the larger store/capacity testing cadence.
    if ($null -eq $marketRoot) {
        $vMode = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":40,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_set_selection_mode`",`"arguments`":{`"document_id`":$document_id,`"mode`":`"vertex`"},$meta}}"
        Assert-McpSuccess $vMode 40 "sculpt vertex selection mode"
        $sculptRevision = [UInt64]$vMode.Value.result.structuredContent.state.geometry_revision
        $brush = @{document_id=$document_id; geometry_revision=$sculptRevision; mode='grab'; center_x=0; center_y=0; center_z=0;
            radius=100; strength=0.5; direction_x=0; direction_y=0; direction_z=0.02; symmetry_axes=1; preserve_features=$false}
        $staleBrush = $brush.Clone()
        $staleBrush.geometry_revision = if ($sculptRevision -eq [UInt64]::MaxValue) { [UInt64]0 } else { $sculptRevision + [UInt64]1 }
        $staleArgs = $staleBrush | ConvertTo-Json -Compress
        $staleSculpt = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":41,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_sculpt_dab`",`"arguments`":$staleArgs,$meta}}"
        if (-not $staleSculpt.Value.result.isError) { throw "Stale sculpt revision was accepted." }
        $brushArgs = $brush | ConvertTo-Json -Compress
        $sculpt = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":42,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_sculpt_dab`",`"arguments`":$brushArgs,$meta}}"
        Assert-McpSuccess $sculpt 42 "native symmetric sculpt dab"
        $sculptState = $sculpt.Value.result.structuredContent.state
        if ([UInt64]$sculptState.geometry_revision_before -ne $sculptRevision -or
            [UInt64]$sculptState.geometry_revision_after -le $sculptRevision -or
            [int]$sculptState.changed_vertices -le 0 -or [int]$sculptState.applied_dabs -ne 1 -or
            [bool]$sculptState.preview_remaining -or [int]$sculptState.symmetry_axes -ne 1) {
            throw "Native symmetric sculpt did not commit the expected source edit."
        }
        $sculptUndo = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":43,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_undo`",`"arguments`":{`"document_id`":$document_id},$meta}}"
        Assert-McpSuccess $sculptUndo 43 "undo symmetric sculpt"
        if ([int]$sculptUndo.Value.result.structuredContent.state.topology_after.faces -ne $faces_after) {
            throw "Undo symmetric sculpt changed prior topology."
        }
        # An unsupported/unreachable target has no authority to change the native source.
        $simplifyRevision = [UInt64]$sculptUndo.Value.result.structuredContent.state.geometry_revision_after
        $simplifyArgs = @{document_id=$document_id; geometry_revision=$simplifyRevision; target_triangles=1;
            max_position_displacement=0; max_uv_displacement=0; minimum_normal_dot=1; triangulate_first=$false}
        $simplifyJson = $simplifyArgs | ConvertTo-Json -Compress
        $blockedSimplify = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":45,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_simplify`",`"arguments`":$simplifyJson,$meta}}"
        if (-not $blockedSimplify.Value.result.isError) { throw "Unsupported or constrained simplification was accepted." }
        $simplifyObservation = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":46,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
        Assert-McpSuccess $simplifyObservation 46 "observe constrained simplification"
        $simplifyObject = @($simplifyObservation.Value.result.structuredContent.state.objects | Where-Object { [UInt64]$_.document_id -eq $document_id })[0]
        if ([UInt64]$simplifyObject.authoring.geometry_revision -ne $simplifyRevision -or
            [int]$simplifyObject.authoring.topology.faces -ne $faces_after) {
            throw "Constrained simplification changed the source revision or topology."
        }
        $faceMode = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":44,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_set_selection_mode`",`"arguments`":{`"document_id`":$document_id,`"mode`":`"face`"},$meta}}"
        Assert-McpSuccess $faceMode 44 "restore face selection mode"
    }

    # Run the focus regression in the standard native editor case. Market and
    # large-scene cases retain their established camera/capture expectations.
    if ($null -eq $marketRoot) {
        $before_focus = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":18,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
        Assert-McpSuccess $before_focus 18 "observe before focus"
        $before_state = $before_focus.Value.result.structuredContent.state
        $focus = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":19,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.focus_camera`",`"arguments`":{`"document_id`":$document_id},$meta}}"
        Assert-McpSuccess $focus 19 "henka.focus_camera"
        $focused = $focus.Value.result.structuredContent.state
        if ([UInt64]$focused.document_id -ne $document_id -or $focused.publication -ne "next_frame") { throw "Focus did not report the persistent object identity and normal frame-publication boundary." }
        $after_focus = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":20,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
        Assert-McpSuccess $after_focus 20 "observe after focus"
        $after_state = $after_focus.Value.result.structuredContent.state
        if ([UInt64]$after_state.selected_runtime_entity -ne [UInt64]$before_state.selected_runtime_entity) { throw "Focus changed selection." }
        foreach ($axis in @('x','y','z','yaw','pitch','roll')) {
            if ([Math]::Abs([double]$focused.camera.$axis - [double]$after_state.camera.$axis) -gt 0.0001) { throw "Focus response did not match the authoritative camera pose: $axis" }
        }
        $before_object = @($before_state.objects) | Where-Object { [UInt64]$_.document_id -eq $document_id } | Select-Object -First 1
        $after_object = @($after_state.objects) | Where-Object { [UInt64]$_.document_id -eq $document_id } | Select-Object -First 1
        if ($null -eq $before_object -or $null -eq $after_object -or [UInt64]$before_object.authoring.geometry_revision -ne [UInt64]$after_object.authoring.geometry_revision) { throw "Camera focus changed authoring geometry." }
        $bad_focus = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":21,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.focus_camera`",`"arguments`":{`"document_id`":999999},$meta}}"
        if (-not $bad_focus.Value.result.isError) { throw "Invalid focus target was accepted." }
        $reject_observe = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":22,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
        Assert-McpSuccess $reject_observe 22 "observe after rejected focus"
        foreach ($axis in @('x','y','z','yaw','pitch','roll')) {
            if ([double]$reject_observe.Value.result.structuredContent.state.camera.$axis -ne [double]$after_state.camera.$axis) { throw "Rejected focus mutated the camera: $axis" }
        }

        # The direct tool must admit only a safe label, then prove the renderer
        # has published an actual BMP in this owned launch root.
        $badCapture = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":23,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.capture_frame`",`"arguments`":{`"label`":`"../other`"},$meta}}"
        if ($badCapture.Value.error.code -ne -32602) { throw "Direct capture accepted a path label." }
        $capture = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":24,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.capture_frame`",`"arguments`":{`"label`":`"mcp-focus`"},$meta}}"
        Assert-McpSuccess $capture 24 "henka.capture_frame"
        $admitted = $capture.Value.result.structuredContent.state
        if ($admitted.state -ne 'pending' -or [UInt64]$admitted.ticket -eq 0 -or
            $admitted.filename -notmatch '^frame-[0-9]{4}-mcp-focus\.bmp$') {
            throw "Capture admission did not identify a pending tracked output."
        }
        $captureFile = Join-Path $captureRoot $admitted.filename
        $statusId = 25
        do {
            $receiptResponse = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":$statusId,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.capture_status`",`"arguments`":{`"ticket`":$($admitted.ticket)},$meta}}"
            Assert-McpSuccess $receiptResponse $statusId "henka.capture_status"
            $receipt = $receiptResponse.Value.result.structuredContent.state
            if ([UInt64]$receipt.ticket -ne [UInt64]$admitted.ticket) { throw "Capture receipt identity changed." }
            $statusId++
        } while ($receipt.state -eq 'pending')
        if ($receipt.state -ne 'published' -or $receipt.capture_result -ne 0 -or
            $receipt.width -ne $after_state.framebuffer.width -or $receipt.height -ne $after_state.framebuffer.height) {
            throw "Renderer did not publish the expected tracked frame."
        }
        $bytes = [IO.File]::ReadAllBytes($captureFile)
        if ($bytes.Length -lt 54 -or $bytes[0] -ne 66 -or $bytes[1] -ne 77 -or
            [BitConverter]::ToUInt32($bytes,2) -ne $bytes.Length -or
            [BitConverter]::ToUInt32($bytes,18) -ne $receipt.width -or
            -[BitConverter]::ToInt32($bytes,22) -ne $receipt.height -or
            [IO.File]::Exists("$captureFile.capture-tmp")) { throw "Tracked framebuffer file was incomplete or incorrectly sized." }
        if (@(Get-ChildItem -LiteralPath $captureRoot -Filter '*.bmp' -File).Count -ne 1) {
            throw "Tracked capture unexpectedly produced additional files."
        }
        $readbackSha256 = (Get-FileHash -LiteralPath $captureFile -Algorithm SHA256).Hash
        if ($receipt.sha256 -cnotmatch '^[0-9A-F]{64}$' -or $receipt.sha256 -cne $readbackSha256) {
            throw "Native capture receipt does not match exact framebuffer artifact bytes."
        }
        Write-Host "Native MCP tracked frame SHA256 $readbackSha256"
    }

    # Only the existing native market fixture is persisted; the standard
    # and other workload fixtures retain their established scopes/deadlines.
    if ($null -ne $marketRoot -and $MarketView -eq 'market') {
        $sceneToken=$observe_state.scene_token
        if ([string]::IsNullOrWhiteSpace($sceneToken) -or $sceneToken -notmatch '^[0-9a-f]+$') {
            throw "Native saved scene did not expose a canonical identity token."
        }
        $savedScene = Join-Path $marketProject 'court.hscene'
        $beforeSaveHash = (Get-FileHash -LiteralPath $savedScene).Hash
        $staleSave = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":30,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.save_scene`",`"arguments`":{`"scene_token`":`"00`"},$meta}}"
        if (-not $staleSave.Value.result.isError -or (Get-FileHash -LiteralPath $savedScene).Hash -cne $beforeSaveHash) {
            throw "Stale scene token mutated the existing saved document."
        }
        $save = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":31,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.save_scene`",`"arguments`":{`"scene_token`":`"$sceneToken`"},$meta}}"
        Assert-McpSuccess $save 31 "henka.save_scene"
        if ($save.Value.result.structuredContent.state.state -ne 'saved' -or
            (Get-FileHash -LiteralPath $savedScene).Hash -ceq $beforeSaveHash) {
            throw "Canonical Save did not publish changed scene content."
        }
        $reload = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":32,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.reload_scene`",`"arguments`":{`"scene_token`":`"$sceneToken`"},$meta}}"
        Assert-McpSuccess $reload 32 "henka.reload_scene"
        if ($reload.Value.result.structuredContent.state.state -ne 'reloaded') {
            throw "Clean saved scene did not execute the canonical reload."
        }
        $reopened = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":33,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
        Assert-McpSuccess $reopened 33 "observe reloaded scene"
        $reopenedObject=@($reopened.Value.result.structuredContent.state.objects) |
            Where-Object { [UInt64]$_.document_id -eq $document_id } | Select-Object -First 1
        if ($null -eq $reopenedObject -or [int]$reopenedObject.authoring.topology.faces -ne $faces_after -or
            $reopened.Value.result.structuredContent.state.scene_token -cne $sceneToken) {
            throw "Saved persistent identity or edited topology was lost during reload."
        }

        # Create a non-canned authored radial profile only in the owned
        # persisted test scene, after the existing save/reload gate.
        $profileBase=$reopened.Value.result.structuredContent.state
        $profileArgs=@{scene_token=$sceneToken;render_revision=[UInt64]$profileBase.render_revision;
            asset_name=$profileBase.profile_asset_name;points=@(@(1,-2),@(1.5,-1),@(2,1),@(1.8,2),@(1.4,2),@(1.1,0),@(0.8,-1.5));
            segments=8;closed=$false;smooth_sides=$true;validation_pair_budget=36;working_byte_budget=1}
        $profileJson=$profileArgs | ConvertTo-Json -Compress -Depth 6
        $budgetRejected=Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":91,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_create_profile`",`"arguments`":$profileJson,$meta}}"
        if (-not $budgetRejected.Value.result.isError) { throw "Profile admitted an insufficient working budget." }
        $profileUnchanged=Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":92,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
        Assert-McpSuccess $profileUnchanged 92 "observe rejected profile"
        if ([int]$profileUnchanged.Value.result.structuredContent.state.object_count -ne [int]$profileBase.object_count) {
            throw "Rejected profile mutated the scene."
        }
        $profileArgs.render_revision=[UInt64]$profileUnchanged.Value.result.structuredContent.state.render_revision
        $profileArgs.working_byte_budget=67108864
        $profileJson=$profileArgs | ConvertTo-Json -Compress -Depth 6
        $createdProfile=Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":93,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.authoring_create_profile`",`"arguments`":$profileJson,$meta}}"
        Assert-McpSuccess $createdProfile 93 "native authored profile"
        $resultProfile=$createdProfile.Value.result.structuredContent.state
        if ([int]$resultProfile.vertices -ne 58 -or [int]$resultProfile.edges -ne 112 -or [int]$resultProfile.faces -ne 56 -or [UInt64]$resultProfile.document_id -eq 0) {
            throw "Profile creation did not publish the requested native topology."
        }
        $profileObserved=Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":94,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.observe`",`"arguments`":{},$meta}}"
        Assert-McpSuccess $profileObserved 94 "observe authored profile"
        $profileState=$profileObserved.Value.result.structuredContent.state
        $profileObject=@($profileState.objects) | Where-Object { [UInt64]$_.document_id -eq [UInt64]$resultProfile.document_id } | Select-Object -First 1
        if ($null -eq $profileObject -or [int]$profileObject.authoring.topology.faces -ne 56 -or
            [int]$profileState.object_count -ne ([int]$profileBase.object_count+1)) {
            throw "Native profile did not enter the authoritative scene."
        }
        $saveProfile=Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":95,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.save_scene`",`"arguments`":{`"scene_token`":`"$sceneToken`"},$meta}}"
        Assert-McpSuccess $saveProfile 95 "save authored profile scene"
        if ($saveProfile.Value.result.structuredContent.state.state -ne 'saved') { throw "Profile scene was not saved." }
        $profileSavedHash=(Get-FileHash -LiteralPath $savedScene).Hash
        $activeAssetReload=Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":96,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.reload_scene`",`"arguments`":{`"scene_token`":`"$sceneToken`"},$meta}}"
        if (-not $activeAssetReload.Value.result.isError -or (Get-FileHash -LiteralPath $savedScene).Hash -cne $profileSavedHash) {
            throw "Active asset reload did not preserve the canonical saved scene."
        }
        Write-Host "Native MCP authored profile identity $($resultProfile.document_id) topology 58/112/56 and safe active-asset save/reload guard PASS"

    }

    $exit = Send-McpRequest "{`"jsonrpc`":`"2.0`",`"id`":17,`"method`":`"tools/call`",`"params`":{`"name`":`"henka.exit`",`"arguments`":{},$meta}}"
    Assert-McpSuccess $exit 17 "henka.exit"
    # Drain and verify the entire remaining protocol stream, including
    # renderer shutdown diagnostics that arrive after the final response.
    $stdout_tail_task = $process.StandardOutput.ReadToEndAsync()
    if (-not $process.WaitForExit((Get-RemainingMilliseconds)))
    {
        throw "Sandbox did not exit after henka.exit before the hard deadline."
    }
    if (-not $stdout_tail_task.Wait((Get-RemainingMilliseconds)))
    {
        throw "MCP protocol stdout did not close before the hard deadline."
    }
    if ($stdout_tail_task.Result.Length -ne 0)
    {
        throw "MCP stdout contained trailing non-protocol output: $($stdout_tail_task.Result)"
    }
    if (-not $stderr_task.Wait((Get-RemainingMilliseconds)))
    {
        throw "MCP diagnostics stderr did not close before the hard deadline."
    }
    $stderr_text = $stderr_task.Result
    if ($stderr_text -match 'possible memory leak detected' -or
        $stderr_text -notmatch 'memory shutdown clean: no active allocations tracked')
    {
        throw "MCP exit did not confirm a clean engine allocation count."
    }
    if ($null -ne $marketRoot -and $MarketView -notin @('market','capacity-shop') -and
        $stderr_text -notmatch 'HENKA_AUTOMATION_DIAGNOSTIC app_frame_capture status=requested')
    {
        throw "Actual frame-capture diagnostics were not delivered on stderr."
    }
    if ($process.ExitCode -ne 0)
    {
        throw "Sandbox exited with code $($process.ExitCode) after MCP smoke."
    }
    Write-Output "PASS MCP stdio production smoke candidate=$CandidateIdentity object_document_id=$document_id"
}
catch
{
    $failure = $_.Exception
}
finally
{
    if ($null -ne $process)
    {
        if ($started -and -not $process.HasExited)
        {
            try { $process.StandardInput.Close() } catch {}
            if (-not $process.WaitForExit(2000))
            {
                try { Stop-HenkaProcessTree -ProcessId $process.Id } catch {}
                try { $process.WaitForExit(2000) } catch {}
            }
        }
        if ($null -ne $stderr_task -and $stderr_task.Wait(2000))
        {
            $stderr_text = $stderr_task.Result
        }
        $process.Dispose()
    }
    if ($null -ne $marketRoot -and (Test-Path -LiteralPath $marketRoot -PathType Container)) {
        Remove-Item -LiteralPath $marketRoot -Recurse -Force
    }
    if ($null -ne $captureRoot -and (Test-Path -LiteralPath $captureRoot -PathType Container)) {
        Remove-Item -LiteralPath $captureRoot -Recurse -Force
    }
}

if ($null -ne $failure)
{
    $diagnostics = $stderr_text.Trim()
    Write-Error ("MCP smoke failed: " + $failure.ToString())
    if ($diagnostics.Length -gt 0)
    {
        Write-Error ("MCP stderr:`n" + $diagnostics)
    }
    throw $failure
}
