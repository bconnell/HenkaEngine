[CmdletBinding()]
param(
    [string]$ExecutablePath = "",
    [string]$OutputDirectory = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")
$repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$buildRoot = Get-HenkaBuildRoot -RepositoryRoot $repoRoot
$defaultExecutable = Join-Path $buildRoot "examples\sandbox3d\Debug\henka_sandbox3d.exe"
$executable = if ([string]::IsNullOrWhiteSpace($ExecutablePath)) {
    Resolve-HenkaLocalPath -RepositoryRoot $repoRoot -Path $defaultExecutable
} else {
    Resolve-HenkaLocalPath -RepositoryRoot $repoRoot -Path $ExecutablePath
}
$defaultOutput = Join-Path (Get-HenkaTestTemporaryRoot -RepositoryRoot $repoRoot) "visible-native-modeling"
$outputRoot = if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    Resolve-HenkaLocalPath -RepositoryRoot $repoRoot -Path $defaultOutput
} else {
    Resolve-HenkaLocalPath -RepositoryRoot $repoRoot -Path $OutputDirectory
}
$null = New-HenkaLocalDirectory -RepositoryRoot $repoRoot -Path $outputRoot
$null = Write-HenkaGeneratedRootMarker -RepoRoot $repoRoot -Path $outputRoot `
    -Purpose "visible native modeling test output" -RetentionClass "SCRATCH" -Active $true `
    -CleanupEligible $true -CleanupCondition "the owning modeling validation is terminal and any required output has been classified"
$runtimeDirectory = Join-Path $outputRoot ("runtime-" + [Guid]::NewGuid().ToString("N"))
$runtimeExecutable = Join-Path $runtimeDirectory "henka_sandbox3d.exe"
$stdoutPath = Join-Path $runtimeDirectory "stdout.log"
$stderrPath = Join-Path $runtimeDirectory "stderr.log"
$automationInputPath = Join-Path $runtimeDirectory "automation-input.events"
$assetName = "VisibleModel_" + ([Guid]::NewGuid().ToString("N").Substring(0, 12))
$capturedProcess = $null
$previousAutomationOwned = $env:HENKA_AUTOMATION_INPUT_OWNED
$previousAutomationFile = $env:HENKA_AUTOMATION_INPUT_FILE
$previousAutomationDiagnostics = $env:HENKA_AUTOMATION_DIAGNOSTICS
$automationRecordProgressPattern = 'HENKA_AUTOMATION_DIAGNOSTIC input record=\d+ type='

. (Join-Path $repoRoot "scripts\henka_ui_automation_helpers.ps1")
. (Join-Path $repoRoot "scripts\henka_packaged_scene_objects.ps1")

function Get-LastMatch {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Pattern
    )

    $match = Get-LastLogRegexMatch -Path $Path -Pattern $Pattern
    if ($null -eq $match) {
        throw "The editor did not report the required geometry: $Pattern"
    }
    return $match
}

function Get-SceneObjectsControlTarget {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Id,
        [Parameter(Mandatory = $true)][bool]$ExpectedAssetOpen,
        [Parameter(Mandatory = $true)][PSCustomObject]$SceneObjects,
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight,
        [long]$AfterLogIndex = -1,
        [ValidateRange(0, 30000)][int]$StateWaitTimeoutMilliseconds = 0
    )

    return Get-HenkaSceneObjectsControlClickPoint `
        -Path $Path `
        -Id $Id `
        -ExpectedAssetOpen $ExpectedAssetOpen `
        -SceneObjects $SceneObjects `
        -FramebufferWidth $FramebufferWidth `
        -FramebufferHeight $FramebufferHeight `
        -AfterLogIndex $AfterLogIndex `
        -StateWaitTimeoutMilliseconds $StateWaitTimeoutMilliseconds
}

function Read-SharedLogText {
    param([Parameter(Mandatory = $true)][string]$Path)

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return ""
    }
    $stream = [System.IO.File]::Open(
        $Path,
        [System.IO.FileMode]::Open,
        [System.IO.FileAccess]::Read,
        [System.IO.FileShare]::ReadWrite)
    try {
        $reader = New-Object System.IO.StreamReader($stream)
        try {
            $text = $reader.ReadToEnd()
        }
        finally {
            $reader.Dispose()
        }
    }
    finally {
        $stream.Dispose()
    }
    return $text
}

function Test-ProductFirstFrameReady {
    param([Parameter(Mandatory = $true)][AllowEmptyString()][string]$LogText)

    return [Regex]::IsMatch(
        $LogText,
        '(?m)^HENKA_AUTOMATION_DIAGNOSTIC frame seq=1 phase=render-complete\s*$')
}

function Test-ProductStartupReady {
    param(
        [Parameter(Mandatory = $true)][AllowEmptyString()][string]$LogText,
        [Parameter(Mandatory = $true)][bool]$ProcessAlive
    )

    return $ProcessAlive -and
        $LogText.Contains("Sandbox UI ready:") -and
        (Test-ProductFirstFrameReady -LogText $LogText)
}

function Wait-ProductStartupReady {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)]$CapturedProcess,
        [Parameter(Mandatory = $true)][int]$TimeoutMilliseconds
    )

    if ($TimeoutMilliseconds -le 0) {
        throw "The product-startup readiness hard limit must be positive."
    }

    $watch = [Diagnostics.Stopwatch]::StartNew()
    $uiReady = $false
    $firstFrameReady = $false
    do {
        $logText = Read-SharedLogText -Path $Path
        $uiReady = $logText.Contains("Sandbox UI ready:")
        $firstFrameReady = Test-ProductFirstFrameReady -LogText $logText
        $processAlive = -not $CapturedProcess.Process.HasExited
        if (Test-ProductStartupReady -LogText $logText -ProcessAlive:$processAlive) {
            $watch.Stop()
            return [pscustomobject]@{
                Satisfied = $true
                UiReady = $true
                FirstFrameReady = $true
                ProcessAlive = $processAlive
                ElapsedMilliseconds = [int]$watch.ElapsedMilliseconds
            }
        }
        if (-not $processAlive -or
            $watch.ElapsedMilliseconds -ge $TimeoutMilliseconds) {
            break
        }
        Start-Sleep -Milliseconds 50
    } while ($true)

    $watch.Stop()
    return [pscustomobject]@{
        Satisfied = $false
        UiReady = $uiReady
        FirstFrameReady = $firstFrameReady
        ProcessAlive = -not $CapturedProcess.Process.HasExited
        ElapsedMilliseconds = [int]$watch.ElapsedMilliseconds
    }
}

function Get-LogMatchCount {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Pattern
    )

    return [Regex]::Matches(
        (Read-SharedLogText -Path $Path),
        $Pattern).Count
}

function Wait-LogMatchCountIncrease {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][int]$InitialCount,
        [Parameter(Mandatory = $true)][string]$Pattern,
        [Parameter(Mandatory = $true)][int]$TimeoutMilliseconds
    )

    $deadline = [DateTime]::UtcNow.AddMilliseconds($TimeoutMilliseconds)
    do {
        if ((Get-LogMatchCount -Path $Path -Pattern $Pattern) -gt $InitialCount) {
            return $true
        }
        Start-Sleep -Milliseconds 50
    } while ([DateTime]::UtcNow -lt $deadline)
    return $false
}

function Get-HenkaProgressWaitDecision {
    param(
        [Parameter(Mandatory = $true)][int]$ElapsedMilliseconds,
        [Parameter(Mandatory = $true)][int]$MillisecondsSinceProgress,
        [Parameter(Mandatory = $true)][bool]$TargetObserved,
        [Parameter(Mandatory = $true)][int]$MaximumTimeoutMilliseconds,
        [Parameter(Mandatory = $true)][int]$NoProgressTimeoutMilliseconds
    )

    if ($ElapsedMilliseconds -lt 0 -or
        $MillisecondsSinceProgress -lt 0 -or
        $MaximumTimeoutMilliseconds -le 0 -or
        $NoProgressTimeoutMilliseconds -le 0 -or
        $NoProgressTimeoutMilliseconds -gt $MaximumTimeoutMilliseconds) {
        throw "The bounded Henka progress-wait limits were invalid."
    }
    if ($ElapsedMilliseconds -ge $MaximumTimeoutMilliseconds) {
        return "timed-out"
    }
    if ($TargetObserved) {
        return "ready"
    }
    if ($MillisecondsSinceProgress -ge $NoProgressTimeoutMilliseconds) {
        return "stalled"
    }
    return "continue"
}

function Wait-LogMatchCountIncreaseWithProgress {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][int]$InitialCount,
        [Parameter(Mandatory = $true)][string]$Pattern,
        [Parameter(Mandatory = $true)][int]$InitialProgressCount,
        [Parameter(Mandatory = $true)][string]$ProgressPattern,
        [int]$MaximumTimeoutMilliseconds = 30000,
        [int]$NoProgressTimeoutMilliseconds = 10000
    )

    $stopwatch = [System.Diagnostics.Stopwatch]::StartNew()
    $lastProgressCount = $InitialProgressCount
    $lastProgressAtMilliseconds = 0
    while ($true) {
        $text = Read-SharedLogText -Path $Path
        $targetCount = [Regex]::Matches($text, $Pattern).Count
        $progressCount = [Regex]::Matches($text, $ProgressPattern).Count
        $elapsedMilliseconds = [int]$stopwatch.ElapsedMilliseconds
        if ($progressCount -gt $lastProgressCount) {
            $lastProgressCount = $progressCount
            $lastProgressAtMilliseconds = $elapsedMilliseconds
        }
        $decision = Get-HenkaProgressWaitDecision `
            -ElapsedMilliseconds $elapsedMilliseconds `
            -MillisecondsSinceProgress ($elapsedMilliseconds - $lastProgressAtMilliseconds) `
            -TargetObserved:($targetCount -gt $InitialCount) `
            -MaximumTimeoutMilliseconds $MaximumTimeoutMilliseconds `
            -NoProgressTimeoutMilliseconds $NoProgressTimeoutMilliseconds

        if ($decision -ne "continue") {
            return [pscustomobject]@{
                Satisfied = ($decision -eq "ready")
                Decision = $decision
                ElapsedMilliseconds = [int]$stopwatch.ElapsedMilliseconds
                ProgressDelta = [Math]::Max(0, $progressCount - $InitialProgressCount)
                ProgressCount = $progressCount
            }
        }
        Start-Sleep -Milliseconds 100
    }
}

function Wait-VisibleFileContainsWithProgress {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Pattern,
        [Parameter(Mandatory = $true)][int]$InitialCount,
        [Parameter(Mandatory = $true)][int]$InitialProgressCount,
        [Parameter(Mandatory = $true)][string]$ProgressPattern,
        [int]$MaximumTimeoutMilliseconds = 30000,
        [int]$NoProgressTimeoutMilliseconds = 10000
    )

    return Wait-LogMatchCountIncreaseWithProgress `
        -Path $Path `
        -InitialCount $InitialCount `
        -Pattern $Pattern `
        -InitialProgressCount $InitialProgressCount `
        -ProgressPattern $ProgressPattern `
        -MaximumTimeoutMilliseconds $MaximumTimeoutMilliseconds `
        -NoProgressTimeoutMilliseconds $NoProgressTimeoutMilliseconds
}

function Clear-TextField {
    param([Parameter(Mandatory = $true)][string]$EventPath)

    # NativeAsset is the bounded first-run default. Keep enough erases to
    # replace it without queueing dozens of redundant per-frame events on the
    # slowest supported Debug renderer.
    for ($index = 0; $index -lt 16; ++$index) {
        Send-HenkaAutomationEvent -EventPath $EventPath -EventLine "key Backspace down" -SettleMilliseconds 0
        Send-HenkaAutomationEvent -EventPath $EventPath -EventLine "key Backspace up" -SettleMilliseconds 0
    }
}

function Save-ProbeWindowScreenshot {
    param(
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][string]$Path
    )

    Add-Type -AssemblyName System.Drawing
    if (-not ("HenkaVisibleProbeNative" -as [type])) {
        Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

public static class HenkaVisibleProbeNative
{
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT
    {
        public int Left;
        public int Top;
        public int Right;
        public int Bottom;
    }

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool IsWindowVisible(IntPtr hWnd);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool IsIconic(IntPtr hWnd);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint flags);
}
"@
    }

    if (-not [HenkaVisibleProbeNative]::IsWindowVisible($Handle) -or
        [HenkaVisibleProbeNative]::IsIconic($Handle)) {
        throw "The visible authoring probe window is hidden or minimized; no focus change was attempted."
    }
    $rect = New-Object HenkaVisibleProbeNative+RECT
    if (-not [HenkaVisibleProbeNative]::GetWindowRect($Handle, [ref]$rect)) {
        throw "The visible authoring probe window bounds could not be read."
    }
    $width = $rect.Right - $rect.Left
    $height = $rect.Bottom - $rect.Top
    if ($width -le 0 -or $height -le 0) {
        throw "The visible authoring probe window bounds are invalid."
    }
    $bitmap = New-Object System.Drawing.Bitmap -ArgumentList $width, $height
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $deviceContext = $graphics.GetHdc()
        try {
            if (-not [HenkaVisibleProbeNative]::PrintWindow($Handle, $deviceContext, 2)) {
                throw "The visible authoring probe window did not render through background-safe PrintWindow; no focus change was attempted."
            }
        }
        finally {
            $graphics.ReleaseHdc($deviceContext) | Out-Null
        }
        $bitmap.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
    }
    finally {
        $graphics.Dispose()
        $bitmap.Dispose()
    }
}

