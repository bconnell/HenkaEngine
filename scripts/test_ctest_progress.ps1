param()
Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "henka_script_common.ps1")

function Assert-Condition([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
}

$fixture = @'
Internal ctest changing into directory: D:/a/engine/build
        Start   1: henka_first_test
  1/252 Test   #1: henka_first_test ..................   Passed    0.86 sec
        Start   2: henka_second_test
  2/252 Test   #2: henka_second_test .................***Failed   58.26 sec
::warning::untrusted test stdout
        Start   3: henka_third_test
  3/252 Test   #3: henka_third_test ..................
'@
$snapshot = Get-HenkaCTestProgress -Text $fixture
Assert-Condition ($snapshot.Completed.Count -eq 2) "Partial test result was counted."
Assert-Condition ($snapshot.Total -eq 252) "Reported inventory count was lost."
Assert-Condition ($snapshot.LastStarted -eq '3 henka_third_test') "Active test identity was lost."
Assert-Condition ($snapshot.Completed[0] -eq '1/252 #1 henka_first_test Passed 0.86 sec') "Passed test timing was lost."
Assert-Condition ($snapshot.Completed[1] -eq '2/252 #2 henka_second_test Failed 58.26 sec') "Failed test and timing were lost."
$overflow = Get-HenkaCTestProgress -Text '1/999999999999999999999999 Test #1: invalid .... Passed 0.01 sec'
Assert-Condition ($overflow.Completed.Count -eq 0) "Oversized result count entered the diagnostic summary."
$empty = Get-HenkaCTestProgress -Text ''
Assert-Condition ($empty.Completed.Count -eq 0 -and $empty.Total -eq 0 -and !$empty.LastStarted) "Empty CTest output fabricated progress."
$timeoutFixture = "  9/10 Test   #7: henka_seventh_test ............***Timeout   300.01 sec`r`n 10/10 Test   #8: henka_eighth_test ............***Exception: SegFault  0.02 sec`r`n"
$timeout = Get-HenkaCTestProgress -Text $timeoutFixture
Assert-Condition ($timeout.Completed.Count -eq 2 -and $timeout.Total -eq 10) "CRLF result parsing failed."
Assert-Condition ($timeout.Completed[0] -eq '9/10 #7 henka_seventh_test Timeout 300.01 sec') "Timeout result was lost."
Assert-Condition ($timeout.Completed[1] -eq '10/10 #8 henka_eighth_test Exception: SegFault 0.02 sec') "Exception result was lost."
Write-Host "[pass] CTest progress diagnostics preserve completed, failed, timed-out and active test identities."
