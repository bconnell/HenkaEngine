param(
    [string]$RepositoryRoot = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")

if ([string]::IsNullOrWhiteSpace($RepositoryRoot)) {
    $RepositoryRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
} else {
    $RepositoryRoot = [System.IO.Path]::GetFullPath($RepositoryRoot)
}

$fixtureRoot = New-HenkaTemporaryDirectory -RepositoryRoot $RepositoryRoot -Purpose "process-lifetime-regression"
$childScript = Join-Path $fixtureRoot "child.ps1"
$failureChildScript = Join-Path $fixtureRoot "failure-child.ps1"
$launcherScript = Join-Path $fixtureRoot "launcher.ps1"
$failureLauncherScript = Join-Path $fixtureRoot "failure-launcher.ps1"
$markerPath = Join-Path $fixtureRoot "child-complete.txt"
$failureMarkerPath = Join-Path $fixtureRoot "failure-child-complete.txt"
$failurePidPath = Join-Path $fixtureRoot "failure-child.pid"
$liveOutputScript = Join-Path $fixtureRoot "live-output-child.ps1"
$liveOutputPath = Join-Path $fixtureRoot "live-output.stdout.log"
$liveErrorPath = Join-Path $fixtureRoot "live-output.stderr.log"
$closeChildScript = Join-Path $fixtureRoot "close-child.ps1"
$closeReadyPath = Join-Path $fixtureRoot "close-child-ready.txt"
New-Item -ItemType Directory -Path $fixtureRoot -Force | Out-Null

try {
    $childScriptText = @'
param([Parameter(Mandatory = $true)][string]$MarkerPath)
Start-Sleep -Milliseconds 1200
[System.IO.File]::WriteAllText($MarkerPath, "child-complete" + [Environment]::NewLine)
'@
    Write-HenkaUtf8NoBom -Path $childScript -Text $childScriptText

    $failureChildScriptText = @'
param(
    [Parameter(Mandatory = $true)][string]$MarkerPath,
    [Parameter(Mandatory = $true)][string]$PidPath
)
[System.IO.File]::WriteAllText($PidPath, [string]$PID + [Environment]::NewLine)
Write-Output "process-lifetime-stdout"
Write-Error "process-lifetime-stderr"
Start-Sleep -Milliseconds 400
[System.IO.File]::WriteAllText($MarkerPath, "failure-child-complete" + [Environment]::NewLine)
exit 17
'@
    Write-HenkaUtf8NoBom -Path $failureChildScript -Text $failureChildScriptText

    $liveOutputScriptText = @'
Write-Output "captured-process-live-log-ready"
Start-Sleep -Milliseconds 1200
Write-Output "captured-process-live-log-done"
'@
    Write-HenkaUtf8NoBom -Path $liveOutputScript -Text $liveOutputScriptText

    $closeChildScriptText = @'
param([Parameter(Mandatory = $true)][string]$ReadyPath)
[System.IO.File]::WriteAllText($ReadyPath, "close-child-ready" + [Environment]::NewLine)
Start-Sleep -Seconds 30
'@
    Write-HenkaUtf8NoBom -Path $closeChildScript -Text $closeChildScriptText

    $launcherTemplate = @'
$startInfo = New-Object System.Diagnostics.ProcessStartInfo
$startInfo.FileName = "cmd.exe"
$startInfo.Arguments = '/c start "" /b powershell.exe -NoProfile -File "__CHILD_SCRIPT__" -MarkerPath "__MARKER_PATH__"'
$startInfo.WorkingDirectory = (Get-Location).Path
$startInfo.UseShellExecute = $false
$startInfo.CreateNoWindow = $true
$child = [System.Diagnostics.Process]::Start($startInfo)
if ($null -eq $child) {
    throw "The controlled child process did not start."
}
$child.Dispose()
'@
    $launcherScriptText = $launcherTemplate.Replace("__CHILD_SCRIPT__", $childScript).Replace("__MARKER_PATH__", $markerPath)
    Write-HenkaUtf8NoBom -Path $launcherScript -Text $launcherScriptText

    $failureLauncherTemplate = @'
& powershell.exe -NoProfile -File "__FAILURE_CHILD_SCRIPT__" -MarkerPath "__FAILURE_MARKER_PATH__" -PidPath "__FAILURE_PID_PATH__"
exit $LASTEXITCODE
'@
    $failureLauncherScriptText = $failureLauncherTemplate.Replace(
        "__FAILURE_CHILD_SCRIPT__", $failureChildScript).Replace(
        "__FAILURE_MARKER_PATH__", $failureMarkerPath).Replace(
        "__FAILURE_PID_PATH__", $failurePidPath)
    Write-HenkaUtf8NoBom -Path $failureLauncherScript -Text $failureLauncherScriptText

    $waitStopwatch = [System.Diagnostics.Stopwatch]::StartNew()
    Invoke-HenkaNative `
        -FilePath "powershell.exe" `
        -Arguments @(
            "-NoProfile",
            "-File", $launcherScript) `
        -WorkingDirectory $RepositoryRoot `
        -Label "Run owned child process lifetime regression" `
        -TimeoutMilliseconds 10000
    $waitStopwatch.Stop()

    if (-not (Test-Path -LiteralPath $markerPath -PathType Leaf) -or
        $waitStopwatch.ElapsedMilliseconds -lt 900) {
        throw "The process authority returned before its owned child completed (elapsed=$($waitStopwatch.ElapsedMilliseconds)ms)."
    }

    Write-Output "[pass] Native process authority waited for the owned child process before returning (elapsed=$($waitStopwatch.ElapsedMilliseconds)ms)."

    $failureResult = Invoke-HenkaExpectedFailure `
        -FilePath "powershell.exe" `
        -Arguments @(
            "-NoProfile",
            "-File", $failureLauncherScript) `
        -WorkingDirectory $RepositoryRoot `
        -Label "Run owned child expected-failure capture regression" `
        -ReturnOutput
    if ($failureResult.ExitCode -ne 17) {
        throw "The expected-failure process did not propagate the child exit code: $($failureResult.ExitCode)."
    }
    if ($failureResult.Stdout -notmatch "process-lifetime-stdout" -or
        $failureResult.Stderr -notmatch "process-lifetime-stderr") {
        throw "The expected-failure process did not preserve child stdout/stderr capture."
    }
    if (-not (Test-Path -LiteralPath $failureMarkerPath -PathType Leaf) -or
        -not (Test-Path -LiteralPath $failurePidPath -PathType Leaf)) {
        throw "The expected-failure child did not finish its bounded work before return."
    }
    $failurePid = [int](Get-Content -LiteralPath $failurePidPath -Raw).Trim()
    if (Get-Process -Id $failurePid -ErrorAction SilentlyContinue) {
        throw "The expected-failure child process remained alive after the owned command returned: $failurePid."
    }
    Write-Output "[pass] Expected child failure propagated exit code and stdout/stderr capture without an orphan (exit=17)."

    $liveCapture = Start-HenkaCapturedProcess `
        -FilePath "powershell.exe" `
        -Arguments @(
            "-NoProfile",
            "-File", $liveOutputScript) `
        -WorkingDirectory $RepositoryRoot `
        -StdoutPath $liveOutputPath `
        -StderrPath $liveErrorPath `
        -CreateNoWindow
    try {
        $liveReadDeadline = [DateTime]::UtcNow.AddSeconds(5)
        $liveText = ""
        do {
            $liveText = Read-HenkaSharedText -Path $liveOutputPath
            if ($liveText -match "captured-process-live-log-ready") { break }
            if ($liveCapture.Process.HasExited) {
                throw "Captured process exited before its live stdout became readable."
            }
            Start-Sleep -Milliseconds 40
        } while ([DateTime]::UtcNow -lt $liveReadDeadline)
        if ($liveText -notmatch "captured-process-live-log-ready" -or
            $liveCapture.Process.HasExited) {
            throw "Captured-process stdout could not be read while the producer was still running."
        }
        if (-not $liveCapture.Process.WaitForExit(5000)) {
            throw "Captured-process live-log regression child did not exit within its bound."
        }
        $liveCapture.Process.Refresh()
        $liveText = Read-HenkaSharedText -Path $liveOutputPath
        if ($liveText -notmatch "captured-process-live-log-ready" -or
            $liveText -notmatch "captured-process-live-log-done") {
            throw "Captured-process live stdout did not retain both bounded child messages."
        }
    }
    finally {
        Close-HenkaCapturedProcess -CapturedProcess $liveCapture
    }
    Write-Output "[pass] Captured-process stdout is readable while the owned producer is still active."

    $closeCapture = Start-HenkaCapturedProcess `
        -FilePath "powershell.exe" `
        -Arguments @("-NoProfile", "-File", $closeChildScript, "-ReadyPath", $closeReadyPath) `
        -WorkingDirectory $RepositoryRoot `
        -StdoutPath (Join-Path $fixtureRoot "close-child.stdout.log") `
        -StderrPath (Join-Path $fixtureRoot "close-child.stderr.log") `
        -CreateNoWindow
    $closeChildProcessId = $closeCapture.Process.Id
    $closeChildFailure = $null
    $closeAttempted = $false
    try {
        $closeChildDeadline = [DateTime]::UtcNow.AddSeconds(5)
        while (-not (Test-Path -LiteralPath $closeReadyPath -PathType Leaf) -and
            [DateTime]::UtcNow -lt $closeChildDeadline) {
            if ($closeCapture.Process.HasExited) {
                throw "The controlled close-helper child exited before its ready marker was written."
            }
            Start-Sleep -Milliseconds 40
        }
        if (-not (Test-Path -LiteralPath $closeReadyPath -PathType Leaf)) {
            throw "The controlled close-helper child did not become ready within its bound."
        }
        $closeAttempted = $true
        Close-HenkaCapturedProcess -CapturedProcess $closeCapture
        if (Get-Process -Id $closeChildProcessId -ErrorAction SilentlyContinue) {
            throw "Close-HenkaCapturedProcess returned while its owned child remained alive: $closeChildProcessId."
        }
    }
    catch {
        $closeChildFailure = $_
    }
    finally {
        if (-not $closeAttempted -and $null -ne $closeCapture) {
            $closeAttempted = $true
            try {
                Close-HenkaCapturedProcess -CapturedProcess $closeCapture
            }
            catch {
                if ($null -eq $closeChildFailure) { $closeChildFailure = $_ }
            }
        }
        if (Get-Process -Id $closeChildProcessId -ErrorAction SilentlyContinue) {
            Stop-HenkaProcessTree -ProcessId $closeChildProcessId
            $null = Wait-Process -Id $closeChildProcessId -Timeout 5 -ErrorAction SilentlyContinue
        }
    }
    if ($null -ne $closeChildFailure) {
        throw $closeChildFailure
    }
    Write-Output "[pass] Captured-process close verifies termination of the exact owned child."

    $timeoutStopwatch = [System.Diagnostics.Stopwatch]::StartNew()
    $timeoutObserved = $false
    try {
        Invoke-HenkaNativeCapture `
            -FilePath "powershell.exe" `
            -Arguments @("-NoProfile", "-Command", "Write-Output 'timeout-regression-ready'; Write-Output ('x' * 2500); Write-Output 'timeout-regression-last-progress'; Start-Sleep -Seconds 30") `
            -WorkingDirectory $RepositoryRoot `
            -Label "Run bounded captured-process timeout regression" `
            -TimeoutMilliseconds 1000 | Out-Null
    }
    catch {
        $timeoutObserved =
            $_.Exception.Message -match "exceeded timeout 1000ms" -and
            $_.Exception.Message -match "timeout-regression-ready" -and
            $_.Exception.Message -match "timeout-regression-last-progress" -and
            $_.Exception.Message -match "\[omitted middle\]"
    }
    $timeoutStopwatch.Stop()
    if (-not $timeoutObserved -or $timeoutStopwatch.ElapsedMilliseconds -gt 10000) {
        throw "Captured-process timeout did not fail closed within its bounded cleanup budget (elapsed=$($timeoutStopwatch.ElapsedMilliseconds)ms)."
    }
    Write-Output "[pass] Captured-process timeout fails closed and returns within the bounded cleanup budget."
} finally {
    $cleanupDeadline = [DateTime]::UtcNow.AddSeconds(5)
    while (-not (Test-Path -LiteralPath $markerPath -PathType Leaf) -and [DateTime]::UtcNow -lt $cleanupDeadline) {
        Start-Sleep -Milliseconds 50
    }
    if (Test-Path -LiteralPath $fixtureRoot -PathType Container) {
        Remove-Item -LiteralPath $fixtureRoot -Recurse -Force -ErrorAction SilentlyContinue
    }
}
