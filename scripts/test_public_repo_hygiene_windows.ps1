param(
    [string]$RepositoryRoot = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")

if ([string]::IsNullOrWhiteSpace($RepositoryRoot)) {
    $RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
} else {
    $RepositoryRoot = (Resolve-Path $RepositoryRoot).Path
}

$hygieneScript = Join-Path $RepositoryRoot "scripts\check_public_repo_hygiene.ps1"

$probeCases = @(
    [pscustomobject]@{
        Name = "internal-development-wording-1"
        RuleName = "internal development wording 1"
        Text = -join @(
            [char]97, [char]103, [char]101, [char]110, [char]116, [char]105, [char]99,
            [char]32, [char]119, [char]111, [char]114, [char]107, [char]101, [char]114,
            [char]115
        )
        FailureMessage = "The public-content gate accepted internal development-process wording."
        PassMessage = "[pass] Public-content regression rejected internal development-process wording."
    }
    [pscustomobject]@{
        Name = "internal-development-wording-3"
        RuleName = "internal development wording 3"
        Text = -join @(
            [char]97, [char]103, [char]101, [char]110, [char]116, [char]45, [char]114,
            [char]111, [char]108, [char]101, [char]32, [char]108, [char]97, [char]110,
            [char]103, [char]117, [char]97, [char]103, [char]101
        )
        FailureMessage = "The public-content gate accepted internal development-process wording."
        PassMessage = "[pass] Public-content regression rejected internal development-process wording."
    }
    [pscustomobject]@{
        Name = "internal-development-wording-4"
        RuleName = "internal development wording 4"
        Text = -join @(
            [char]112, [char]114, [char]105, [char]118, [char]97, [char]116, [char]101,
            [char]32, [char]112, [char]114, [char]111, [char]109, [char]112, [char]116,
            [char]115
        )
        FailureMessage = "The public-content gate accepted internal development-process wording."
        PassMessage = "[pass] Public-content regression rejected internal development-process wording."
    }
)

# Exercise the same blocked wording through nonstandard text extensions,
# UTF-16 input and each proposed publication metadata field.
$metadataProbe = $probeCases[0].Text
$additionalProbes = @(
    [pscustomobject]@{ Name = "extended-text.note"; Encoding = [System.Text.UTF8Encoding]::new($false) },
    [pscustomobject]@{ Name = "wide-text.tsv"; Encoding = [System.Text.UnicodeEncoding]::new($false, $true) }
)
$additionalProbePaths = @($additionalProbes | ForEach-Object {
    Join-Path $RepositoryRoot (".public-hygiene-extra-$PID-" + $_.Name)
})
foreach ($path in $additionalProbePaths) {
    if (Test-Path -LiteralPath $path) { throw "The public hygiene extra probe already exists." }
}

$probePaths = @()
foreach ($probe in $probeCases) {
    $probeName = ".public-hygiene-probe-$PID-$($probe.Name).md"
    $probePath = Join-Path $RepositoryRoot $probeName
    if (Test-Path -LiteralPath $probePath) {
        throw "The public hygiene regression probe path already exists: $probePath"
    }
    $probePaths += $probePath
}

$pathProbeDirectory = Join-Path $RepositoryRoot "docs\superpowers"
$pathProbePath = Join-Path $pathProbeDirectory ".public-hygiene-path-probe-$PID.md"
if (Test-Path -LiteralPath $pathProbeDirectory) {
    throw "The framework-branded public documentation path already exists; refusing to run the scoped path probe."
}

try {
    foreach ($probeIndex in 0..($probeCases.Count - 1)) {
        $probe = $probeCases[$probeIndex]
        $probePath = $probePaths[$probeIndex]
        [System.IO.File]::WriteAllText($probePath, $probe.Text)
    }

    for ($index = 0; $index -lt $additionalProbes.Count; $index++) {
        [System.IO.File]::WriteAllText($additionalProbePaths[$index], $metadataProbe, $additionalProbes[$index].Encoding)
    }

    New-Item -ItemType Directory -Path $pathProbeDirectory | Out-Null
    [System.IO.File]::WriteAllText($pathProbePath, "scoped path regression probe")
    $result = Invoke-HenkaExpectedFailure `
        -FilePath "powershell.exe" `
        -Arguments @(
            "-NoProfile",
            "-File", $hygieneScript,
            "-CandidateCommitMessage", ("Neutral subject" + [Environment]::NewLine + $metadataProbe),
            "-CandidateBranchName", $metadataProbe,
            "-CandidatePullRequestTitle", $metadataProbe,
            "-CandidatePullRequestBody", ("Neutral summary" + [Environment]::NewLine + $metadataProbe)) `
        -WorkingDirectory $RepositoryRoot `
        -Label "Run public repository hygiene regression set" `
        -TimeoutMilliseconds 120000 `
        -ReturnOutput
    if ($result.ExitCode -eq 0) {
        throw "The public-content gate accepted one or more internal development or framework-path probes."
    }
    $output = ([string]$result.Stdout) + [Environment]::NewLine + ([string]$result.Stderr)
    foreach ($probeIndex in 0..($probeCases.Count - 1)) {
        $probe = $probeCases[$probeIndex]
        $probeName = [System.IO.Path]::GetFileName($probePaths[$probeIndex])
        if ($output -notmatch [regex]::Escape($probeName) -or
            $output -notmatch [regex]::Escape($probe.RuleName)) {
            throw "The public-content gate did not report the expected $($probe.Name) finding during the combined regression scan."
        }
    }
    $relativePathProbe = $pathProbePath.Substring($RepositoryRoot.Length).TrimStart('\').Replace('\', '/')
    if ($output -notmatch [regex]::Escape($relativePathProbe)) {
        throw "The public-content gate did not report the expected framework-branded public path finding during the combined regression scan."
    }
    foreach ($path in $additionalProbePaths) {
        $name = [System.IO.Path]::GetFileName($path)
        if ($output -notmatch [regex]::Escape($name)) {
            throw "The public-content gate did not report the expected text-format probe."
        }
    }
    foreach ($label in @("candidate commit message", "candidate branch name", "candidate pull request title", "candidate pull request body")) {
        if ($output -notmatch [regex]::Escape($label + ": internal development wording 1")) {
            throw "The public-content gate did not reject the expected metadata field: $label"
        }
    }
    Write-Host "[pass] Public-content regression rejected all internal development wording probes in one scan."
    Write-Host "[pass] Public-content regression rejected framework-branded public documentation paths."
} finally {
    foreach ($path in $additionalProbePaths) {
        if (Test-Path -LiteralPath $path -PathType Leaf) { Remove-Item -LiteralPath $path -Force }
    }
    foreach ($probePath in $probePaths) {
        if (Test-Path -LiteralPath $probePath -PathType Leaf) {
            Remove-Item -LiteralPath $probePath -Force
        }
    }
    if (Test-Path -LiteralPath $pathProbePath -PathType Leaf) {
        Remove-Item -LiteralPath $pathProbePath -Force
    }
    if (Test-Path -LiteralPath $pathProbeDirectory -PathType Container) {
        $remaining = @(Get-ChildItem -LiteralPath $pathProbeDirectory -Force)
        if ($remaining.Count -eq 0) {
            Remove-Item -LiteralPath $pathProbeDirectory -Force
        }
    }
}

# A separate generated repository proves that a clean tip cannot conceal a
# disallowed earlier commit or submitted metadata. It never modifies real refs.
$publicationRoot = New-HenkaTemporaryDirectory -RepositoryRoot $RepositoryRoot -Purpose "publication-metadata"
try {
    $fixtureRoot = Join-Path $publicationRoot "repo"
    $fixtureScripts = Join-Path $fixtureRoot "scripts"
    New-Item -ItemType Directory -Path $fixtureScripts -Force | Out-Null
    $fixtureGate = Join-Path $fixtureScripts "check_public_repo_hygiene.ps1"
    Copy-Item -LiteralPath $hygieneScript -Destination $fixtureGate
    $git = (Get-Command git.exe -ErrorAction Stop).Source
    & $git -C $fixtureRoot init --quiet
    if ($LASTEXITCODE -ne 0) { throw "Unable to initialize publication fixture." }
    & $git -C $fixtureRoot add --all
    if ($LASTEXITCODE -ne 0) { throw "Unable to stage publication fixture." }
    & $git -C $fixtureRoot -c user.name=Validation -c user.email=validation@example.invalid commit -qm "Neutral baseline"
    if ($LASTEXITCODE -ne 0) { throw "Unable to commit publication fixture baseline." }
    $base = [string](& $git -C $fixtureRoot rev-parse HEAD)
    if ($LASTEXITCODE -ne 0) { throw "Unable to resolve fixture baseline." }
    & $git -C $fixtureRoot -c user.name=Validation -c user.email=validation@example.invalid commit --allow-empty -qm "Neutral subject" -m $metadataProbe
    if ($LASTEXITCODE -ne 0) { throw "Unable to commit publication fixture intermediate revision." }
    $intermediate = [string](& $git -C $fixtureRoot rev-parse HEAD)
    if ($LASTEXITCODE -ne 0) { throw "Unable to resolve fixture intermediate revision." }
    & $git -C $fixtureRoot -c user.name=Validation -c user.email=validation@example.invalid commit --allow-empty -qm "Neutral latest subject"
    if ($LASTEXITCODE -ne 0) { throw "Unable to commit publication fixture latest revision." }
    $head = [string](& $git -C $fixtureRoot rev-parse HEAD)
    if ($LASTEXITCODE -ne 0) { throw "Unable to resolve fixture latest revision." }
    $eventPath = Join-Path $publicationRoot "event.json"
    $event = @{ pull_request = @{ title = $metadataProbe; body = $metadataProbe; head = @{ sha = $head; ref = $metadataProbe }; base = @{ sha = $base } } }
    [System.IO.File]::WriteAllText($eventPath, ($event | ConvertTo-Json -Depth 8))
    $result = Invoke-HenkaExpectedFailure -FilePath "powershell.exe" -Arguments @("-NoProfile", "-File", $fixtureGate, "-GitHubEventPath", $eventPath) `
        -WorkingDirectory $fixtureRoot -Label "Check submitted metadata and introduced history" -TimeoutMilliseconds 120000 -ReturnOutput
    $output = ([string]$result.Stdout) + [Environment]::NewLine + ([string]$result.Stderr)
    foreach ($label in @("pull request title", "pull request body", "pull request head branch", "introduced commit message $intermediate")) {
        if ($output -notmatch [regex]::Escape($label + ": internal development wording 1")) {
            throw "The hosted publication regression did not reject the expected field or revision: $label"
        }
    }
    $event.pull_request.title = "Neutral title"
    $event.pull_request.body = "Neutral description"
    $event.pull_request.head.ref = "fix/selection"
    $event.pull_request.base.sha = $intermediate
    [System.IO.File]::WriteAllText($eventPath, ($event | ConvertTo-Json -Depth 8))
    $clean = Invoke-HenkaNativeCapture -FilePath "powershell.exe" -Arguments @("-NoProfile", "-File", $fixtureGate, "-GitHubEventPath", $eventPath) `
        -WorkingDirectory $fixtureRoot -Label "Check ordinary publication metadata" -TimeoutMilliseconds 120000
    if ($clean.ExitCode -ne 0) { throw "Ordinary publication metadata was rejected." }
    Write-Host "[pass] Hosted metadata regression rejected an intermediate revision and accepted a neutral publication."
} finally {
    if (Test-Path -LiteralPath $publicationRoot) { Remove-Item -LiteralPath $publicationRoot -Recurse -Force }
}

exit 0