function Click-LoggedControl {
    param(
        [Parameter(Mandatory = $true)][string]$LogPath,
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][string]$Pattern,
        [Parameter(Mandatory = $true)][string]$XGroup,
        [Parameter(Mandatory = $true)][string]$YGroup,
        [double]$XOffset = 12.0,
        [double]$YOffset = 12.0
    )

    $match = Get-LastMatch -Path $LogPath -Pattern $Pattern
    Send-HenkaAutomationClick `
        -EventPath $EventPath `
        -X ([double]$match.Groups[$XGroup].Value + $XOffset) `
        -Y ([double]$match.Groups[$YGroup].Value + $YOffset)
}

function Test-AssetRetryRowInsidePanel {
    param(
        [Parameter(Mandatory = $true)][double]$PanelX,
        [Parameter(Mandatory = $true)][double]$PanelY,
        [Parameter(Mandatory = $true)][double]$PanelWidth,
        [Parameter(Mandatory = $true)][double]$PanelHeight,
        [Parameter(Mandatory = $true)][double]$RowX,
        [Parameter(Mandatory = $true)][double]$RowY,
        [Parameter(Mandatory = $true)][double]$NameWidth,
        [Parameter(Mandatory = $true)][double]$RetryX,
        [Parameter(Mandatory = $true)][double]$RetryY,
        [Parameter(Mandatory = $true)][double]$RetryWidth,
        [double]$MinimumPanelWidth = 332.0,
        [double]$MinimumRetryWidth = 64.0,
        [double]$Tolerance = 0.1
    )

    $panelRight = $PanelX + $PanelWidth
    $panelBottom = $PanelY + $PanelHeight
    return $PanelWidth -ge $MinimumPanelWidth -and
        $NameWidth -gt 0.0 -and
        $RetryWidth -ge $MinimumRetryWidth -and
        $RowX -ge ($PanelX - $Tolerance) -and
        ($RowY + 26.0) -le ($panelBottom + $Tolerance) -and
        $RetryX -ge ($RowX + $NameWidth) -and
        $RetryY -ge ($PanelY - $Tolerance) -and
        ($RetryY + 24.0) -le ($panelBottom + $Tolerance) -and
        ($RetryX + $RetryWidth) -le ($panelRight + $Tolerance)
}

function Invoke-VisibleFaceExtrude {
    param(
        [Parameter(Mandatory = $true)][string]$Pattern,
        [Parameter(Mandatory = $true)][string]$XGroup,
        [Parameter(Mandatory = $true)][string]$YGroup,
        [Parameter(Mandatory = $true)][string]$FailureMessage
    )

    $previewPattern = 'Native authoring face extrude preview:.*result=success\b'
    $commitPattern = 'Native authoring face extrude request:.*result=success\b'
    $previewCount = Get-LogMatchCount -Path $stdoutPath -Pattern $previewPattern
    Click-LoggedControl `
        -LogPath $stdoutPath `
        -EventPath $automationInputPath `
        -Pattern $Pattern `
        -XGroup $XGroup -YGroup $YGroup
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $previewCount `
            -Pattern $previewPattern `
            -TimeoutMilliseconds 5000)) {
        throw $FailureMessage
    }
    $commitCount = Get-LogMatchCount -Path $stdoutPath -Pattern $commitPattern
    Send-HenkaAutomationKey -EventPath $automationInputPath -KeyName "Enter"
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $commitCount `
            -Pattern $commitPattern `
            -TimeoutMilliseconds 5000)) {
        throw $FailureMessage
    }
}

function Ensure-VisibleDetailsAuthoringControl {
    param(
        [Parameter(Mandatory = $true)][string]$ObjectName,
        [string]$ControlPattern = "",
        [string]$ControlDescription = "face-edit controls",
        [int]$InitialMatchCount = -1,
        [ValidateRange(1, 64)][int]$MaximumScrollSteps = 48
    )

    $targetPattern = $ControlPattern
    if ([string]::IsNullOrWhiteSpace($targetPattern)) {
        $targetPattern = 'Native authoring face edit tools: name=(?<name>' +
            [Regex]::Escape($ObjectName) +
            ') extrude_x=(?<x>[-0-9.]+) inset_x=(?<inset>[-0-9.]+) y=(?<y>[-0-9.]+) width='
    }
    if (([Regex]::new($targetPattern).GetGroupNames() -notcontains "name") -or
        ([Regex]::new($targetPattern).GetGroupNames() -notcontains "y")) {
        throw "The $ControlDescription geometry pattern must expose named name and y captures."
    }
    $scrollPattern = 'HENKA_AUTOMATION_DIAGNOSTIC details-scroll frame=\d+ point=\((?<pointX>[-0-9.]+),(?<pointY>[-0-9.]+)\) content=(?<content>[-0-9.]+) viewport=(?<viewport>[-0-9.]+) delta=(?<delta>[-0-9.]+) offset=(?<before>[-0-9.]+)->(?<after>[-0-9.]+) handled=(?<handled>[01]) authored=(?<authored>[01]) document=\d+'
    $workspacePattern = 'Workspace UI geometry: .*details=(?<x>[-0-9.]+),(?<y>[-0-9.]+),(?<width>[-0-9.]+),(?<height>[-0-9.]+)\.'
    $workspace = Get-LastMatch -Path $stdoutPath -Pattern $workspacePattern
    $scrollX = [double]::Parse($workspace.Groups["x"].Value, [Globalization.CultureInfo]::InvariantCulture) +
        [double]::Parse($workspace.Groups["width"].Value, [Globalization.CultureInfo]::InvariantCulture) * 0.5
    $scrollY = [double]::Parse($workspace.Groups["y"].Value, [Globalization.CultureInfo]::InvariantCulture) +
        [double]::Parse($workspace.Groups["height"].Value, [Globalization.CultureInfo]::InvariantCulture) * 0.5

    if ($scrollX -lt 0.0 -or $scrollY -lt 0.0) {
        throw "The product-reported Object Details viewport was invalid for face-edit navigation."
    }

    $lastContentHeight = 0.0
    $lastViewportHeight = 0.0
    $lastOffset = 0.0
    $maximumOffsetObserved = 0.0
    $furthestOffsetObserved = 0.0
    if ($InitialMatchCount -lt 0) {
        $InitialMatchCount = Get-LogMatchCount -Path $stdoutPath -Pattern $targetPattern
    }
    $currentMatchCount = Get-LogMatchCount -Path $stdoutPath -Pattern $targetPattern
    if ($currentMatchCount -gt $InitialMatchCount) {
        $target = Get-LastMatch -Path $stdoutPath -Pattern $targetPattern
        if ($target.Groups["name"].Success -and
            $target.Groups["name"].Value -ceq $ObjectName) {
            Write-Host ("[pass] The product reported fresh {0} geometry for {1} at y={2}." -f
                $ControlDescription,
                $ObjectName,
                $target.Groups["y"].Value)
            return $target
        }
    }
    foreach ($wheelDelta in @(-1.0, 1.0)) {
        for ($attempt = 0; $attempt -lt $MaximumScrollSteps; ++$attempt) {
            $scrollCount = Get-LogMatchCount -Path $stdoutPath -Pattern $scrollPattern
            $targetCount = Get-LogMatchCount -Path $stdoutPath -Pattern $targetPattern
            Send-HenkaAutomationScroll `
                -EventPath $automationInputPath `
                -X $scrollX `
                -Y $scrollY `
                -WheelDelta $wheelDelta

            if (-not (Wait-LogMatchCountIncrease `
                    -Path $stdoutPath `
                    -InitialCount $scrollCount `
                    -Pattern $scrollPattern `
                    -TimeoutMilliseconds 1500)) {
                throw "The product did not report consumption of the Object Details scroll input."
            }

            $scroll = Get-LastMatch -Path $stdoutPath -Pattern $scrollPattern
            if ($scroll.Groups["handled"].Value -ne "1") {
                throw "Object Details did not own the face-edit navigation scroll input."
            }

            $offsetBefore = [double]::Parse(
                $scroll.Groups["before"].Value,
                [Globalization.CultureInfo]::InvariantCulture)
            $offsetAfter = [double]::Parse(
                $scroll.Groups["after"].Value,
                [Globalization.CultureInfo]::InvariantCulture)
            $lastContentHeight = [double]::Parse(
                $scroll.Groups["content"].Value,
                [Globalization.CultureInfo]::InvariantCulture)
            $lastViewportHeight = [double]::Parse(
                $scroll.Groups["viewport"].Value,
                [Globalization.CultureInfo]::InvariantCulture)
            $lastOffset = $offsetAfter
            $maximumOffsetObserved = [Math]::Max(
                $maximumOffsetObserved,
                [Math]::Max(0.0, $lastContentHeight - $lastViewportHeight))
            $furthestOffsetObserved = [Math]::Max($furthestOffsetObserved, $lastOffset)
            if ([Math]::Abs($offsetAfter - $offsetBefore) -le 0.25) {
                break
            }

            if (Wait-LogMatchCountIncrease `
                    -Path $stdoutPath `
                    -InitialCount $targetCount `
                    -Pattern $targetPattern `
                    -TimeoutMilliseconds 1000) {
                $target = Get-LastMatch -Path $stdoutPath -Pattern $targetPattern
                if ($target.Groups["name"].Success -and
                    $target.Groups["name"].Value -ceq $ObjectName -and
                    [Math]::Abs($offsetAfter - $offsetBefore) -gt 0.25) {
                    $reachMessage = ("[pass] Object Details scroll changed offset {0:F1}->{1:F1}; " +
                        "the product reported fresh {2} geometry for {3} at y={4}.") -f
                        $offsetBefore,
                        $offsetAfter,
                        $ControlDescription,
                        $ObjectName,
                        $target.Groups["y"].Value
                    Write-Host $reachMessage
                    return $target
                }
            }

            $maximumOffset = [Math]::Max(0.0, $lastContentHeight - $lastViewportHeight)
            if (($wheelDelta -lt 0.0 -and $lastOffset -ge ($maximumOffset - 0.25)) -or
                ($wheelDelta -gt 0.0 -and $lastOffset -le 0.25)) {
                break
            }
        }
    }

    throw ("The {0} did not become visible after bounded real Object Details scrolling " +
        "(content={1:F1}, viewport={2:F1}, last_offset={3:F1}, furthest_offset={4:F1}, " +
        "largest_reported_max_offset={5:F1}, max_steps_per_direction={6}).") -f
        $ControlDescription,
        $lastContentHeight,
        $lastViewportHeight,
        $lastOffset,
        $furthestOffsetObserved,
        $maximumOffsetObserved,
        $MaximumScrollSteps
}

function Wait-AssetTransition {
    param(
        [Parameter(Mandatory = $true)][string]$LogPath,
        [Parameter(Mandatory = $true)][string]$Action,
        [Parameter(Mandatory = $true)][int]$PartCount,
        [switch]$ReturnMatch
    )

    $pattern = "Native asset document: name=$([Regex]::Escape($assetName)) action=$Action parts=$PartCount\."
    if (-not (Wait-FileContains -Path $LogPath -Pattern $pattern -TimeoutMilliseconds 15000)) {
        throw "The editor did not report the native asset transition: $Action/$PartCount."
    }
    if ($ReturnMatch) {
        $transitionMatch = Get-LastLogRegexMatch -Path $LogPath -Pattern $pattern
        if ($null -eq $transitionMatch) {
            throw "The native asset transition disappeared before its product-log position could be captured: $Action/$PartCount."
        }
        return [PSCustomObject]@{
            LogIndex = [long]$transitionMatch.Index
            Text = $transitionMatch.Value
        }
    }
}

function Wait-AssetNameInput {
    param(
        [Parameter(Mandatory = $true)][string]$LogPath,
        [Parameter(Mandatory = $true)][string]$Name
    )

    $pattern = "Native authoring asset name accepted: value=$([Regex]::Escape($Name))\."
    if (-not (Wait-FileContains -Path $LogPath -Pattern $pattern -TimeoutMilliseconds 60000)) {
        throw "The editor did not report the requested native asset name was accepted."
    }
}

try {
    $slowProgressDecision = Get-HenkaProgressWaitDecision `
        -ElapsedMilliseconds 6000 `
        -MillisecondsSinceProgress 250 `
        -TargetObserved:$false `
        -MaximumTimeoutMilliseconds 30000 `
        -NoProgressTimeoutMilliseconds 10000
    if ($slowProgressDecision -ne "continue") {
        throw "The progress-aware UI wait rejected an active application after the legacy five-second threshold."
    }
    $progressCompletionDecision = Get-HenkaProgressWaitDecision `
        -ElapsedMilliseconds 16000 `
        -MillisecondsSinceProgress 0 `
        -TargetObserved:$true `
        -MaximumTimeoutMilliseconds 30000 `
        -NoProgressTimeoutMilliseconds 10000
    if ($progressCompletionDecision -ne "ready") {
        throw "The progress-aware UI wait did not accept the requested application state after slow progress."
    }
    $noProgressDecision = Get-HenkaProgressWaitDecision `
        -ElapsedMilliseconds 15000 `
        -MillisecondsSinceProgress 10000 `
        -TargetObserved:$false `
        -MaximumTimeoutMilliseconds 30000 `
        -NoProgressTimeoutMilliseconds 10000
    if ($noProgressDecision -ne "stalled") {
        throw "The progress-aware UI wait failed to reject a stalled application before its hard limit."
    }
    $hardLimitDecision = Get-HenkaProgressWaitDecision `
        -ElapsedMilliseconds 30000 `
        -MillisecondsSinceProgress 0 `
        -TargetObserved:$false `
        -MaximumTimeoutMilliseconds 30000 `
        -NoProgressTimeoutMilliseconds 10000
    if ($hardLimitDecision -ne "timed-out") {
        throw "The progress-aware UI wait exceeded its absolute hard limit while progress continued."
    }
    $unrelatedProgressLog = [System.Text.StringBuilder]::new()
    $legacyFrameProgressPattern = 'Native authoring source row: name='
    $legacyProgressCount = 0
    $operationProgressCount = 0
    $legacyLastProgressAt = 0
    $operationLastProgressAt = 0
    $legacyDecision = "continue"
    $operationDecision = "continue"
    for ($elapsed = 1000; $elapsed -le 12000; $elapsed += 1000) {
        [void]$unrelatedProgressLog.AppendLine(
            "HENKA_AUTOMATION_DIAGNOSTIC frame seq=$($elapsed * 6) phase=render-complete")
        [void]$unrelatedProgressLog.AppendLine(
            'Native authoring source row: name=Giraffe source=assets/giraffe.glb.')
        $unrelatedProgressText = $unrelatedProgressLog.ToString()
        $nextLegacyProgressCount =
            [Regex]::Matches($unrelatedProgressText, $legacyFrameProgressPattern).Count
        $nextOperationProgressCount =
            [Regex]::Matches($unrelatedProgressText, $automationRecordProgressPattern).Count
        if ($nextLegacyProgressCount -gt $legacyProgressCount) {
            $legacyLastProgressAt = $elapsed
        }
        if ($nextOperationProgressCount -gt $operationProgressCount) {
            $operationLastProgressAt = $elapsed
        }
        $legacyProgressCount = $nextLegacyProgressCount
        $operationProgressCount = $nextOperationProgressCount
        $legacyDecision = Get-HenkaProgressWaitDecision `
            -ElapsedMilliseconds $elapsed `
            -MillisecondsSinceProgress ($elapsed - $legacyLastProgressAt) `
            -TargetObserved:$false `
            -MaximumTimeoutMilliseconds 30000 `
            -NoProgressTimeoutMilliseconds 10000
        $operationDecision = Get-HenkaProgressWaitDecision `
            -ElapsedMilliseconds $elapsed `
            -MillisecondsSinceProgress ($elapsed - $operationLastProgressAt) `
            -TargetObserved:$false `
            -MaximumTimeoutMilliseconds 30000 `
            -NoProgressTimeoutMilliseconds 10000
        if ($operationDecision -ne "continue") {
            break
        }
    }
    if ($legacyProgressCount -ne 10 -or $legacyDecision -ne "continue") {
        throw "The unrelated-progress negative control did not reproduce the old heartbeat-masked wait."
    }
    if ($operationProgressCount -ne 0 -or $operationDecision -ne "stalled") {
        throw "Repeated unrelated frame/source-row heartbeats kept the active UI operation alive."
    }
    $consumedInputRecord =
        'HENKA_AUTOMATION_DIAGNOSTIC input record=181 type=button-up button=left release_consumed=1'
    if ([Regex]::Matches($consumedInputRecord, $automationRecordProgressPattern).Count -ne 1) {
        throw "A product-consumed automation input record was not recognized as operation progress."
    }
    if (-not (Get-Command -Name Test-ProductFirstFrameReady -ErrorAction SilentlyContinue)) {
        throw "The visible workflow is missing an exact first-product-frame readiness predicate."
    }
    if (-not (Get-Command -Name Test-ProductStartupReady -ErrorAction SilentlyContinue)) {
        throw "Startup readiness must reject a completed-frame marker from an exited product process."
    }
    $uiReadyBeforeRender = @(
        "Sandbox UI ready: Standard mode, framebuffer 1280x720."
        "HENKA_AUTOMATION_DIAGNOSTIC frame seq=1 phase=render-begin"
    ) -join "`n"
    $unrelatedLaterFrame = @(
        "Sandbox UI ready: Standard mode, framebuffer 1280x720."
        "HENKA_AUTOMATION_DIAGNOSTIC frame seq=2 phase=render-complete"
    ) -join "`n"
    $firstFrameComplete = @(
        "Sandbox UI ready: Standard mode, framebuffer 1280x720."
        "HENKA_AUTOMATION_DIAGNOSTIC frame seq=1 phase=render-complete"
    ) -join "`n"
    if ((Test-ProductFirstFrameReady -LogText $uiReadyBeforeRender) -or
        (Test-ProductFirstFrameReady -LogText $unrelatedLaterFrame) -or
        -not (Test-ProductFirstFrameReady -LogText $firstFrameComplete)) {
        throw "Startup readiness must require completion of the product's actual first rendered frame, not UI setup or a later-frame heartbeat."
    }
    if (-not (Test-ProductStartupReady -LogText $firstFrameComplete -ProcessAlive:$true) -or
        (Test-ProductStartupReady -LogText $firstFrameComplete -ProcessAlive:$false)) {
        throw "Product startup readiness must require both the first rendered frame and a still-live process."
    }
    Write-Output "[pass] Progress-aware UI waits accept consumed input progress, reject unrelated frame heartbeats, detect stalls, and enforce the hard limit."
    Write-Output "[pass] Startup readiness requires the actual first completed product render; UI setup and unrelated later frames do not satisfy it."

    $interactionToolsPath = Join-Path $repoRoot "examples\sandbox3d\interaction_tools.h"
    $sandboxSourcePath = Join-Path $repoRoot "examples\sandbox3d\main.c"
    $interactionToolsText = [System.IO.File]::ReadAllText($interactionToolsPath)
    $sandboxSourceText = [System.IO.File]::ReadAllText($sandboxSourcePath)
    if ($interactionToolsText -notmatch '(?m)^#define SANDBOX3D_AUTHORING_TOPOLOGY_OVERLAY_DEFAULT false\s*$') {
        throw "The topology diagnostic overlay must be disabled by default."
    }
    if ($sandboxSourceText -match 'static bool authoring_topology_overlay_enabled') {
        throw "The topology diagnostic overlay state must be owned by the editor session."
    }
    if ($sandboxSourceText -notmatch 'bool authoring_topology_overlay_enabled;') {
        throw "The editor session is missing topology diagnostic overlay state."
    }
    if ($sandboxSourceText -notmatch '&state->authoring_topology_overlay_enabled') {
        throw "The topology overlay control is not bound to editor session state."
    }
    if ($sandboxSourceText -notmatch '(?s)if\s*\(\s*state->authoring_topology_overlay_enabled\s*&&\s*sandbox3d_build_authoring_cage') {
        throw "The full authored cage must be gated by the explicit topology overlay."
    }
    if ($sandboxSourceText -match 'selection_mode\s*==\s*SANDBOX3D_AUTHORING_SELECTION_VERTEX\s*\|\|\s*point->loose\s*\|\|\s*state->authoring_topology_overlay_enabled') {
        throw "Default Edit mode must not expose every vertex marker."
    }
    if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) {
        throw "The Sandbox3D executable was not found: $executable"
    }

    New-Item -ItemType Directory -Path $runtimeDirectory -Force | Out-Null
    Copy-Item -LiteralPath $executable -Destination $runtimeExecutable
    Copy-Item `
        -LiteralPath (Join-Path (Split-Path -Parent $executable) "assets") `
        -Destination (Join-Path $runtimeDirectory "assets") `
        -Recurse
    $softwareOpenGLRoot = [string]$env:HENKA_CI_SOFTWARE_OPENGL_ROOT
    if (-not [string]::IsNullOrWhiteSpace($softwareOpenGLRoot)) {
        $softwareOpenGLInstaller = Join-Path $repoRoot "scripts\install_windows_software_opengl.ps1"
        & powershell.exe -NoProfile -File $softwareOpenGLInstaller `
            -SourceDirectory $softwareOpenGLRoot -TargetDirectory $runtimeDirectory
        if ($LASTEXITCODE -ne 0) {
            throw "The CI-only OpenGL runtime could not be installed into the visible modeling runtime."
        }
    }
    New-Item -ItemType File -Path $automationInputPath -Force | Out-Null

    $env:HENKA_AUTOMATION_INPUT_OWNED = "1"
    $env:HENKA_AUTOMATION_INPUT_FILE = $automationInputPath
    $env:HENKA_AUTOMATION_DIAGNOSTICS = "1"
    # This gate uses the explicit engineering gallery so its manager-owned
    # texture fixture is available; default-scene cleanliness is independently
    # asserted by the packaged startup gate.
    # This is the bounded exception for the real visible-authoring gate:
    # PrintWindow and the native UI interaction proof require a visible,
    # non-minimized render surface. Ordinary automated validation keeps
    # the shared default minimized/background-safe policy.
    $capturedProcess = Start-HenkaCapturedProcess `
        -FilePath $runtimeExecutable `
        -Arguments @('--primitive-gallery') `
        -WorkingDirectory $runtimeDirectory `
        -StdoutPath $stdoutPath `
        -StderrPath $stderrPath `
        -StartMinimized:$false `
        -StartOffscreenWithoutActivation

    # Debug OpenGL startup on slower integrated GPUs can finish engine
    # creation near the existing timeout and still need a bounded first frame
    # to publish the UI geometry report. Keep this bounded, but do not turn a
    # slow renderer startup into a false harness failure.
    $startupReadiness = Wait-ProductStartupReady `
        -Path $stdoutPath `
        -CapturedProcess $capturedProcess `
        -TimeoutMilliseconds 60000
    if (-not $startupReadiness.Satisfied) {
        $startupDiagnostics = ((Read-HenkaSharedText -Path $stdoutPath) + "`n" +
            (Read-HenkaSharedText -Path $stderrPath)).Trim()
        $startupDiagnostics = $startupDiagnostics -replace "\s+", " "
        if ($startupDiagnostics.Length -gt 2048) {
            $startupDiagnostics = $startupDiagnostics.Substring($startupDiagnostics.Length - 2048)
        }
        throw ("The editor did not complete product startup readiness " +
            "(ui_ready={0}, first_frame_ready={1}, elapsed_ms={2}, process_alive={3}). " -f
            $startupReadiness.UiReady,
            $startupReadiness.FirstFrameReady,
            $startupReadiness.ElapsedMilliseconds,
            $startupReadiness.ProcessAlive) +
            "Startup diagnostics: $startupDiagnostics"
    }
    Write-Output ("[pass] Product startup readiness required Sandbox UI setup and the actual first rendered frame " +
        "(elapsed_ms={0})." -f $startupReadiness.ElapsedMilliseconds)

    if (-not (Wait-FileContains `
            -Path $stdoutPath `
            -Pattern 'Primitive gallery contract: textured_cube=1 missing_texture=1 showcase_entities=0 renderer_reference_subjects=0\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The visible authoring workflow did not verify its required lightweight primitive-gallery scene contract."
    }

    if (-not (Wait-FileContains `
            -Path $stdoutPath `
            -Pattern 'Textured Cube: Near the center, shows a cube using a texture material\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The native modeling and texture-picker workflow did not start from the explicit engineering gallery fixture."
    }

    $sceneGeometry = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern 'Workspace UI geometry: .*scene_objects=(?<x>[-0-9.]+),(?<y>[-0-9.]+),(?<width>[-0-9.]+),(?<height>[-0-9.]+) '
    $panelX = [double]::Parse($sceneGeometry.Groups["x"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $panelY = [double]::Parse($sceneGeometry.Groups["y"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $panelWidth = [double]::Parse($sceneGeometry.Groups["width"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $panelHeight = [double]::Parse($sceneGeometry.Groups["height"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $framebufferGeometry = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern '^Sandbox UI ready: .*framebuffer (?<width>\d+)x(?<height>\d+),'
    $framebufferWidth = [int]::Parse($framebufferGeometry.Groups["width"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $framebufferHeight = [int]::Parse($framebufferGeometry.Groups["height"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $sceneObjectsPanel = [PSCustomObject]@{
        X = $panelX
        Y = $panelY
        Width = $panelWidth
        Height = $panelHeight
    }

    # Exercise the real Utility > Assets fallback-recovery surface before the
    # modeling workflow mutates the scene. The geometry contract rejects the
    # former off-panel detail action as a deliberate negative control.
    if (Test-AssetRetryRowInsidePanel `
            -PanelX 0.0 -PanelY 0.0 -PanelWidth 320.0 -PanelHeight 228.0 `
            -RowX 14.0 -RowY 430.0 -NameWidth 150.0 `
            -RetryX 240.0 -RetryY 430.0 -RetryWidth 56.0 `
            -MinimumPanelWidth 0.0) {
        throw "The Asset Browser Retry geometry validator accepted an off-panel negative control."
    }
    Write-Output "[pass] Asset Browser Retry geometry negative control rejected an off-panel action."
    if (Test-AssetRetryRowInsidePanel `
            -PanelX 0.0 -PanelY 0.0 -PanelWidth 332.0 -PanelHeight 228.0 `
            -RowX 14.0 -RowY 100.0 -NameWidth 242.0 `
            -RetryX 262.0 -RetryY 101.0 -RetryWidth 56.0) {
        throw "The Asset Browser Retry geometry validator accepted a button too narrow to show its complete caption."
    }
    Write-Output "[pass] Retry geometry rejects a clipped caption-width negative control."
    if (-not (Test-AssetRetryRowInsidePanel `
            -PanelX 0.0 -PanelY 0.0 -PanelWidth 332.0 -PanelHeight 228.0 `
            -RowX 14.0 -RowY 100.0 -NameWidth 234.0 `
            -RetryX 262.0 -RetryY 101.0 -RetryWidth 64.0)) {
        throw "The Asset Browser Retry geometry validator rejected the supported 332px panel with a fully readable Retry caption."
    }
    if (Test-AssetRetryRowInsidePanel `
            -PanelX 0.0 -PanelY 0.0 -PanelWidth 332.0 -PanelHeight 228.0 `
            -RowX 14.0 -RowY 100.0 -NameWidth 250.0 `
            -RetryX 262.0 -RetryY 101.0 -RetryWidth 64.0) {
        throw "The Asset Browser Retry geometry validator accepted overlapping name and Retry controls."
    }
    if (Test-AssetRetryRowInsidePanel `
            -PanelX 0.0 -PanelY 0.0 -PanelWidth 120.0 -PanelHeight 228.0 `
            -RowX 14.0 -RowY 100.0 -NameWidth 42.0 `
            -RetryX 62.0 -RetryY 101.0 -RetryWidth 64.0) {
        throw "The Asset Browser Retry geometry validator accepted an unsupported undersized panel."
    }
    Write-Output "[pass] Retry layout accepts the supported minimum width and rejects name overlap and undersized panels."

    $utilityGeometry = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern 'Workspace UI geometry: .*utility=(?<x>[-0-9.]+),(?<y>[-0-9.]+),(?<width>[-0-9.]+),(?<height>[-0-9.]+) '
    $utilityX = [double]::Parse($utilityGeometry.Groups["x"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $utilityY = [double]::Parse($utilityGeometry.Groups["y"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $utilityWidth = [double]::Parse($utilityGeometry.Groups["width"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $utilityHeight = [double]::Parse($utilityGeometry.Groups["height"].Value, [Globalization.CultureInfo]::InvariantCulture)
    if ($utilityWidth -lt 332.0) {
        throw "The live Asset Browser Utility panel is narrower than its supported 332px minimum."
    }
    $utilityAssetTab = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern 'Utility Assets tab: x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=(?<width>[-0-9.]+) height=24\.0\.'
    $assetNavigationPattern =
        'Asset Browser layout: type=Textures page=(?<page>[1-9]\d*)/(?<pageCount>[1-9]\d*) panel=(?<panelX>[-0-9.]+),(?<panelY>[-0-9.]+),(?<panelWidth>[-0-9.]+),(?<panelHeight>[-0-9.]+) row_start=(?<rowStart>[-0-9.]+) navigation_x=(?<nextX>[-0-9.]+) navigation_y=(?<navigationY>[-0-9.]+) navigation_next_enabled=(?<nextEnabled>[01]) rows=(?<rows>\d+)\.'
    $emptyAssetPageReport = 'Asset Browser layout: type=Textures page=0/0 panel=832.0,442.9,432.0,261.1 row_start=646.9 navigation_x=975.0 navigation_y=668.0 navigation_next_enabled=0 rows=0.'
    $validAssetPageReport = 'Asset Browser layout: type=Textures page=1/9 panel=832.0,442.9,432.0,261.1 row_start=558.9 navigation_x=975.0 navigation_y=668.0 navigation_next_enabled=1 rows=2.'
    if ([Regex]::IsMatch($emptyAssetPageReport, $assetNavigationPattern) -or
        -not [Regex]::IsMatch($validAssetPageReport, $assetNavigationPattern)) {
        throw "The Asset Browser readiness predicate must reject an empty 0/0 layout and accept a populated bounded page."
    }
    Write-Output "[pass] Asset Browser readiness rejects the empty 0/0 view and requires a populated page."
    $fallbackRowPattern =
        'Asset Browser row: path=assets/textures/missing_texture\.png x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) name_width=(?<nameWidth>[-0-9.]+) retry=1 retry_x=(?<retryX>[-0-9.]+) retry_y=(?<retryY>[-0-9.]+) retry_width=(?<retryWidth>[-0-9.]+) retry_height=24\.0\.'
    $assetTabClickCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern $assetNavigationPattern
    $assetTabProgressCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern $automationRecordProgressPattern
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$utilityAssetTab.Groups["x"].Value + ([double]$utilityAssetTab.Groups["width"].Value * 0.5)) `
        -Y ([double]$utilityAssetTab.Groups["y"].Value + 12.0)
    $assetTabWait = Wait-LogMatchCountIncreaseWithProgress `
            -Path $stdoutPath `
            -InitialCount $assetTabClickCount `
            -Pattern $assetNavigationPattern `
            -InitialProgressCount $assetTabProgressCount `
            -ProgressPattern $automationRecordProgressPattern
    if (-not $assetTabWait.Satisfied) {
        $assetProcessAlive = $null -ne $capturedProcess -and -not $capturedProcess.Process.HasExited
        $automationDiagnosticsText = (Read-HenkaSharedText -Path $stdoutPath) + "`n" +
            (Read-HenkaSharedText -Path $stderrPath)
        $automationDiagnostics = @($automationDiagnosticsText -split "\r?\n" |
            Where-Object { $_ -match 'HENKA_AUTOMATION_DIAGNOSTIC|Asset Browser layout:' } |
            Select-Object -Last 48)
        $automationDiagnosticsText = ($automationDiagnostics -join "`n").Trim()
        if ([string]::IsNullOrWhiteSpace($automationDiagnosticsText)) {
            $automationDiagnosticsText = "(product emitted no automation-boundary diagnostics)"
        }
        if ($automationDiagnosticsText.Length -gt 6000) {
            $automationDiagnosticsText = $automationDiagnosticsText.Substring(
                $automationDiagnosticsText.Length - 6000)
        }
        throw ("The real Utility Assets tab did not expose its current bounded asset page " +
            "(wait={0}, elapsed_ms={1}, consumed_automation_records=+{2}, process_alive={3})." -f
            $assetTabWait.Decision,
            $assetTabWait.ElapsedMilliseconds,
            $assetTabWait.ProgressDelta,
            $assetProcessAlive) + "`nRecent product diagnostics:`n" + $automationDiagnosticsText
    }
    $assetTransitionTrace = @(
        (Read-SharedLogText -Path $stdoutPath) -split "\r?\n" |
            Where-Object {
                $_ -match '^HENKA_AUTOMATION_DIAGNOSTIC (frame|input|utility|assets) ' -or
                $_ -match '^Asset Browser layout:'
            } |
            Select-Object -Last 32
    )
    if ($assetTransitionTrace.Count -gt 0) {
        Write-Output "[diagnostic] Product-process Utility-to-Assets trace (bounded to the latest 32 records):"
        $assetTransitionTrace | ForEach-Object { Write-Output "  $_" }
    }

    $fallbackRow = $null
    for ($assetPageAttempt = 0; $assetPageAttempt -lt 64 -and $null -eq $fallbackRow; ++$assetPageAttempt) {
        $fallbackMatches = [Regex]::Matches((Read-SharedLogText -Path $stdoutPath), $fallbackRowPattern)
        if ($fallbackMatches.Count -gt 0) {
            $fallbackRow = $fallbackMatches[$fallbackMatches.Count - 1]
            break
        }
        $page = Get-LastMatch -Path $stdoutPath -Pattern $assetNavigationPattern
        if ($page.Groups["nextEnabled"].Value -ne "1") {
            break
        }
        $beforePage = [int]$page.Groups["page"].Value
        $expectedPage = $beforePage + 1
        $expectedAssetPagePattern = $assetNavigationPattern.Replace(
            '(?<page>[1-9]\d*)',
            "(?<page>$expectedPage)")
        $pageReportCount = Get-LogMatchCount -Path $stdoutPath -Pattern $expectedAssetPagePattern
        $pageProgressCount = Get-LogMatchCount -Path $stdoutPath -Pattern $automationRecordProgressPattern
        Send-HenkaAutomationClick `
            -EventPath $automationInputPath `
            -X ([double]$page.Groups["nextX"].Value) `
            -Y ([double]$page.Groups["navigationY"].Value + 12.0)
        $pageWait = Wait-LogMatchCountIncreaseWithProgress `
                -Path $stdoutPath `
                -InitialCount $pageReportCount `
                -Pattern $expectedAssetPagePattern `
                -InitialProgressCount $pageProgressCount `
                -ProgressPattern $automationRecordProgressPattern
        if (-not $pageWait.Satisfied) {
            throw ("The in-panel Asset Browser Next control did not publish another page " +
                "(wait={0}, elapsed_ms={1}, consumed_automation_records=+{2})." -f
                $pageWait.Decision,
                $pageWait.ElapsedMilliseconds,
                $pageWait.ProgressDelta)
        }
        $page = Get-LastMatch -Path $stdoutPath -Pattern $expectedAssetPagePattern
        if ([int]$page.Groups["page"].Value -ne $expectedPage) {
            throw "The Asset Browser Next control did not advance exactly one page."
        }
    }
    if ($null -eq $fallbackRow) {
        throw "The visible Asset Browser did not expose the known file-backed Missing Texture fallback."
    }

    if ([double]$fallbackRow.Groups["retryWidth"].Value -lt 64.0) {
        throw "The live Asset Browser Retry button is too narrow to render its complete caption."
    }
    if (-not (Test-AssetRetryRowInsidePanel `
            -PanelX $utilityX -PanelY $utilityY -PanelWidth $utilityWidth -PanelHeight $utilityHeight `
            -RowX ([double]$fallbackRow.Groups["x"].Value) `
            -RowY ([double]$fallbackRow.Groups["y"].Value) `
            -NameWidth ([double]$fallbackRow.Groups["nameWidth"].Value) `
            -RetryX ([double]$fallbackRow.Groups["retryX"].Value) `
            -RetryY ([double]$fallbackRow.Groups["retryY"].Value) `
            -RetryWidth ([double]$fallbackRow.Groups["retryWidth"].Value))) {
        throw "The real Asset Browser Retry row or button caption is clipped, overlapping, or outside Utility panel bounds."
    }
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "asset-browser-retry-fallback.png")

    $missingTexturePath = Join-Path $runtimeDirectory "assets\textures\missing_texture.png"
    $validRetryTexturePath = Join-Path $runtimeDirectory "assets\textures\cube_albedo.png"
    if (Test-Path -LiteralPath $missingTexturePath) {
        throw "The visible fallback fixture unexpectedly has a source file; refusing to mutate the packaged fixture."
    }
    if (-not (Test-Path -LiteralPath $validRetryTexturePath -PathType Leaf)) {
        throw "The packaged real texture required for the retry-recovery control is missing."
    }

    $retryPattern = 'Asset Browser Retry: path=assets/textures/missing_texture\.png result=(?<result>[^.]+)\.'
    $retryFailureStatePattern = 'Asset Browser Retry state: loaded=0 fallback=1 reload_supported=1\.'
    $retryFeedbackPattern = 'Asset Browser status row: warning=1 message=Retry failed: (?<result>[^.]+) x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=(?<width>[-0-9.]+) height=22\.0 panel=(?<panelX>[-0-9.]+),(?<panelY>[-0-9.]+),(?<panelWidth>[-0-9.]+),(?<panelHeight>[-0-9.]+) navigation_y=(?<navigationY>[-0-9.]+) row_start=(?<rowStart>[-0-9.]+) rows=(?<rows>\d+)\.'
    $retryCount = Get-LogMatchCount -Path $stdoutPath -Pattern $retryPattern
    $retryFailureStateCount = Get-LogMatchCount -Path $stdoutPath -Pattern $retryFailureStatePattern
    $retryFeedbackCount = Get-LogMatchCount -Path $stdoutPath -Pattern $retryFeedbackPattern
    $retryProgressCount = Get-LogMatchCount -Path $stdoutPath -Pattern $automationRecordProgressPattern
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$fallbackRow.Groups["retryX"].Value + ([double]$fallbackRow.Groups["retryWidth"].Value * 0.5)) `
        -Y ([double]$fallbackRow.Groups["retryY"].Value + 12.0)
    $retryWait = Wait-LogMatchCountIncreaseWithProgress `
        -Path $stdoutPath `
        -InitialCount $retryCount `
        -Pattern $retryPattern `
        -InitialProgressCount $retryProgressCount `
        -ProgressPattern $automationRecordProgressPattern
    if (-not $retryWait.Satisfied) {
        throw ("The visible Asset Browser Retry button did not invoke the failed-source recovery API " +
            "(wait={0}, elapsed_ms={1}, consumed_automation_records=+{2})." -f
            $retryWait.Decision,
            $retryWait.ElapsedMilliseconds,
            $retryWait.ProgressDelta)
    }
    $retryResult = Get-LastMatch -Path $stdoutPath -Pattern $retryPattern
    if ($retryResult.Groups["result"].Value -eq "success") {
        throw "Retry succeeded even though the known missing texture source was still absent."
    }
    $retryStateWait = Wait-VisibleFileContainsWithProgress `
        -Path $stdoutPath `
        -Pattern $retryFailureStatePattern `
        -InitialCount $retryFailureStateCount `
        -InitialProgressCount $retryProgressCount `
        -ProgressPattern $automationRecordProgressPattern
    if (-not $retryStateWait.Satisfied) {
        throw ("A failed Retry attempt changed or lost the original file-backed fallback entry " +
            "(wait={0}, elapsed_ms={1}, consumed_automation_records=+{2})." -f
            $retryStateWait.Decision,
            $retryStateWait.ElapsedMilliseconds,
            $retryStateWait.ProgressDelta)
    }
    $retryFeedbackWait = Wait-VisibleFileContainsWithProgress `
        -Path $stdoutPath `
        -Pattern $retryFeedbackPattern `
        -InitialCount $retryFeedbackCount `
        -InitialProgressCount $retryProgressCount `
        -ProgressPattern $automationRecordProgressPattern
    if (-not $retryFeedbackWait.Satisfied) {
        throw ("The Assets panel did not display the latest Retry error status " +
            "(wait={0}, elapsed_ms={1}, consumed_automation_records=+{2})." -f
            $retryFeedbackWait.Decision,
            $retryFeedbackWait.ElapsedMilliseconds,
            $retryFeedbackWait.ProgressDelta)
    }
    $retryFeedback = Get-LastMatch -Path $stdoutPath -Pattern $retryFeedbackPattern
    if ($retryFeedback.Groups["result"].Value -ne "asset source error") {
        throw "The visible Retry feedback did not report the current source error result."
    }
    $statusX = [double]$retryFeedback.Groups["x"].Value
    $statusY = [double]$retryFeedback.Groups["y"].Value
    $statusWidth = [double]$retryFeedback.Groups["width"].Value
    $statusPanelX = [double]$retryFeedback.Groups["panelX"].Value
    $statusPanelY = [double]$retryFeedback.Groups["panelY"].Value
    $statusPanelWidth = [double]$retryFeedback.Groups["panelWidth"].Value
    $statusPanelHeight = [double]$retryFeedback.Groups["panelHeight"].Value
    $statusNavigationY = [double]$retryFeedback.Groups["navigationY"].Value
    $visibleRowStartY = [double]$retryFeedback.Groups["rowStart"].Value
    $visibleRows = [int]$retryFeedback.Groups["rows"].Value
    $lastVisibleRowBottom = $visibleRowStartY + [Math]::Max(0, $visibleRows - 1) * 30.0 + 26.0
    if ($statusX -lt $statusPanelX -or
        $statusY -lt $statusPanelY -or
        ($statusX + $statusWidth) -gt ($statusPanelX + $statusPanelWidth) -or
        ($statusY + 22.0) -gt $statusNavigationY -or
        ($visibleRows -gt 0 -and $lastVisibleRowBottom -gt $statusY) -or
        ($statusY + 22.0) -gt ($statusPanelY + $statusPanelHeight)) {
        throw "The visible Retry status row is clipped by the Utility panel or overlaps its navigation controls."
    }
    Write-Output "[pass] Failed Retry shows the current source error in an in-bounds Assets status row without overlapping the visible asset page or navigation."
    Start-Sleep -Milliseconds 150
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "asset-browser-retry-failure-feedback.png")

    Copy-Item -LiteralPath $validRetryTexturePath -Destination $missingTexturePath
    $retryCount = Get-LogMatchCount -Path $stdoutPath -Pattern $retryPattern
    $retrySuccessStatePattern = 'Asset Browser Retry state: loaded=1 fallback=0 reload_supported=1\.'
    $retrySuccessStateCount = Get-LogMatchCount -Path $stdoutPath -Pattern $retrySuccessStatePattern
    $retryProgressCount = Get-LogMatchCount -Path $stdoutPath -Pattern $automationRecordProgressPattern
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$fallbackRow.Groups["retryX"].Value + ([double]$fallbackRow.Groups["retryWidth"].Value * 0.5)) `
        -Y ([double]$fallbackRow.Groups["retryY"].Value + 12.0)
    $retryWait = Wait-LogMatchCountIncreaseWithProgress `
        -Path $stdoutPath `
        -InitialCount $retryCount `
        -Pattern $retryPattern `
        -InitialProgressCount $retryProgressCount `
        -ProgressPattern $automationRecordProgressPattern
    if (-not $retryWait.Satisfied) {
        throw ("The visible Asset Browser Retry button did not recover after the real source file appeared " +
            "(wait={0}, elapsed_ms={1}, consumed_automation_records=+{2})." -f
            $retryWait.Decision,
            $retryWait.ElapsedMilliseconds,
            $retryWait.ProgressDelta)
    }
    $retryResult = Get-LastMatch -Path $stdoutPath -Pattern $retryPattern
    $retryStateWait = Wait-VisibleFileContainsWithProgress `
        -Path $stdoutPath `
        -Pattern $retrySuccessStatePattern `
        -InitialCount $retrySuccessStateCount `
        -InitialProgressCount $retryProgressCount `
        -ProgressPattern $automationRecordProgressPattern
    if ($retryResult.Groups["result"].Value -ne "success" -or
        -not $retryStateWait.Satisfied) {
        throw ("Retry did not publish a loaded, non-fallback texture state after source recovery " +
            "(retry_result={0}, wait={1}, elapsed_ms={2}, consumed_automation_records=+{3})." -f
            $retryResult.Groups["result"].Value,
            $retryStateWait.Decision,
            $retryStateWait.ElapsedMilliseconds,
            $retryStateWait.ProgressDelta)
    }
    Write-Output "[pass] Real Asset Browser Retry is inside the Utility panel, rejects a still-missing source without corrupting fallback state, then loads the repaired file-backed texture."

    $nameTarget = Get-SceneObjectsControlTarget `
        -Path $stdoutPath -Id "asset_name" -ExpectedAssetOpen $false `
        -SceneObjects $sceneObjectsPanel `
        -FramebufferWidth $framebufferWidth -FramebufferHeight $framebufferHeight
    Send-HenkaAutomationClick -EventPath $automationInputPath -X $nameTarget.X -Y $nameTarget.Y
    Clear-TextField -EventPath $automationInputPath
    Send-HenkaAutomationText -EventPath $automationInputPath -Text $assetName
    # The runtime consumes one bounded automation event per frame. Wait for the
    # actual product state instead of guessing how long a slow renderer needs.
    Wait-AssetNameInput -LogPath $stdoutPath -Name $assetName
    $newAssetTarget = Get-SceneObjectsControlTarget `
        -Path $stdoutPath -Id "new_asset" -ExpectedAssetOpen $false `
        -SceneObjects $sceneObjectsPanel `
        -FramebufferWidth $framebufferWidth -FramebufferHeight $framebufferHeight
    Send-HenkaAutomationClick -EventPath $automationInputPath -X $newAssetTarget.X -Y $newAssetTarget.Y
    $assetCreationTransition = Wait-AssetTransition -LogPath $stdoutPath -Action "created" -PartCount 0 -ReturnMatch

    # Start with one Quad Sphere so the visible workflow proves the generic
    # all-quad primitive path. All subsequent changes are normal editor actions
    # against the selected component source, not fixture construction.
    $quadSphereTarget = Get-SceneObjectsControlTarget `
        -Path $stdoutPath -Id "quad_sphere" -ExpectedAssetOpen $true `
        -AfterLogIndex $assetCreationTransition.LogIndex `
        -StateWaitTimeoutMilliseconds 5000 `
        -SceneObjects $sceneObjectsPanel `
        -FramebufferWidth $framebufferWidth -FramebufferHeight $framebufferHeight
    Send-HenkaAutomationClick -EventPath $automationInputPath -X $quadSphereTarget.X -Y $quadSphereTarget.Y
    Wait-AssetTransition -LogPath $stdoutPath -Action "part-added" -PartCount 1

    $disclosure = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern 'Native authoring disclosure: name=(?<name>.+?) x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=(?<width>[-0-9.]+) height=28.0 expanded=0\.'
    $authoringName = $disclosure.Groups["name"].Value
    $faceModePattern = 'Native authoring face controls: name=(?<name>' + [Regex]::Escape($authoringName) + ') face_x=(?<x>[-0-9.]+) face_y=(?<y>[-0-9.]+) width=88.0 height=24.0\.'
    $faceModeInitialMatchCount = Get-LogMatchCount -Path $stdoutPath -Pattern $faceModePattern
    Click-LoggedControl `
        -LogPath $stdoutPath `
        -EventPath $automationInputPath `
        -Pattern ("Native authoring disclosure: name=" + [Regex]::Escape($authoringName) + ' x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=(?<width>[-0-9.]+) height=28.0 expanded=0\.') `
        -XGroup "x" -YGroup "y" -XOffset 100.0 -YOffset 14.0
    if (-not (Wait-FileContains -Path $stdoutPath -Pattern ("Native authoring disclosure: name=" + [Regex]::Escape($authoringName) + ' .* expanded=1\.') -TimeoutMilliseconds 5000)) {
        throw "The visible native authoring disclosure did not expand for the new asset."
    }
    $faceMode = Ensure-VisibleDetailsAuthoringControl `
        -ObjectName $authoringName `
        -ControlPattern $faceModePattern `
        -ControlDescription "Face selection controls" `
        -InitialMatchCount $faceModeInitialMatchCount
    Click-LoggedControl `
        -LogPath $stdoutPath `
        -EventPath $automationInputPath `
        -Pattern $faceModePattern `
        -XGroup "x" -YGroup "y"
    if (-not (Wait-FileContains `
            -Path $stdoutPath `
            -Pattern 'Native authoring edit presentation: entity=\d+ mode=2 overlay=0 cage=hidden markers=selected\.' `
            -TimeoutMilliseconds 5000)) {
            throw "The visible Face edit mode did not report clean selected-component presentation with diagnostics disabled."
    }

    $viewport = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern 'Sandbox viewport: origin (?<x>[-0-9.]+),(?<y>[-0-9.]+) size (?<width>[-0-9.]+)x(?<height>[-0-9.]+)\.'
    $viewportX = [double]::Parse($viewport.Groups["x"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $viewportY = [double]::Parse($viewport.Groups["y"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $viewportWidth = [double]::Parse($viewport.Groups["width"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $viewportHeight = [double]::Parse($viewport.Groups["height"].Value, [Globalization.CultureInfo]::InvariantCulture)

    # Modeling evidence must use the product's neutral geometry-reading mode.
    # A fresh sandbox may otherwise restore Rendered mode when no user setting
    # exists, making a valid mesh appear like an overexposed white silhouette.
    # Use the reported Scene View control geometry and verify the app-owned
    # shading transition rather than assuming a coordinate or mode.
    $shadingControls = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern 'Viewport shading controls: x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) button=(?<button>[-0-9.]+) gap=(?<gap>[-0-9.]+)'
    $shadingX = [double]::Parse($shadingControls.Groups["x"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $shadingY = [double]::Parse($shadingControls.Groups["y"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $shadingButtonWidth = [double]::Parse($shadingControls.Groups["button"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $shadingGap = [double]::Parse($shadingControls.Groups["gap"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $solidModeCount = Get-LogMatchCount -Path $stdoutPath -Pattern 'Viewport shading: Solid\.'
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ($shadingX + ($shadingButtonWidth + $shadingGap) + ($shadingButtonWidth * 0.5)) `
        -Y ($shadingY + 11.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $solidModeCount `
            -Pattern 'Viewport shading: Solid\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The modeling evidence could not establish the product Solid shading mode."
    }

    Send-HenkaAutomationKey -EventPath $automationInputPath -KeyName "F"
    Start-Sleep -Milliseconds 450
    $initialPickX = [double]($viewportX + $viewportWidth * 0.5)
    $initialPickY = [double]($viewportY + $viewportHeight * 0.5)

    $modeEvidence = @(
        @{ Name = "vertex"; Label = "Vertex"; Code = 0; Pattern = ("Native authoring Vertex selection control: name=" + [Regex]::Escape($authoringName) + ' x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=88.0 height=24.0\.') },
        @{ Name = "edge"; Label = "Edge"; Code = 1; Pattern = ("Native authoring Edge selection control: name=" + [Regex]::Escape($authoringName) + ' x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=88.0 height=24.0\.') },
        @{ Name = "face"; Label = "Face"; Code = 2; Pattern = ("Native authoring face controls: name=" + [Regex]::Escape($authoringName) + ' face_x=(?<x>[-0-9.]+) face_y=(?<y>[-0-9.]+) width=88.0 height=24.0\.') }
    )
    foreach ($mode in $modeEvidence) {
        Click-LoggedControl `
            -LogPath $stdoutPath `
            -EventPath $automationInputPath `
            -Pattern $mode.Pattern `
            -XGroup "x" `
            -YGroup "y" `
            -XOffset 44.0 `
            -YOffset 12.0
        if (-not (Wait-FileContains `
                -Path $stdoutPath `
                -Pattern ("Native authoring topology mode: name=" + [Regex]::Escape($authoringName) + ' mode=' + $mode.Label + ' ') `
                -TimeoutMilliseconds 5000)) {
            throw ("The visible editor did not enter " + $mode.Label + " edit mode.")
        }
        if (-not (Wait-FileContains `
                -Path $stdoutPath `
                -Pattern ("Native authoring edit presentation: entity=\d+ mode=" + $mode.Code + ' overlay=0 cage=hidden markers=selected\.') `
                -TimeoutMilliseconds 5000)) {
                throw ("The visible " + $mode.Label + " edit mode did not report clean selected-component presentation.")
        }
        Start-Sleep -Milliseconds 300
        Save-ProbeWindowScreenshot `
            -Handle $capturedProcess.Process.MainWindowHandle `
            -Path (Join-Path $runtimeDirectory ($mode.Name + "-mode-normal-distance.png"))

        if ($mode.Name -eq "vertex") {
            $smoothControlsPattern = "Native authoring smooth controls: name=(?<name>" +
                [Regex]::Escape($authoringName) +
                ') smooth_x=(?<x>[-0-9.]+) smooth_y=(?<y>[-0-9.]+) width=90.0 height=24.0\.'
            $smoothControlsInitialCount = Get-LogMatchCount `
                -Path $stdoutPath `
                -Pattern $smoothControlsPattern
            $pickedCount = Get-LogMatchCount `
                -Path $stdoutPath `
                -Pattern ("Native authoring component picked: name=" + [Regex]::Escape($authoringName) + ' .* mode=vertex .* selected=1')
            Send-HenkaAutomationClick `
                -EventPath $automationInputPath `
                -X $initialPickX `
                -Y $initialPickY
            if (-not (Wait-LogMatchCountIncrease `
                    -Path $stdoutPath `
                    -InitialCount $pickedCount `
                    -Pattern ("Native authoring component picked: name=" + [Regex]::Escape($authoringName) + ' .* mode=vertex .* selected=1') `
                    -TimeoutMilliseconds 5000)) {
                throw "The visible editor did not pick one real source vertex for Smooth Vertices."
            }
            $smoothControls = Ensure-VisibleDetailsAuthoringControl `
                -ObjectName $authoringName `
                -ControlPattern $smoothControlsPattern `
                -ControlDescription "Smooth Vertices controls" `
                -InitialMatchCount $smoothControlsInitialCount
            $smoothPreviewCount = Get-LogMatchCount `
                -Path $stdoutPath `
                -Pattern ("Native authoring smooth preview: name=" + [Regex]::Escape($authoringName) + ' .* result=success')
            Send-HenkaAutomationClick `
                -EventPath $automationInputPath `
                -X ([double]$smoothControls.Groups["x"].Value + 12.0) `
                -Y ([double]$smoothControls.Groups["y"].Value + 12.0)
            if (-not (Wait-LogMatchCountIncrease `
                    -Path $stdoutPath `
                    -InitialCount $smoothPreviewCount `
                    -Pattern ("Native authoring smooth preview: name=" + [Regex]::Escape($authoringName) + ' .* result=success') `
                    -TimeoutMilliseconds 5000)) {
                throw "The visible Smooth Vertices Preview did not publish a successful candidate."
            }
            for ($smoothScrollAttempt = 0; $smoothScrollAttempt -lt 8; ++$smoothScrollAttempt) {
                if ((Get-LogMatchCount `
                        -Path $stdoutPath `
                        -Pattern ("Native authoring smooth transaction: name=" + [Regex]::Escape($authoringName) + ' apply_x=')) -gt 0) {
                    break
                }
                Send-HenkaAutomationScroll `
                    -EventPath $automationInputPath `
                    -X 1040.0 `
                    -Y 350.0 `
                    -WheelDelta -1.0
                Start-Sleep -Milliseconds 250
            }
            $smoothTransaction = Get-LastMatch `
                -Path $stdoutPath `
                -Pattern ("Native authoring smooth transaction: name=" + [Regex]::Escape($authoringName) + ' apply_x=(?<x>[-0-9.]+) cancel_x=(?<cancel>[-0-9.]+) y=(?<y>[-0-9.]+) width=120.0 height=24.0\.')
            $smoothApplyCount = Get-LogMatchCount `
                -Path $stdoutPath `
                -Pattern ("Native authoring smooth apply: name=" + [Regex]::Escape($authoringName) + ' result=success')
            $smoothApplyX = [double]$smoothTransaction.Groups["x"].Value + 40.0
            $smoothApplyY = [double]$smoothTransaction.Groups["y"].Value + 12.0
            Send-HenkaAutomationEvent `
                -EventPath $automationInputPath `
                -EventLine ("move {0} {1}" -f `
                    (Format-HenkaAutomationFloat -Value $smoothApplyX), `
                    (Format-HenkaAutomationFloat -Value $smoothApplyY)) `
                -SettleMilliseconds 300
            Send-HenkaAutomationEvent `
                -EventPath $automationInputPath `
                -EventLine ("button left down {0} {1}" -f `
                    (Format-HenkaAutomationFloat -Value $smoothApplyX), `
                    (Format-HenkaAutomationFloat -Value $smoothApplyY)) `
                -SettleMilliseconds 300
            Send-HenkaAutomationEvent `
                -EventPath $automationInputPath `
                -EventLine ("button left up {0} {1}" -f `
                    (Format-HenkaAutomationFloat -Value $smoothApplyX), `
                    (Format-HenkaAutomationFloat -Value $smoothApplyY)) `
                -SettleMilliseconds 300
            if (-not (Wait-LogMatchCountIncrease `
                    -Path $stdoutPath `
                    -InitialCount $smoothApplyCount `
                    -Pattern ("Native authoring smooth apply: name=" + [Regex]::Escape($authoringName) + ' result=success') `
                    -TimeoutMilliseconds 5000)) {
                throw "The visible Smooth Vertices Apply did not commit successfully."
            }
        }
    }

    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "after-frame-before-pick.png")
    Send-HenkaAutomationEvent `
        -EventPath $automationInputPath `
        -EventLine ("move {0} {1}" -f `
            (Format-HenkaAutomationFloat -Value $initialPickX), `
            (Format-HenkaAutomationFloat -Value $initialPickY)) `
        -SettleMilliseconds 300
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "face-hover-before-pick.png")
    $boxStartX = [double]($viewportX + $viewportWidth * 0.34)
    $boxStartY = [double]($viewportY + $viewportHeight * 0.22)
    $boxEndX = [double]($viewportX + $viewportWidth * 0.66)
    $boxEndY = [double]($viewportY + $viewportHeight * 0.64)
    Send-HenkaAutomationEvent `
        -EventPath $automationInputPath `
        -EventLine ("move {0} {1}" -f `
            (Format-HenkaAutomationFloat -Value $boxStartX), `
            (Format-HenkaAutomationFloat -Value $boxStartY))
    Send-HenkaAutomationEvent `
        -EventPath $automationInputPath `
        -EventLine ("button left down {0} {1}" -f `
            (Format-HenkaAutomationFloat -Value $boxStartX), `
            (Format-HenkaAutomationFloat -Value $boxStartY))
    Send-HenkaAutomationEvent `
        -EventPath $automationInputPath `
        -EventLine ("move {0} {1}" -f `
            (Format-HenkaAutomationFloat -Value $boxEndX), `
            (Format-HenkaAutomationFloat -Value $boxEndY)) `
        -SettleMilliseconds 300
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "face-box-selection-drag.png")
    Send-HenkaAutomationEvent `
        -EventPath $automationInputPath `
        -EventLine ("button left up {0} {1}" -f `
            (Format-HenkaAutomationFloat -Value $boxEndX), `
            (Format-HenkaAutomationFloat -Value $boxEndY)) `
        -SettleMilliseconds 300
    if (-not (Wait-FileContains -Path $stdoutPath -Pattern "Native authoring box selection: mode=Face operation=replace xray=off selected=" -TimeoutMilliseconds 5000)) {
        throw "The visible editor did not complete a normal source-face box selection."
    }
    Start-Sleep -Milliseconds 300
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "after-face-box-selection.png")
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X $initialPickX `
        -Y $initialPickY
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "after-frame.png")

    $picked = $false
    # The frame screenshot places the new sphere roughly at the viewport
    # center, above the floor occluder. Start inside that proven silhouette;
    # an empty-scene click would intentionally clear the active source before
    # the remaining bounded candidates could be tested.
    for ($xStep = 5; $xStep -le 6 -and -not $picked; $xStep += 1) {
        for ($yStep = 3; $yStep -le 4 -and -not $picked; $yStep += 1) {
            $pickX = [double]($viewportX + $viewportWidth * ([double]$xStep / 10.0))
            $pickY = [double]($viewportY + $viewportHeight * ([double]$yStep / 10.0))
            Send-HenkaAutomationClick -EventPath $automationInputPath -X $pickX -Y $pickY
            $picked = Wait-FileContains `
                -Path $stdoutPath `
                -Pattern ("Native authoring component picked: name=" + [Regex]::Escape($authoringName)) `
                -TimeoutMilliseconds 750
        }
    }
    if (-not $picked) {
        throw "The visible editor could not pick a component on the new native mesh."
    }

    # Exercise the real direct-modeling operator through its visible hotkey and
    # bounded numeric input path. The operation remains generic component move
    # behavior; no fixture-specific geometry is injected by the harness.
    Send-HenkaAutomationKey -EventPath $automationInputPath -KeyName "M"
    if (-not (Wait-FileContains -Path $stdoutPath -Pattern "Modeling operator: move begin entity=.* selected=1\." -TimeoutMilliseconds 5000)) {
        throw "The visible modeling move operator did not begin on the selected component."
    }
    Send-HenkaAutomationText -EventPath $automationInputPath -Text "0.01"
    Send-HenkaAutomationKey -EventPath $automationInputPath -KeyName "Enter"
    if (-not (Wait-FileContains -Path $stdoutPath -Pattern "Modeling operator: numeric move committed entity=.* amount=0\.010\." -TimeoutMilliseconds 5000)) {
        throw "The visible numeric modeling move did not commit through the operator transaction."
    }

    $null = Ensure-VisibleDetailsAuthoringControl -ObjectName $authoringName
    Invoke-VisibleFaceExtrude `
        -Pattern ("Native authoring face edit tools: name=" + [Regex]::Escape($authoringName) + ' extrude_x=(?<x>[-0-9.]+) inset_x=(?<inset>[-0-9.]+) y=(?<y>[-0-9.]+) width=') `
        -XGroup "x" -YGroup "y" `
        -FailureMessage "The visible face extrude did not commit successfully."
    Start-Sleep -Milliseconds 500
    # Component editing keeps the evaluated solid surface and clean object
    # highlight visible by default. Capture that ordinary presentation first.
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "after-extrude-topology-overlay-default-off.png")

    # The authored cage is an explicit editor-only diagnostic overlay. Capture
    # both enabled and disabled states so the proof distinguishes authored
    # topology from the evaluated solid surface and object highlight.
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ($viewportX + 328.0) `
        -Y ($viewportY + 26.0)
    Start-Sleep -Milliseconds 300
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "after-extrude-topology-overlay-on.png")
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ($viewportX + 328.0) `
        -Y ($viewportY + 26.0)
    Start-Sleep -Milliseconds 150
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "after-extrude-topology-overlay-off.png")

    Click-LoggedControl `
        -LogPath $stdoutPath `
        -EventPath $automationInputPath `
        -Pattern ("Native authoring face edit tools: name=" + [Regex]::Escape($authoringName) + ' extrude_x=(?<x>[-0-9.]+) inset_x=(?<inset>[-0-9.]+) y=(?<y>[-0-9.]+) width=') `
        -XGroup "inset" -YGroup "y"
    if (-not (Wait-FileContains -Path $stdoutPath -Pattern "Native authoring face inset request:.*result=success" -TimeoutMilliseconds 5000)) {
        throw "The visible face inset did not commit successfully."
    }

    Click-LoggedControl `
        -LogPath $stdoutPath `
        -EventPath $automationInputPath `
        -Pattern ("Native authoring material control: name=" + [Regex]::Escape($authoringName) + ' own_x=(?<x>[-0-9.]+) own_y=(?<y>[-0-9.]+) width=100.0 height=24.0 owned=0\.') `
        -XGroup "x" -YGroup "y"
    if (-not (Wait-FileContains -Path $stdoutPath -Pattern "Native authoring material: editable runtime definition adopted" -TimeoutMilliseconds 5000)) {
        throw "The visible material ownership action did not commit successfully."
    }
    $adoptedMaterial = Get-LastMatch -Path $stdoutPath -Pattern 'Native authoring material: editable runtime definition adopted for entity=(?<entity>\d+)'

    # Exercise the real slot-targeted material picker immediately after Own
    # Material establishes the manager-backed editable instance. The existing
    # save/close/open/re-edit sequence then validates that this material state
    # survives the normal authored-asset persistence boundary.
    $detailsGeometry = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern 'Workspace UI geometry: .*details=(?<x>[-0-9.]+),(?<y>[-0-9.]+),(?<width>[-0-9.]+),(?<height>[-0-9.]+)\.'
    $detailsX = [double]::Parse(
        $detailsGeometry.Groups["x"].Value,
        [Globalization.CultureInfo]::InvariantCulture)
    $detailsY = [double]::Parse(
        $detailsGeometry.Groups["y"].Value,
        [Globalization.CultureInfo]::InvariantCulture)
    $detailsWidth = [double]::Parse(
        $detailsGeometry.Groups["width"].Value,
        [Globalization.CultureInfo]::InvariantCulture)
    $detailsHeight = [double]::Parse(
        $detailsGeometry.Groups["height"].Value,
        [Globalization.CultureInfo]::InvariantCulture)
    $pickerControlPattern =
        ('Material texture picker control: entity=' + [Regex]::Escape($adoptedMaterial.Groups["entity"].Value) + ' slot=Base Color choose_x=(?<x>[-0-9.]+) choose_y=(?<y>[-0-9.]+) width=70\.0 height=24\.0\.')
    $pickerRowVisiblePattern =
        ('HENKA_AUTOMATION_DIAGNOSTIC material_picker_row entity=' + [Regex]::Escape($adoptedMaterial.Groups["entity"].Value) + ' access=(?<access>\d+) binding=1 editable=1 visible=1 rect=(?<x>[-0-9.]+),(?<y>[-0-9.]+),(?<width>[-0-9.]+),(?<height>[-0-9.]+)')
    $pickerControlFound = (Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern $pickerControlPattern) -gt 0
    # Prior modeling/reopen steps legitimately leave Object Details at
    # different scroll offsets. Search to one bounded end, then reverse across
    # the panel rather than assuming the picker is always above or below the
    # current viewport.
    for ($pickerScrollAttempt = 0; $pickerScrollAttempt -lt 48 -and -not $pickerControlFound; ++$pickerScrollAttempt) {
        Send-HenkaAutomationScroll `
            -EventPath $automationInputPath `
            -X ($detailsX + $detailsWidth * 0.5) `
            -Y ($detailsY + $detailsHeight * 0.5) `
            -WheelDelta 1.0
        Start-Sleep -Milliseconds 100
        $pickerControlFound = (Get-LogMatchCount `
            -Path $stdoutPath `
            -Pattern $pickerControlPattern) -gt 0
    }
    for ($pickerScrollAttempt = 0; $pickerScrollAttempt -lt 96 -and -not $pickerControlFound; ++$pickerScrollAttempt) {
        Send-HenkaAutomationScroll `
            -EventPath $automationInputPath `
            -X ($detailsX + $detailsWidth * 0.5) `
            -Y ($detailsY + $detailsHeight * 0.5) `
            -WheelDelta -1.0
        Start-Sleep -Milliseconds 100
        $pickerControlFound = (Get-LogMatchCount `
            -Path $stdoutPath `
            -Pattern $pickerControlPattern) -gt 0
    }
    if (-not $pickerControlFound) {
        $materialsDisclosurePattern = 'HENKA_AUTOMATION_DIAGNOSTIC details_materials entity=(?<entity>\d+) expanded=(?<expanded>[01]) visible=(?<visible>[01]) rect=(?<x>[-0-9.]+),(?<y>[-0-9.]+),(?<width>[-0-9.]+),(?<height>[-0-9.]+)'
        $materialsDisclosure = Get-LastMatch -Path $stdoutPath -Pattern $materialsDisclosurePattern
        if ($materialsDisclosure.Groups["entity"].Value -ne $adoptedMaterial.Groups["entity"].Value) {
            throw "The Materials disclosure geometry does not belong to the adopted authoring entity."
        }
        if ($materialsDisclosure.Groups["visible"].Value -ne "1") {
            throw "The Materials disclosure was not reachable after the bounded details-panel navigation."
        }
        if ($materialsDisclosure.Groups["expanded"].Value -ne "1") {
            $expandedDisclosurePattern = ('HENKA_AUTOMATION_DIAGNOSTIC details_materials entity=' + [Regex]::Escape($adoptedMaterial.Groups["entity"].Value) + ' expanded=1 visible=1 rect=')
            $expandedDisclosureCount = Get-LogMatchCount -Path $stdoutPath -Pattern $expandedDisclosurePattern
            Send-HenkaAutomationClick -EventPath $automationInputPath -X ([double]$materialsDisclosure.Groups["x"].Value + [double]$materialsDisclosure.Groups["width"].Value * 0.5) -Y ([double]$materialsDisclosure.Groups["y"].Value + [double]$materialsDisclosure.Groups["height"].Value * 0.5)
            if (-not (Wait-LogMatchCountIncrease -Path $stdoutPath -InitialCount $expandedDisclosureCount -Pattern $expandedDisclosurePattern -TimeoutMilliseconds 5000)) {
                throw "A real click on the visible Materials disclosure did not expand it for the adopted entity."
            }
        }
        $editableViewPattern = ('HENKA_AUTOMATION_DIAGNOSTIC material_view entity=' + [Regex]::Escape($adoptedMaterial.Groups["entity"].Value) + ' access=(?<access>\d+) binding=1 expanded=1')
        if (-not (Wait-FileContains -Path $stdoutPath -Pattern $editableViewPattern -TimeoutMilliseconds 5000)) {
            throw "The expanded Materials view did not expose an editor binding for the adopted entity."
        }
        $editableView = Get-LastMatch -Path $stdoutPath -Pattern $editableViewPattern
        if ($editableView.Groups["access"].Value -eq "0") {
            throw "The expanded Materials view still reports no material access for the adopted entity."
        }
        for ($pickerScrollAttempt = 0; $pickerScrollAttempt -lt 48 -and -not $pickerControlFound; ++$pickerScrollAttempt) {
            Send-HenkaAutomationScroll -EventPath $automationInputPath -X ($detailsX + $detailsWidth * 0.5) -Y ($detailsY + $detailsHeight * 0.5) -WheelDelta -1.0
            Start-Sleep -Milliseconds 100
            $pickerControlFound = (Get-LogMatchCount -Path $stdoutPath -Pattern $pickerControlPattern) -gt 0
        }
    }
    if ($pickerControlFound -and -not (Wait-FileContains -Path $stdoutPath -Pattern $pickerRowVisiblePattern -TimeoutMilliseconds 5000)) {
        throw "The Base Color picker control was reported without a visible editable row for the adopted entity."
    }
    if (-not $pickerControlFound) {
        $pickerFailureText = Read-SharedLogText -Path $stdoutPath
        $pickerFailureTrace = @($pickerFailureText -split "\r?\n" |
            Where-Object {
                $_ -match 'HENKA_AUTOMATION_DIAGNOSTIC (?:input record=|details-scroll|frame seq=|details_materials |material_view |material_picker_row )' -or
                $_ -match 'Material texture picker control:|Native authoring material:|Native authoring component picked:|Workspace UI geometry:'
            } |
            Select-Object -Last 32)
        $pickerInputMatches = [Regex]::Matches(
            $pickerFailureText,
            'HENKA_AUTOMATION_DIAGNOSTIC input record=\d+ type=[^ ]+')
        $pickerDetailsScrollCount = [Regex]::Matches(
            $pickerFailureText,
            'HENKA_AUTOMATION_DIAGNOSTIC details-scroll ')
        $pickerProcessAlive = $null -ne $capturedProcess -and
            -not $capturedProcess.Process.HasExited
        $pickerFailureSummary = @(
            "process_alive=$($pickerProcessAlive.ToString().ToLowerInvariant())"
            "consumed_input_records=$($pickerInputMatches.Count)"
            "details_scroll_records=$($pickerDetailsScrollCount.Count)"
        ) -join ' '
        if ($pickerFailureTrace.Count -eq 0) {
            $pickerFailureTrace = @('(product emitted no bounded picker/scroll diagnostics)')
        }
        throw ("The visible editor did not expose the Base Color texture picker control " +
            "($pickerFailureSummary). Recent product telemetry:`n" +
            ($pickerFailureTrace -join "`n"))
    }
    $pickerControl = Get-LastMatch -Path $stdoutPath -Pattern $pickerControlPattern
    $pickerBeginCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Material texture picker: action=begin entity=\d+ slot=Base Color\.'
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$pickerControl.Groups["x"].Value + 35.0) `
        -Y ([double]$pickerControl.Groups["y"].Value + 12.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerBeginCount `
            -Pattern 'Material texture picker: action=begin entity=\d+ slot=Base Color\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The visible Base Color texture picker did not start."
    }

    # The explicit engineering gallery loads a deterministic manager-known
    # color texture through the normal asset API. Ordinary startup intentionally
    # stays clean and does not preload showcase/reference assets. Arbitrary
    # manager rows can be semantic/runtime textures that are valid assets but
    # unsuitable as a Base Color source. Search the browser's real Next control
    # instead of assuming this candidate is always on the first page.
    $assetRowPattern =
        'Material texture picker asset row: entity=\d+ slot=Base Color path=assets/textures/cube_albedo\.png x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=(?<width>[-0-9.]+) height=26\.0\.'
    $assetCandidateFound = (Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern $assetRowPattern) -gt 0
    if (-not $assetCandidateFound) {
        $pickerNavigationPattern =
            'Material texture picker navigation: entity=\d+ slot=Base Color page=(?<page>\d+)/(?<pageCount>\d+) next_x=(?<x>[-0-9.]+) next_y=(?<y>[-0-9.]+) enabled=(?<enabled>[01])\.'
        if (-not (Wait-FileContains `
                -Path $stdoutPath `
                -Pattern $pickerNavigationPattern `
                -TimeoutMilliseconds 5000)) {
            throw "The visible material texture picker did not report its Next control."
        }

        for ($pickerPageAttempt = 0; $pickerPageAttempt -lt 32 -and -not $assetCandidateFound; ++$pickerPageAttempt) {
            $pickerNavigation = Get-LastMatch `
                -Path $stdoutPath `
                -Pattern $pickerNavigationPattern
            if ($pickerNavigation.Groups["enabled"].Value -ne "1") {
                break
            }

            $currentPage = [int]$pickerNavigation.Groups["page"].Value
            $navigationCount = Get-LogMatchCount `
                -Path $stdoutPath `
                -Pattern $pickerNavigationPattern
            Send-HenkaAutomationClick `
                -EventPath $automationInputPath `
                -X ([double]$pickerNavigation.Groups["x"].Value) `
                -Y ([double]$pickerNavigation.Groups["y"].Value)
            if (-not (Wait-LogMatchCountIncrease `
                    -Path $stdoutPath `
                    -InitialCount $navigationCount `
                    -Pattern $pickerNavigationPattern `
                    -TimeoutMilliseconds 5000)) {
                throw "The visible material texture picker Next control did not publish a page transition."
            }
            $nextPage = Get-LastMatch `
                -Path $stdoutPath `
                -Pattern $pickerNavigationPattern
            if ([int]$nextPage.Groups["page"].Value -ne ($currentPage + 1)) {
                throw ("The visible material texture picker Next control did not advance exactly one page. " +
                    "before={0} after={1}." -f
                    $currentPage,
                    $nextPage.Groups["page"].Value)
            }
            $assetCandidateFound = (Get-LogMatchCount `
                -Path $stdoutPath `
                -Pattern $assetRowPattern) -gt 0
        }
    }
    if (-not $assetCandidateFound) {
        throw "The visible material texture picker did not publish the packaged cube_albedo.png candidate on any bounded asset page."
    }
    $assetRow = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern $assetRowPattern
    $pickerSelectCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Material texture picker: action=select entity=\d+ slot=Base Color path=assets/textures/cube_albedo\.png\.'
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$assetRow.Groups["x"].Value + 18.0) `
        -Y ([double]$assetRow.Groups["y"].Value + 13.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerSelectCount `
            -Pattern 'Material texture picker: action=select entity=\d+ slot=Base Color path=assets/textures/cube_albedo\.png\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The visible material texture picker did not select a manager-owned texture candidate."
    }

    $pickerActionsPattern =
        'Material texture picker actions: entity=\d+ slot=Base Color apply_x=(?<apply>[-0-9.]+) cancel_x=(?<cancel>[-0-9.]+) y=(?<y>[-0-9.]+) apply_width=(?<applyWidth>[-0-9.]+) cancel_width=(?<cancelWidth>[-0-9.]+) height=24\.0\.'
    if (-not (Wait-FileContains `
            -Path $stdoutPath `
            -Pattern $pickerActionsPattern `
            -TimeoutMilliseconds 5000)) {
        throw "The visible material texture picker did not publish Apply/Cancel geometry."
    }
    $pickerActions = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern $pickerActionsPattern
    Start-Sleep -Milliseconds 250
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "material-texture-picker-selected.png")

    $pickerApplyPattern =
        'Material texture picker: action=apply entity=\d+ slot=Base Color result=(?<result>[^.\r\n]+)\.'
    $pickerApplyInputPattern =
        'Material texture picker Apply input: x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) pressed=(?<pressed>[01]) released=(?<released>[01])\.'
    $pickerApplyCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern $pickerApplyPattern
    $pickerApplyInputCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern $pickerApplyInputPattern
    $pickerApplyX =
        [double]$pickerActions.Groups["apply"].Value +
        [double]$pickerActions.Groups["applyWidth"].Value * 0.5
    $pickerApplyY = [double]$pickerActions.Groups["y"].Value + 12.0
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X $pickerApplyX `
        -Y $pickerApplyY
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerApplyInputCount `
            -Pattern $pickerApplyInputPattern `
            -TimeoutMilliseconds 5000)) {
        throw "The visible material texture picker did not report pointer input inside its Apply control."
    }
    $pickerApplyInput = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern $pickerApplyInputPattern
    $inputX = [double]$pickerApplyInput.Groups["x"].Value
    $inputY = [double]$pickerApplyInput.Groups["y"].Value
    if (($pickerApplyInput.Groups["pressed"].Value -ne "1" -and
            $pickerApplyInput.Groups["released"].Value -ne "1") -or
        [Math]::Abs($inputX - $pickerApplyX) -gt 1.0 -or
        [Math]::Abs($inputY - $pickerApplyY) -gt 1.0) {
        throw ("The picker Apply input did not match the requested in-control click. " +
            "requested=({0:F1},{1:F1}) observed=({2:F1},{3:F1}) pressed={4} released={5}." -f
            $pickerApplyX,
            $pickerApplyY,
            $inputX,
            $inputY,
            $pickerApplyInput.Groups["pressed"].Value,
            $pickerApplyInput.Groups["released"].Value)
    }
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerApplyCount `
            -Pattern $pickerApplyPattern `
            -TimeoutMilliseconds 15000)) {
        throw ("The visible material texture picker Apply control produced no product action " +
            "within the bounded wait. click=({0:F1},{1:F1})." -f
            $pickerApplyX,
            $pickerApplyY)
    }
    $pickerApply = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern $pickerApplyPattern
    $pickerApplyResult = $pickerApply.Groups["result"].Value
    if ($pickerApplyResult -ne "success") {
        throw "The visible material texture picker product action failed with $pickerApplyResult."
    }
    Start-Sleep -Milliseconds 250
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "material-texture-picker-applied.png")

    # Reset Overrides is a real material edit and must participate in the same
    # bounded material history as scalar/vector/texture edits. Force a fresh
    # visible action-row report, reset the explicit texture override, then undo
    # and prove the exact override masks return.
    $resetActionPattern =
        'Material instance editor actions: entity=\d+ reset_x=(?<x>[-0-9.]+) reset_y=(?<y>[-0-9.]+) reset_width=(?<width>[-0-9.]+) reimport_x=[-0-9.]+ reimport_width=[-0-9.]+ height=24\.0\.'
    $resetActionCount = Get-LogMatchCount -Path $stdoutPath -Pattern $resetActionPattern
    $resetActionFound = $false
    for ($resetScrollAttempt = 0; $resetScrollAttempt -lt 96 -and -not $resetActionFound; ++$resetScrollAttempt) {
        Send-HenkaAutomationScroll `
            -EventPath $automationInputPath `
            -X ($detailsX + $detailsWidth * 0.5) `
            -Y ($detailsY + $detailsHeight * 0.5) `
            -WheelDelta -1.0
        Start-Sleep -Milliseconds 100
        $resetActionFound = (Get-LogMatchCount -Path $stdoutPath -Pattern $resetActionPattern) -gt $resetActionCount
    }
    for ($resetScrollAttempt = 0; $resetScrollAttempt -lt 96 -and -not $resetActionFound; ++$resetScrollAttempt) {
        Send-HenkaAutomationScroll `
            -EventPath $automationInputPath `
            -X ($detailsX + $detailsWidth * 0.5) `
            -Y ($detailsY + $detailsHeight * 0.5) `
            -WheelDelta 1.0
        Start-Sleep -Milliseconds 100
        $resetActionFound = (Get-LogMatchCount -Path $stdoutPath -Pattern $resetActionPattern) -gt $resetActionCount
    }
    if (-not $resetActionFound) {
        throw "The visible material editor did not expose a fresh Reset Overrides action row."
    }
    $resetAction = Get-LastMatch -Path $stdoutPath -Pattern $resetActionPattern
    $resetPattern =
        'Material instance editor reset: entity=\d+ before_override=0x(?<before>[0-9A-Fa-f]+) before_texture_override=0x(?<beforeTexture>[0-9A-Fa-f]+) after_override=0x(?<after>[0-9A-Fa-f]+) after_texture_override=0x(?<afterTexture>[0-9A-Fa-f]+) undo_count=(?<undo>\d+) redo_count=(?<redo>\d+)\.'
    $resetCount = Get-LogMatchCount -Path $stdoutPath -Pattern $resetPattern
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$resetAction.Groups["x"].Value + [double]$resetAction.Groups["width"].Value * 0.5) `
        -Y ([double]$resetAction.Groups["y"].Value + 12.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $resetCount `
            -Pattern $resetPattern `
            -TimeoutMilliseconds 5000)) {
        throw "Reset Overrides produced no material transaction."
    }
    $resetResult = Get-LastMatch -Path $stdoutPath -Pattern $resetPattern
    if (($resetResult.Groups["before"].Value -eq "00000000" -and
            $resetResult.Groups["beforeTexture"].Value -eq "00000000") -or
        $resetResult.Groups["after"].Value -ne "00000000" -or
        $resetResult.Groups["afterTexture"].Value -ne "00000000" -or
        [int]$resetResult.Groups["undo"].Value -lt 1 -or
        $resetResult.Groups["redo"].Value -ne "0") {
        throw "Reset Overrides did not clear the active overrides while recording an undoable prior state."
    }

    $historyPattern =
        ("Native authoring material history: name=" + [Regex]::Escape($authoringName) +
        ' undo_x=(?<undoX>[-0-9.]+) redo_x=(?<redoX>[-0-9.]+) y=(?<y>[-0-9.]+) width=(?<width>[-0-9.]+) height=24\.0\.')
    $historyCount = Get-LogMatchCount -Path $stdoutPath -Pattern $historyPattern
    $historyFound = $false
    for ($historyScrollAttempt = 0; $historyScrollAttempt -lt 128 -and -not $historyFound; ++$historyScrollAttempt) {
        Send-HenkaAutomationScroll `
            -EventPath $automationInputPath `
            -X ($detailsX + $detailsWidth * 0.5) `
            -Y ($detailsY + $detailsHeight * 0.5) `
            -WheelDelta -1.0
        Start-Sleep -Milliseconds 100
        $historyFound = (Get-LogMatchCount -Path $stdoutPath -Pattern $historyPattern) -gt $historyCount
    }
    for ($historyScrollAttempt = 0; $historyScrollAttempt -lt 128 -and -not $historyFound; ++$historyScrollAttempt) {
        Send-HenkaAutomationScroll `
            -EventPath $automationInputPath `
            -X ($detailsX + $detailsWidth * 0.5) `
            -Y ($detailsY + $detailsHeight * 0.5) `
            -WheelDelta 1.0
        Start-Sleep -Milliseconds 100
        $historyFound = (Get-LogMatchCount -Path $stdoutPath -Pattern $historyPattern) -gt $historyCount
    }
    if (-not $historyFound) {
        throw "The visible material editor did not expose a fresh Undo Material control after Reset Overrides."
    }
    $history = Get-LastMatch -Path $stdoutPath -Pattern $historyPattern
    $undoStatePattern =
        'Material instance history: action=undo entity=\d+ override_mask=0x(?<override>[0-9A-Fa-f]+) texture_override_mask=0x(?<texture>[0-9A-Fa-f]+) undo_count=\d+ redo_count=\d+\.'
    $undoStateCount = Get-LogMatchCount -Path $stdoutPath -Pattern $undoStatePattern
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$history.Groups["undoX"].Value + [double]$history.Groups["width"].Value * 0.5) `
        -Y ([double]$history.Groups["y"].Value + 12.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $undoStateCount `
            -Pattern $undoStatePattern `
            -TimeoutMilliseconds 5000)) {
        throw "Undo Material did not restore the pre-reset material instance."
    }
    $undoState = Get-LastMatch -Path $stdoutPath -Pattern $undoStatePattern
    if ($undoState.Groups["override"].Value -ne $resetResult.Groups["before"].Value -or
        $undoState.Groups["texture"].Value -ne $resetResult.Groups["beforeTexture"].Value) {
        throw "Undo Material did not restore the exact override masks captured before Reset Overrides."
    }
    Write-Output "[pass] Reset Overrides participates in material undo history and restores the prior override masks."

    # The reset/history proof scrolls Object Details away from the texture rows.
    # Reacquire live Base Color picker geometry before the pre-existing utility
    # switch regressions instead of clicking coordinates captured before those
    # scroll operations.
    $pickerControlCount = Get-LogMatchCount -Path $stdoutPath -Pattern $pickerControlPattern
    $pickerControlFound = $false
    for ($pickerReacquireAttempt = 0; $pickerReacquireAttempt -lt 64 -and -not $pickerControlFound; ++$pickerReacquireAttempt) {
        Send-HenkaAutomationScroll `
            -EventPath $automationInputPath `
            -X ($detailsX + $detailsWidth * 0.5) `
            -Y ($detailsY + $detailsHeight * 0.5) `
            -WheelDelta 1.0
        Start-Sleep -Milliseconds 100
        $pickerControlFound = (Get-LogMatchCount -Path $stdoutPath -Pattern $pickerControlPattern) -gt $pickerControlCount
    }
    for ($pickerReacquireAttempt = 0; $pickerReacquireAttempt -lt 128 -and -not $pickerControlFound; ++$pickerReacquireAttempt) {
        Send-HenkaAutomationScroll `
            -EventPath $automationInputPath `
            -X ($detailsX + $detailsWidth * 0.5) `
            -Y ($detailsY + $detailsHeight * 0.5) `
            -WheelDelta -1.0
        Start-Sleep -Milliseconds 100
        $pickerControlFound = (Get-LogMatchCount -Path $stdoutPath -Pattern $pickerControlPattern) -gt $pickerControlCount
    }
    if (-not $pickerControlFound) {
        throw "The visible material editor did not republish Base Color picker geometry after the Reset/Undo history proof."
    }
    $pickerControl = Get-LastMatch -Path $stdoutPath -Pattern $pickerControlPattern

    # A keyboard Utility shortcut must not switch away from Assets while
    # leaving the slot-targeted texture transaction active and its Apply/
    # Cancel controls unreachable.
    $pickerBeginCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Material texture picker: action=begin entity=\d+ slot=Base Color\.'
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$pickerControl.Groups["x"].Value + 35.0) `
        -Y ([double]$pickerControl.Groups["y"].Value + 12.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerBeginCount `
            -Pattern 'Material texture picker: action=begin entity=\d+ slot=Base Color\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The visible Base Color texture picker could not be reopened for the utility-switch regression."
    }
    $pickerCancelCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Material texture picker: action=cancel reason=utility-change\.'
    Send-HenkaAutomationKey `
        -EventPath $automationInputPath `
        -KeyName "H"
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerCancelCount `
            -Pattern 'Material texture picker: action=cancel reason=utility-change\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The H Help hotkey changed the Utility destination without cancelling the active material texture pick."
    }
    Write-Output "[pass] H Help hotkey cancels an active material texture pick before hiding its Apply/Cancel controls."

    $utilityAssetsTab = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern 'Utility Assets tab: x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=(?<width>[-0-9.]+) height=24\.0\.'
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$utilityAssetsTab.Groups["x"].Value + [double]$utilityAssetsTab.Groups["width"].Value * 0.5) `
        -Y ([double]$utilityAssetsTab.Groups["y"].Value + 12.0)
    Start-Sleep -Milliseconds 150

    $pickerControlCount = Get-LogMatchCount -Path $stdoutPath -Pattern $pickerControlPattern
    $pickerControlFound = $false
    for ($pickerReacquireAttempt = 0; $pickerReacquireAttempt -lt 64 -and -not $pickerControlFound; ++$pickerReacquireAttempt) {
        Send-HenkaAutomationScroll `
            -EventPath $automationInputPath `
            -X ($detailsX + $detailsWidth * 0.5) `
            -Y ($detailsY + $detailsHeight * 0.5) `
            -WheelDelta 1.0
        Start-Sleep -Milliseconds 100
        $pickerControlFound = (Get-LogMatchCount -Path $stdoutPath -Pattern $pickerControlPattern) -gt $pickerControlCount
    }
    for ($pickerReacquireAttempt = 0; $pickerReacquireAttempt -lt 128 -and -not $pickerControlFound; ++$pickerReacquireAttempt) {
        Send-HenkaAutomationScroll `
            -EventPath $automationInputPath `
            -X ($detailsX + $detailsWidth * 0.5) `
            -Y ($detailsY + $detailsHeight * 0.5) `
            -WheelDelta -1.0
        Start-Sleep -Milliseconds 100
        $pickerControlFound = (Get-LogMatchCount -Path $stdoutPath -Pattern $pickerControlPattern) -gt $pickerControlCount
    }
    if (-not $pickerControlFound) {
        throw "The visible material editor did not republish Base Color picker geometry before the F2 utility-switch regression."
    }
    $pickerControl = Get-LastMatch -Path $stdoutPath -Pattern $pickerControlPattern

    $pickerBeginCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Material texture picker: action=begin entity=\d+ slot=Base Color\.'
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$pickerControl.Groups["x"].Value + 35.0) `
        -Y ([double]$pickerControl.Groups["y"].Value + 12.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerBeginCount `
            -Pattern 'Material texture picker: action=begin entity=\d+ slot=Base Color\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The visible Base Color texture picker could not be reopened for the F2 utility-switch regression."
    }
    $pickerCancelCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Material texture picker: action=cancel reason=utility-change\.'
    Send-HenkaAutomationKey `
        -EventPath $automationInputPath `
        -KeyName "F2"
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerCancelCount `
            -Pattern 'Material texture picker: action=cancel reason=utility-change\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The F2 Scene Legend hotkey changed the Utility destination without cancelling the active material texture pick."
    }
    Write-Output "[pass] F2 Scene Legend hotkey cancels an active material texture pick before hiding its Apply/Cancel controls."

    # The Tools subview is transient Assets-panel navigation. It must not stay
    # active when another utility is selected and a material picker later
    # returns to Assets, or it hides the picker's rows and transaction controls.
    $assetNavigationCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern $assetNavigationPattern
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$utilityAssetsTab.Groups["x"].Value + [double]$utilityAssetsTab.Groups["width"].Value * 0.5) `
        -Y ([double]$utilityAssetsTab.Groups["y"].Value + 12.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $assetNavigationCount `
            -Pattern $assetNavigationPattern `
            -TimeoutMilliseconds 5000)) {
        throw "The Assets Utility tab did not restore the Asset Browser before the Tools-state regression."
    }
    # The product telemetry intentionally reports picker geometry only when
    # entity, slot, or page changes. Advance one real picker page so the next
    # picker session has a distinct page transition to observe even though it
    # targets the same entity and slot.
    $pickerBeginCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Material texture picker: action=begin entity=\d+ slot=Base Color\.'
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$pickerControl.Groups["x"].Value + 35.0) `
        -Y ([double]$pickerControl.Groups["y"].Value + 12.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerBeginCount `
            -Pattern 'Material texture picker: action=begin entity=\d+ slot=Base Color\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The material texture picker could not open for Tools-state telemetry setup."
    }
    $pickerNavigationPattern =
        'Material texture picker navigation: entity=\d+ slot=Base Color page=(?<page>\d+)/(?<pageCount>\d+) next_x=(?<x>[-0-9.]+) next_y=(?<y>[-0-9.]+) enabled=(?<enabled>[01])\.'
    $pickerNavigation = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern $pickerNavigationPattern
    if ($pickerNavigation.Groups["enabled"].Value -ne "1") {
        throw "The material texture picker Next control was unavailable during telemetry setup."
    }
    $pickerNavigationCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern $pickerNavigationPattern
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$pickerNavigation.Groups["x"].Value) `
        -Y ([double]$pickerNavigation.Groups["y"].Value)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerNavigationCount `
            -Pattern $pickerNavigationPattern `
            -TimeoutMilliseconds 5000)) {
        throw "The material texture picker did not publish its telemetry-preparation page transition."
    }
    $pickerNavigation = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern $pickerNavigationPattern
    if ([int]$pickerNavigation.Groups["page"].Value -ne 2) {
        throw "The material texture picker telemetry setup did not advance to its second page."
    }
    $pickerCancelCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Material texture picker: action=cancel reason=utility-change\.'
    Send-HenkaAutomationKey `
        -EventPath $automationInputPath `
        -KeyName "H"
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerCancelCount `
            -Pattern 'Material texture picker: action=cancel reason=utility-change\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The material texture picker could not cancel after preparing distinct geometry telemetry."
    }
    $assetNavigationCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern $assetNavigationPattern
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$utilityAssetsTab.Groups["x"].Value + [double]$utilityAssetsTab.Groups["width"].Value * 0.5) `
        -Y ([double]$utilityAssetsTab.Groups["y"].Value + 12.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $assetNavigationCount `
            -Pattern $assetNavigationPattern `
            -TimeoutMilliseconds 5000)) {
        throw "Assets did not reopen after telemetry setup cancellation."
    }
    $toolsOpenCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Asset Browser Tools: action=open utility-navigation\.'
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ($utilityX + $utilityWidth - 49.0) `
        -Y ($utilityY + 50.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $toolsOpenCount `
            -Pattern 'Asset Browser Tools: action=open utility-navigation\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The Asset Browser Tools control did not open its utility-navigation subview."
    }
    Send-HenkaAutomationKey `
        -EventPath $automationInputPath `
        -KeyName "H"
    $pickerBeginCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Material texture picker: action=begin entity=\d+ slot=Base Color\.'
    $pickerNavigationCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Material texture picker navigation: entity=\d+ slot=Base Color page='
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$pickerControl.Groups["x"].Value + 35.0) `
        -Y ([double]$pickerControl.Groups["y"].Value + 12.0)
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerBeginCount `
            -Pattern 'Material texture picker: action=begin entity=\d+ slot=Base Color\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The material texture picker did not begin after returning from the Assets Tools subview."
    }
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerNavigationCount `
            -Pattern 'Material texture picker navigation: entity=\d+ slot=Base Color page=' `
            -TimeoutMilliseconds 5000)) {
        throw "The material texture pick began, but stale Assets Tools navigation hid the picker controls."
    }
    Save-ProbeWindowScreenshot `
        -Handle $capturedProcess.Process.MainWindowHandle `
        -Path (Join-Path $runtimeDirectory "material-texture-picker-after-tools-navigation.png")
    $pickerCancelCount = Get-LogMatchCount `
        -Path $stdoutPath `
        -Pattern 'Material texture picker: action=cancel reason=utility-change\.'
    Send-HenkaAutomationKey `
        -EventPath $automationInputPath `
        -KeyName "H"
    if (-not (Wait-LogMatchCountIncrease `
            -Path $stdoutPath `
            -InitialCount $pickerCancelCount `
            -Pattern 'Material texture picker: action=cancel reason=utility-change\.' `
            -TimeoutMilliseconds 5000)) {
        throw "The Tools-state picker regression could not return safely to another Utility."
    }
    Write-Output "[pass] Asset Browser Tools state is cleared when a material picker returns to Assets after a utility change."

    $projectControls = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern ("Native authoring project controls: name=" + [Regex]::Escape($authoringName) + ' save_x=(?<saveX>[-0-9.]+) save_y=(?<saveY>[-0-9.]+) reload_x=(?<reloadX>[-0-9.]+) reload_y=(?<reloadY>[-0-9.]+) width=(?<width>[-0-9.]+) height=24.0\.')
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X ([double]$projectControls.Groups["saveX"].Value + 24.0) `
        -Y ([double]$projectControls.Groups["saveY"].Value + 12.0)
    if (-not (Wait-FileContains -Path $stdoutPath -Pattern "Native authoring project request: save=1 reload=0 result=success" -TimeoutMilliseconds 8000)) {
        throw "The visible native project save did not complete."
    }

    # Save the document through its visible asset-level control after the
    # source/project save. This is the persistence boundary used to reopen the
    # complete asset, not the Object Details source reload control.
    $saveAssetTarget = Get-SceneObjectsControlTarget `
        -Path $stdoutPath -Id "save_asset" -ExpectedAssetOpen $true `
        -SceneObjects $sceneObjectsPanel `
        -FramebufferWidth $framebufferWidth -FramebufferHeight $framebufferHeight
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X $saveAssetTarget.X `
        -Y $saveAssetTarget.Y
    if (-not (Wait-FileContains -Path $stdoutPath -Pattern "Native asset document: name=.* action=saved parts=1" -TimeoutMilliseconds 8000)) {
        throw "The visible native asset save did not complete."
    }

    $closeAssetTarget = Get-SceneObjectsControlTarget `
        -Path $stdoutPath -Id "close_asset" -ExpectedAssetOpen $true `
        -SceneObjects $sceneObjectsPanel `
        -FramebufferWidth $framebufferWidth -FramebufferHeight $framebufferHeight
    Send-HenkaAutomationClick `
        -EventPath $automationInputPath `
        -X $closeAssetTarget.X `
        -Y $closeAssetTarget.Y
    if (-not (Wait-FileContains -Path $stdoutPath -Pattern "Native asset document: name=.* action=closed parts=1" -TimeoutMilliseconds 8000)) {
        throw "The visible native asset close did not complete."
    }

    # Reopen through the visible Open Asset control, then make a second visible
    # component edit. The save/reload boundary is therefore exercised before
    # the final edit, not only at process shutdown.
    $openAssetTarget = Get-SceneObjectsControlTarget `
        -Path $stdoutPath -Id "open_asset" -ExpectedAssetOpen $false `
        -SceneObjects $sceneObjectsPanel `
        -FramebufferWidth $framebufferWidth -FramebufferHeight $framebufferHeight
    Send-HenkaAutomationClick -EventPath $automationInputPath -X $openAssetTarget.X -Y $openAssetTarget.Y
    if (-not (Wait-FileContains -Path $stdoutPath -Pattern "Native asset document: name=.* action=opened parts=1" -TimeoutMilliseconds 8000)) {
        throw "The visible native asset reopen did not complete."
    }
    $reopenedDisclosure = Get-LastMatch `
        -Path $stdoutPath `
        -Pattern ("Native authoring disclosure: name=" + [Regex]::Escape($authoringName) + ' x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=(?<width>[-0-9.]+) height=28.0 expanded=0\.')
    Click-LoggedControl `
        -LogPath $stdoutPath `
        -EventPath $automationInputPath `
        -Pattern ("Native authoring disclosure: name=" + [Regex]::Escape($authoringName) + ' x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=(?<width>[-0-9.]+) height=28.0 expanded=0\.') `
        -XGroup "x" -YGroup "y" -XOffset 100.0 -YOffset 14.0
    if (-not (Wait-FileContains -Path $stdoutPath -Pattern ("Native authoring disclosure: name=" + [Regex]::Escape($authoringName) + ' .* expanded=1\.') -TimeoutMilliseconds 5000)) {
        throw "The visible native authoring disclosure did not expand after reopen."
    }
    Click-LoggedControl `
        -LogPath $stdoutPath `
        -EventPath $automationInputPath `
        -Pattern ("Native authoring face controls: name=" + [Regex]::Escape($authoringName) + ' face_x=(?<x>[-0-9.]+) face_y=(?<y>[-0-9.]+) width=88.0 height=24.0\.') `
        -XGroup "x" -YGroup "y"
    Send-HenkaAutomationKey -EventPath $automationInputPath -KeyName "F"
    Start-Sleep -Milliseconds 450
    $reopenedPickPattern = "Native authoring component picked: name=" + [Regex]::Escape($authoringName) + ' .* mode=face .* selected=1'
    $reopenedPicked = $false
    for ($xStep = 5; $xStep -le 6 -and -not $reopenedPicked; $xStep += 1) {
        for ($yStep = 3; $yStep -le 4 -and -not $reopenedPicked; $yStep += 1) {
            $reopenedPickCount = Get-LogMatchCount -Path $stdoutPath -Pattern $reopenedPickPattern
            $reopenedPickX = [double]($viewportX + $viewportWidth * ([double]$xStep / 10.0))
            $reopenedPickY = [double]($viewportY + $viewportHeight * ([double]$yStep / 10.0))
            Send-HenkaAutomationClick -EventPath $automationInputPath -X $reopenedPickX -Y $reopenedPickY
            $reopenedPicked = Wait-LogMatchCountIncrease `
                -Path $stdoutPath `
                -InitialCount $reopenedPickCount `
                -Pattern $reopenedPickPattern `
                -TimeoutMilliseconds 750
        }
    }
    if (-not $reopenedPicked) {
        throw "The visible reopened asset did not produce a fresh selected face before re-edit."
    }
    $null = Ensure-VisibleDetailsAuthoringControl -ObjectName $authoringName
    Invoke-VisibleFaceExtrude `
        -Pattern 'Native authoring face edit tools: name=(?<name>.+?) extrude_x=(?<x>[-0-9.]+) inset_x=(?<inset>[-0-9.]+) y=(?<y>[-0-9.]+) width=' `
        -XGroup "x" -YGroup "y" `
        -FailureMessage "The post-reload visible edit did not commit successfully."

    $manifest = Join-Path $runtimeDirectory ("user\saves\$assetName.asset")
    if (-not (Test-Path -LiteralPath $manifest -PathType Leaf)) {
        throw "The visible authoring workflow did not leave a persisted manifest."
    }
    $manifestText = [System.IO.File]::ReadAllText($manifest)
    foreach ($requiredLine in @(
        "asset.version=5",
        "asset.name=$assetName",
        "asset.part_count=1",
        "part.0.primitive=5",
        "asset.provenance=HENKA_PRODUCT_NATIVE_AUTHORED")) {
        if (-not $manifestText.Contains($requiredLine)) {
            throw "The persisted native asset manifest was missing: $requiredLine"
        }
    }

    Write-Output "[pass] Product-native workflow: in-panel Asset Browser Retry failure/recovery, explicit primitive-gallery startup, authored mesh editing/history/persistence, and slot-targeted texture picker Apply completed."
    Write-Output "[pass] Evidence scope: PRODUCT_NATIVE_GENERIC; the bounded --primitive-gallery fixture supplied the texture sample, with no Giraffe/Rocket showcase dependency."
    Write-Output "[pass] Runtime evidence retained: $runtimeDirectory"
}
finally {
    if ($null -eq $previousAutomationOwned) {
        Remove-Item Env:HENKA_AUTOMATION_INPUT_OWNED -ErrorAction SilentlyContinue
    }
    else {
        $env:HENKA_AUTOMATION_INPUT_OWNED = $previousAutomationOwned
    }
    if ($null -eq $previousAutomationDiagnostics) {
        Remove-Item Env:HENKA_AUTOMATION_DIAGNOSTICS -ErrorAction SilentlyContinue
    }
    else {
        $env:HENKA_AUTOMATION_DIAGNOSTICS = $previousAutomationDiagnostics
    }
    if ($null -eq $previousAutomationFile) {
        Remove-Item Env:HENKA_AUTOMATION_INPUT_FILE -ErrorAction SilentlyContinue
    }
    else {
        $env:HENKA_AUTOMATION_INPUT_FILE = $previousAutomationFile
    }
    if ($null -ne $capturedProcess) {
        Close-HenkaCapturedProcess -CapturedProcess $capturedProcess
    }
}
