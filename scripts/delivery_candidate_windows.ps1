param(
    [Parameter(Mandatory = $true)][ValidateSet('Create','Verify')][string]$Mode,
    [Parameter(Mandatory = $true)][string]$CandidateDirectory,
    [string]$ExpectedCandidateAttempt = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'henka_script_common.ps1')
. (Join-Path $PSScriptRoot 'henka_delivery_candidate.ps1')

# This wrapper is a non-deploying CI action. The archive engine is separately
# testable with safe disposable fixture packages on either host PowerShell.
if ($env:GITHUB_ACTIONS -ne 'true' -or [string]::IsNullOrWhiteSpace($env:RUNNER_TEMP) -or
    $env:GITHUB_RUN_ID -notmatch '^\d+$' -or $env:GITHUB_RUN_ATTEMPT -notmatch '^\d+$' -or
    $env:GITHUB_SHA -notmatch '^[0-9a-f]{40}$') {
    throw 'This delivery entry point requires an exact hosted CI run identity.'
}
$repo = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$source = Get-HenkaSourceIdentity -RepoRoot $repo
if ($source.source_state -cne 'clean' -or $source.commit_sha -cne $env:GITHUB_SHA) {
    throw 'Delivery requires a clean checkout of the exact hosted candidate.'
}
$git = Get-HenkaGitPath
$tree = ([string](& $git -C $repo rev-parse 'HEAD^{tree}')).Trim()
if ($LASTEXITCODE -ne 0 -or $tree -notmatch '^[0-9a-f]{40}$') { throw 'Candidate tree identity failed.' }
$run = [string]$env:GITHUB_RUN_ID
$attempt = [string]$env:GITHUB_RUN_ATTEMPT
# A failed-job rerun can retain a still-accessible successful Release job
# artifact from an earlier attempt of the SAME workflow run and commit.
# The actual upstream output supplies its attempt; no cross-run reuse.
if (-not [string]::IsNullOrWhiteSpace($ExpectedCandidateAttempt)) {
    if ($Mode -ne 'Verify' -or $ExpectedCandidateAttempt -notmatch '^[1-9][0-9]*$' -or
        [long]$ExpectedCandidateAttempt -gt [long]$env:GITHUB_RUN_ATTEMPT) {
        throw 'Invalid expected candidate attempt.'
    }
    $attempt = $ExpectedCandidateAttempt
}
$identity = [string]$source.source_identity
$candidate = [IO.Path]::GetFullPath($CandidateDirectory)
$temp = [IO.Path]::GetFullPath($env:RUNNER_TEMP).TrimEnd([char[]]@('/', '\'))
if (-not [string]::Equals((Split-Path -Parent $candidate),$temp,[StringComparison]::OrdinalIgnoreCase)) {
    throw 'Candidate directory must be a direct child of the runner temporary root.'
}
if ((Get-Item -LiteralPath $temp -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
    throw 'Runner temporary root must not be a reparse point.'
}
if ($Mode -eq 'Verify') {
    $null = Assert-HenkaDeliveryCandidate -Directory $candidate -Commit $source.commit_sha -Tree $tree -SourceIdentity $identity -RunId $run -RunAttempt $attempt
    Write-Host '[pass] Downloaded exact Release delivery archives and every member validated.'
    return
}
if (Test-Path -LiteralPath $candidate) { throw 'Refusing to replace an existing delivery directory.' }
$stage = Join-Path $temp ('.henka-delivery-stage-' + [Guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $stage
try {
    $packages = @(
        New-HenkaDeliveryPackageArchive -PackageRoot (Get-HenkaPackageRoot -RepositoryRoot $repo -PackageName HenkaSandbox3D) -PackageName HenkaSandbox3D -OutputDirectory $stage -Commit $source.commit_sha -SourceIdentity $identity
        New-HenkaDeliveryPackageArchive -PackageRoot (Get-HenkaPackageRoot -RepositoryRoot $repo -PackageName HenkaDedicatedServer) -PackageName HenkaDedicatedServer -OutputDirectory $stage -Commit $source.commit_sha -SourceIdentity $identity
    )
    $m = [ordered]@{
        schema_version=1; scope='windows-x64-release-candidate'; source_commit=$source.commit_sha
        source_tree=$tree; source_identity=$identity; run_id=$run; run_attempt=$attempt
        distribution='Candidate only. Delivery readiness requires all exact workflow jobs; no public release or deployment.'
        packages=$packages
    }
    $manifestPath = Join-Path $stage 'candidate.json'
    [IO.File]::WriteAllText($manifestPath, (($m | ConvertTo-Json -Depth 8) + [Environment]::NewLine), [Text.UTF8Encoding]::new($false))
    $sums = @($packages | ForEach-Object { "$($_.sha256) *$($_.file)" }) + "$(Get-HenkaDeliveryHash $manifestPath) *candidate.json"
    [IO.File]::WriteAllLines((Join-Path $stage 'SHA256SUMS'),[string[]]$sums,[Text.UTF8Encoding]::new($false))
    $null = Assert-HenkaDeliveryCandidate -Directory $stage -Commit $source.commit_sha -Tree $tree -SourceIdentity $identity -RunId $run -RunAttempt $attempt
    [IO.Directory]::Move($stage,$candidate)
    Write-Host '[pass] Exact clean Release package archives and checksum manifest verified.'
}
finally {
    if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
}
