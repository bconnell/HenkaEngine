Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'henka_script_common.ps1')
. (Join-Path $PSScriptRoot 'henka_prepared_validation.ps1')

# Isolated byte fixture: no compiler or native test is replaced in CI.
function Assert-Rejected {
    param([scriptblock]$Action,[string]$Name)
    $denied=$false
    try { & $Action | Out-Null } catch { $denied=$true }
    if (!$denied) { throw "Prepared validation negative control unexpectedly admitted: $Name" }
}
$owned=Join-Path ([IO.Path]::GetTempPath()) ("henka-prepared-validation-" + [guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $owned -ErrorAction Stop
try {
    $script:fixtureSource=[pscustomobject]@{commit_sha='source-commit';source_state='clean';source_identity='source-identity'}
    $script:fixtureArtifact=Join-Path $owned 'sandbox.exe'
    $testBinary=Join-Path $owned 'native-tests.exe'
    $runtimeLibrary=Join-Path $owned 'pinned-runtime.dll'
    Write-HenkaUtf8NoBom -Path $runtimeLibrary -Text 'runtime fixture bytes'
    Write-HenkaUtf8NoBom -Path $fixtureArtifact -Text 'sandbox fixture bytes'
    Write-HenkaUtf8NoBom -Path $testBinary -Text 'native test fixture bytes'
    $manifest=[ordered]@{schema_version=3;commit_sha=$fixtureSource.commit_sha;source_state=$fixtureSource.source_state;
        source_identity=$fixtureSource.source_identity;configuration='Debug';artifact_kind='executable';
        artifact_relative_path='examples/sandbox3d/Debug/henka_sandbox3d.exe';artifact_sha256=(Get-FileHash -LiteralPath $fixtureArtifact -Algorithm SHA256).Hash}
    $manifestPath=Join-Path $owned 'henka-build-info.json'
    Write-HenkaUtf8NoBom -Path $manifestPath -Text ($manifest | ConvertTo-Json -Compress)
    $script:fixtureListing=[ordered]@{kind='ctestInfo'; tests=@(
        [ordered]@{name='native';command=@($testBinary,'--exact')},
        [ordered]@{name='script';command=@('powershell.exe','-File','source.ps1')}
    )}
    # These controlled fixture inputs do not override real workflow execution.
    function Get-HenkaSourceIdentity { param([string]$RepoRoot) return $script:fixtureSource }
    function Get-HenkaBuildArtifact { param([string]$BuildRoot,[string]$Configuration) return [pscustomobject]@{Path=$script:fixtureArtifact;Kind='executable'} }
    function Get-HenkaCTestJsonListing { param([string]$BuildRoot,[string]$Configuration) return ($script:fixtureListing | ConvertTo-Json -Depth 8 -Compress) }

    $before=Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Debug
    if ($before.TestCount -ne 2) { throw 'Expected exact two-case fixture.' }
    $again=Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Debug
    if ($before.Identity -cne $again.Identity) { throw 'Unchanged exact snapshot differs.' }

    $script:fixtureSource.source_identity='changed'
    Assert-Rejected {Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Debug} 'changed source'
    $script:fixtureSource.source_identity='source-identity'
    Assert-Rejected {Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Release} 'different configuration'
    Write-HenkaUtf8NoBom -Path $fixtureArtifact -Text 'changed sandbox'
    Assert-Rejected {Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Debug} 'changed executable'
    Write-HenkaUtf8NoBom -Path $fixtureArtifact -Text 'sandbox fixture bytes'
    $script:fixtureListing.tests[0].command[1]='--different'
    $changed=Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Debug
    if ($before.Identity -ceq $changed.Identity) { throw 'A changed CTest argument did not change inventory identity.' }
    $script:fixtureListing.tests[0].command[1]='--exact'
    Write-HenkaUtf8NoBom -Path $testBinary -Text 'changed test bytes'
    $changed=Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Debug
    if ($before.Identity -ceq $changed.Identity) { throw 'A changed registered native test executable did not change identity.' }
    Write-HenkaUtf8NoBom -Path $testBinary -Text 'native test fixture bytes'
    Write-HenkaUtf8NoBom -Path $runtimeLibrary -Text 'changed runtime bytes'
    $changed=Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Debug
    if ($before.Identity -ceq $changed.Identity) { throw 'A changed app-local runtime library did not change identity.' }
    Write-HenkaUtf8NoBom -Path $runtimeLibrary -Text 'runtime fixture bytes'
    $script:fixtureListing.tests[1].name='native'
    Assert-Rejected {Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Debug} 'duplicate registered test'
    $script:fixtureListing.tests[1].name='script'
    $script:fixtureListing.tests[1].Remove('command')
    Assert-Rejected {Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Debug} 'missing command'
    $script:fixtureListing.tests=@()
    Assert-Rejected {Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Debug} 'empty inventory'
    Remove-Item -LiteralPath $manifestPath
    Assert-Rejected {Get-HenkaPreparedValidationSnapshot -RepoRoot $owned -BuildRoot $owned -Configuration Debug} 'missing provenance'
    Write-Output '[pass] Exact prepared validation admission and inventory mutation controls passed.'

    # CTest renames LastTest.log.tmp only after completion. Exercise both
    # failure artifacts and a retained incomplete attempt without importing
    # stale output from a previous execution of the same prepared build.
    $temporary=Join-Path $owned 'Testing/Temporary'
    $evidence=Join-Path $owned 'ctest-evidence'
    $null=New-Item -ItemType Directory -Path $temporary -Force
    $null=New-Item -ItemType Directory -Path $evidence
    $started=[DateTime]::UtcNow.AddSeconds(-10)
    $stale=Join-Path $temporary 'LastTest.log'
    Write-HenkaUtf8NoBom -Path $stale -Text 'stale earlier attempt'
    (Get-Item -LiteralPath $stale).LastWriteTimeUtc=$started.AddMinutes(-1)
    Write-HenkaUtf8NoBom -Path (Join-Path $temporary 'LastTest.log.tmp') -Text 'partial current attempt'
    Write-HenkaUtf8NoBom -Path (Join-Path $temporary 'LastTestsFailed.log') -Text 'current result'
    $retained=@(Copy-HenkaCTestAttemptEvidence -BuildRoot $owned -EvidenceDirectory $evidence -StartedUtc $started)
    if ($retained.Count -ne 2 -or 'LastTest.log.tmp' -notin $retained -or 'LastTestsFailed.log' -notin $retained -or
        (Test-Path -LiteralPath (Join-Path $evidence 'LastTest.log'))) {
        throw 'CTest attempt retention lost partial evidence or imported stale output.'
    }
    foreach ($name in $retained) {
        if ((Get-FileHash -LiteralPath (Join-Path $temporary $name)).Hash -cne
            (Get-FileHash -LiteralPath (Join-Path $evidence $name)).Hash) {
            throw "CTest attempt evidence changed during retention: $name"
        }
    }
    Write-HenkaUtf8NoBom -Path $stale -Text 'completed current attempt'
    $retained=@(Copy-HenkaCTestAttemptEvidence -BuildRoot $owned -EvidenceDirectory $evidence -StartedUtc $started)
    if ('LastTest.log' -notin $retained -or
        (Get-Content -LiteralPath (Join-Path $evidence 'LastTest.log') -Raw) -cne 'completed current attempt') {
        throw 'CTest attempt retention lost completed LastTest.log.'
    }
    Write-Output '[pass] CTest attempt evidence preserves current completed/partial logs and rejects stale logs.'

} finally {
    Remove-Item -LiteralPath $owned -Recurse -Force
}
