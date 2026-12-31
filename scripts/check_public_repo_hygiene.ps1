param(
    [string]$CandidateCommitSubject = "",
    [string]$CandidateCommitMessage = "",
    [string]$CandidateBranchName = "",
    [string]$CandidatePullRequestTitle = "",
    [string]$CandidatePullRequestBody = "",
    [string]$GitHubEventPath = $env:GITHUB_EVENT_PATH
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$gitCommand = Get-Command git.exe -ErrorAction SilentlyContinue
if ($null -eq $gitCommand) {
    $gitCommand = Get-Command git -ErrorAction SilentlyContinue
}
if ($null -eq $gitCommand) {
    throw "Git was not found."
}

function Convert-CodePoints {
    param([int[]]$Values)

    return -join @($Values | ForEach-Object { [char]$_ })
}

function New-WholeWordPattern {
    param(
        [string]$Token,
        [switch]$CaseSensitive
    )

    $escaped = [System.Text.RegularExpressions.Regex]::Escape($Token)
    $pattern = "(?<![A-Za-z0-9])$escaped(?![A-Za-z0-9])"
    $options = [System.Text.RegularExpressions.RegexOptions]::CultureInvariant
    if (-not $CaseSensitive) {
        $options = $options -bor [System.Text.RegularExpressions.RegexOptions]::IgnoreCase
    }

    return [pscustomobject]@{ Pattern = $pattern; Options = $options }
}

function Get-HenkaTextLineNumber {
    param(
        [Parameter(Mandatory = $true)]
        [System.Collections.Generic.List[int]]$LineStarts,

        [Parameter(Mandatory = $true)]
        [int]$Offset
    )

    $low = 0
    $high = $LineStarts.Count - 1
    while ($low -le $high) {
        $middle = $low + [int](($high - $low) / 2)
        if ($LineStarts[$middle] -le $Offset) {
            $low = $middle + 1
        } else {
            $high = $middle - 1
        }
    }
    return $high + 1
}

$ruleSpecs = @(
    @{ Name = "unfinished public wording"; Token = Convert-CodePoints @(112, 108, 97, 99, 101, 104, 111, 108, 100, 101, 114); CaseSensitive = $false },
    @{ Name = "internal development wording 1"; Token = Convert-CodePoints @(97, 103, 101, 110, 116, 105, 99, 32, 119, 111, 114, 107, 101, 114, 115); CaseSensitive = $false },
    @{ Name = "internal development wording 2"; Token = Convert-CodePoints @(115, 117, 98, 97, 103, 101, 110, 116, 45, 100, 114, 105, 118, 101, 110, 45, 100, 101, 118, 101, 108, 111, 112, 109, 101, 110, 116); CaseSensitive = $false },
    @{ Name = "internal development wording 3"; Token = Convert-CodePoints @(97, 103, 101, 110, 116, 45, 114, 111, 108, 101, 32, 108, 97, 110, 103, 117, 97, 103, 101); CaseSensitive = $false },
    @{ Name = "internal development wording 4"; Token = Convert-CodePoints @(112, 114, 105, 118, 97, 116, 101, 32, 112, 114, 111, 109, 112, 116, 115); CaseSensitive = $false },
    @{ Name = "internal tool-generation reference 1"; Token = Convert-CodePoints @(76, 76, 77); CaseSensitive = $false },
    @{ Name = "internal tool-generation reference 2"; Token = Convert-CodePoints @(67, 104, 97, 116, 71, 80, 84); CaseSensitive = $false },
    @{ Name = "internal tool-generation reference 3"; Token = Convert-CodePoints @(67, 111, 100, 101, 120); CaseSensitive = $false },
    @{ Name = "internal tool-generation reference 4"; Token = Convert-CodePoints @(79, 112, 101, 110, 65, 73); CaseSensitive = $false },
    @{ Name = "internal tool-generation reference 5"; Token = Convert-CodePoints @(97, 114, 116, 105, 102, 105, 99, 105, 97, 108, 32, 105, 110, 116, 101, 108, 108, 105, 103, 101, 110, 99, 101); CaseSensitive = $false },
    @{ Name = "internal tool-generation reference 6"; Token = Convert-CodePoints @(108, 97, 110, 103, 117, 97, 103, 101, 32, 109, 111, 100, 101, 108); CaseSensitive = $false },
    @{ Name = "internal tool-generation reference 7"; Token = Convert-CodePoints @(99, 111, 100, 105, 110, 103, 32, 97, 103, 101, 110, 116); CaseSensitive = $false },
    @{ Name = "internal tool-generation reference 8"; Token = Convert-CodePoints @(103, 101, 110, 101, 114, 97, 116, 101, 100, 32, 98, 121); CaseSensitive = $false },
    @{ Name = "internal development workflow 1"; Token = Convert-CodePoints @(114, 101, 112, 97, 105, 114, 32, 98, 97, 116, 99, 104); CaseSensitive = $false },
    @{ Name = "internal development workflow 2"; Token = Convert-CodePoints @(99, 111, 110, 116, 105, 110, 117, 97, 116, 105, 111, 110, 32, 112, 97, 99, 107, 97, 103, 101); CaseSensitive = $false },
    @{ Name = "internal development workflow 3"; Token = Convert-CodePoints @(115, 111, 117, 114, 99, 101, 32, 102, 105, 110, 103, 101, 114, 112, 114, 105, 110, 116); CaseSensitive = $false },
    @{ Name = "internal development workflow 4"; Token = Convert-CodePoints @(99, 111, 109, 112, 108, 101, 116, 105, 111, 110, 32, 104, 97, 110, 100, 111, 102, 102); CaseSensitive = $false },
    @{ Name = "internal development workflow 5"; Token = Convert-CodePoints @(102, 97, 105, 108, 117, 114, 101, 32, 104, 97, 110, 100, 111, 102, 102); CaseSensitive = $false },
    @{ Name = "internal development workflow 6"; Token = Convert-CodePoints @(112, 114, 111, 109, 112, 116, 32, 119, 111, 114, 107, 102, 108, 111, 119); CaseSensitive = $false },
    @{ Name = "internal development workflow 7"; Token = Convert-CodePoints @(99, 104, 97, 105, 110, 32, 111, 102, 32, 116, 104, 111, 117, 103, 104, 116); CaseSensitive = $false }
)

$rules = @()
foreach ($spec in $ruleSpecs) {
    $compiled = New-WholeWordPattern -Token $spec.Token -CaseSensitive:$spec.CaseSensitive
    $rules += [pscustomobject]@{
        Name = $spec.Name
        Pattern = $compiled.Pattern
        Options = $compiled.Options
    }
}

# The private reference catalog stores only lowercase UTF-8 SHA-256 fingerprints.
# Candidate shapes are deliberately broader than the catalog; only exact digest
# equality creates a finding. Separators in multiword references are normalized.
$privateFingerprints = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::Ordinal)
foreach ($digest in @(
    "693b286515bd1dd00865e7b60e4e53556537bbe4b1cc90ab608d94eb7c56fdc6",
    "1e07adcd1764e4d855f6aacdd25c9dadb8d8bb28f2b888b68efb9f97071146f4",
    "65c52f70f43e1ab617bab9669b0f6cd385d32260c24f753481c8f56349cbf7e9",
    "e555902d37b13927b60cb6ef55276d61e8f793b3958ea42d45169de951813b54",
    "c8d1835224491e563a536ad967b7fd43c9b1808ad6b57a8ca42c8d4e06439dc5",
    "5db9a6d789e137df57f1aabb6d8257158fc6f2d928e99faf21a39b8af33f3571"
)) { [void]$privateFingerprints.Add($digest) }
$referenceShapes = @(
    [regex]::new('(?<![A-Za-z0-9])(?:[Aa][A-Za-z]{4}|[Bb][A-Za-z]{5}|[Tt][A-Za-z]{20})(?![A-Za-z0-9])'),
    [regex]::new('(?=(?<![A-Za-z0-9])((?:[Ss][A-Za-z]{7}[\s/_-]+[Rr][A-Za-z]{6}|[Ff][A-Za-z]{8}[\s/_-]+[Ss][A-Za-z]{6}|[Hh][A-Za-z]{8}[\s/_-]+[Hh][A-Za-z]{7}))(?![A-Za-z0-9]))')
)
$referenceCache = [System.Collections.Generic.Dictionary[string,bool]]::new([System.StringComparer]::Ordinal)
$referenceHash = [System.Security.Cryptography.SHA256]::Create()
function Get-PrivateReferenceOffsets {
    param([string]$Text)
    foreach ($shape in $referenceShapes) {
        foreach ($match in $shape.Matches($Text)) {
            $candidate = $match.Value
            if ($match.Length -eq 0) { $candidate = $match.Groups[1].Value }
            $normalized = ($candidate -replace '[\s/_-]+', ' ').ToLowerInvariant()
            $blocked = $false
            if (-not $referenceCache.TryGetValue($normalized, [ref]$blocked)) {
                $bytes = [System.Text.Encoding]::UTF8.GetBytes($normalized)
                $digest = [System.BitConverter]::ToString($referenceHash.ComputeHash($bytes)).Replace('-', '').ToLowerInvariant()
                $blocked = $privateFingerprints.Contains($digest)
                $referenceCache.Add($normalized, $blocked)
            }
            if ($blocked) { $match.Index }
        }
    }
}

$textExtensions = @(
    ".c", ".h", ".cmake", ".md", ".txt", ".ps1", ".yml", ".yaml",
    ".json", ".obj", ".vert", ".frag", ".gitignore", ".gitattributes",
    ".editorconfig", ".clang-format", ".tsv", ".csv", ".rst", ".html", ".xml",
    ".svg", ".css", ".js", ".ts", ".py", ".sh", ".bat", ".cmd", ".lua", ".hks",
    ".inc", ".gltf", ".toml", ".ini", ".cfg", ".example"
)

$gitArguments = @("-C", $repoRoot, "ls-files", "--cached", "--others", "--exclude-standard")
$paths = @(& $gitCommand.Source @gitArguments)
if ($LASTEXITCODE -ne 0) {
    throw "Unable to enumerate repository files."
}

$findings = New-Object System.Collections.Generic.List[string]
foreach ($rawPath in $paths) {
    $relativePath = ([string]$rawPath).Trim().Replace("\", "/")
    if ([string]::IsNullOrWhiteSpace($relativePath) -or
        $relativePath.StartsWith("third_party/", [System.StringComparison]::OrdinalIgnoreCase)) {
        continue
    }

    if ($relativePath.Equals("docs/superpowers", [System.StringComparison]::OrdinalIgnoreCase) -or
        $relativePath.StartsWith("docs/superpowers/", [System.StringComparison]::OrdinalIgnoreCase)) {
        $findings.Add("${relativePath}: framework-branded public documentation path residue")
        continue
    }

    $pathBlocked = $false
    foreach ($rule in $rules) {
        if ([regex]::IsMatch($relativePath, $rule.Pattern, $rule.Options)) {
            $findings.Add("repository path: $($rule.Name)")
            $pathBlocked = $true
        }
    }
    if (@(Get-PrivateReferenceOffsets -Text $relativePath).Count -gt 0) {
        $findings.Add("repository path: internal reference fingerprint")
        $pathBlocked = $true
    }
    if ($pathBlocked) { continue }

    $fileName = [System.IO.Path]::GetFileName($relativePath)
    $extension = [System.IO.Path]::GetExtension($relativePath).ToLowerInvariant()
    $isKnownText = $extension -in $textExtensions -or
        $fileName -in @("CMakeLists.txt", "LICENSE", ".gitignore", ".gitattributes", ".editorconfig", ".clang-format")
    $absolutePath = Join-Path $repoRoot ($relativePath.Replace("/", "\"))
    if (-not (Test-Path -LiteralPath $absolutePath -PathType Leaf)) {
        continue
    }

    $bytes = [System.IO.File]::ReadAllBytes($absolutePath)
    # Read UTF-8 strictly and honor recognized Unicode byte-order marks. Unknown
    # binary files are excluded, but known text must never silently evade scanning.
    $isUnicodeBom = $bytes.Length -ge 2 -and (
        ($bytes[0] -eq 255 -and $bytes[1] -eq 254) -or
        ($bytes[0] -eq 254 -and $bytes[1] -eq 255) -or
        ($bytes.Length -ge 4 -and $bytes[0] -eq 0 -and $bytes[1] -eq 0 -and $bytes[2] -eq 254 -and $bytes[3] -eq 255))
    if (-not $isUnicodeBom -and [Array]::IndexOf($bytes, [byte]0) -ge 0) {
        if ($isKnownText) { $findings.Add("${relativePath}: invalid text encoding") }
        continue
    }
    try {
        $text = [System.IO.File]::ReadAllText($absolutePath, [System.Text.UTF8Encoding]::new($false, $true))
    } catch [System.Text.DecoderFallbackException] {
        if ($isKnownText) { $findings.Add("${relativePath}: invalid text encoding") }
        continue
    }
    $lineStarts = $null
    foreach ($rule in $rules) {
        $matches = [System.Text.RegularExpressions.Regex]::Matches(
            $text,
            $rule.Pattern,
            $rule.Options)
        if ($matches.Count -eq 0) {
            continue
        }
        if ($null -eq $lineStarts) {
            $lineStarts = New-Object System.Collections.Generic.List[int]
            $lineStarts.Add(0)
            foreach ($lineBreak in [System.Text.RegularExpressions.Regex]::Matches($text, "`n")) {
                $lineStarts.Add($lineBreak.Index + 1)
            }
        }
        foreach ($match in $matches) {
            $lineNumber = Get-HenkaTextLineNumber -LineStarts $lineStarts -Offset $match.Index
            $findings.Add("${relativePath}:${lineNumber}: $($rule.Name)")
        }
    }
    foreach ($offset in @(Get-PrivateReferenceOffsets -Text $text)) {
        if ($null -eq $lineStarts) {
            $lineStarts = New-Object System.Collections.Generic.List[int]
            $lineStarts.Add(0)
            foreach ($lineBreak in [regex]::Matches($text, "`n")) { $lineStarts.Add($lineBreak.Index + 1) }
        }
        $lineNumber = Get-HenkaTextLineNumber -LineStarts $lineStarts -Offset $offset
        $findings.Add("${relativePath}:${lineNumber}: internal reference fingerprint")
    }
}

$subjectSamples = New-Object System.Collections.Generic.List[object]
function Add-MetadataSample {
    param([string]$Label, [string]$Text)
    if (-not [string]::IsNullOrWhiteSpace($Text)) {
        $subjectSamples.Add([pscustomobject]@{ Label = $Label; Text = $Text })
    }
}

$currentMessage = @(& $gitCommand.Source -C $repoRoot log -1 --format=%B)
if ($LASTEXITCODE -ne 0) { throw "Unable to read the current commit message." }
Add-MetadataSample -Label "current commit message" -Text ($currentMessage -join "`n")
$currentBranch = @(& $gitCommand.Source -C $repoRoot symbolic-ref --quiet --short HEAD)
if ($LASTEXITCODE -eq 0) { Add-MetadataSample -Label "current branch name" -Text ($currentBranch -join "`n") }
elseif ($LASTEXITCODE -ne 1) { throw "Unable to inspect the current branch." }
Add-MetadataSample -Label "candidate commit subject" -Text $CandidateCommitSubject
Add-MetadataSample -Label "candidate commit message" -Text $CandidateCommitMessage
Add-MetadataSample -Label "candidate branch name" -Text $CandidateBranchName
Add-MetadataSample -Label "candidate pull request title" -Text $CandidatePullRequestTitle
Add-MetadataSample -Label "candidate pull request body" -Text $CandidatePullRequestBody
Add-MetadataSample -Label "hosted head branch name" -Text $env:GITHUB_HEAD_REF
Add-MetadataSample -Label "hosted ref name" -Text $env:GITHUB_REF_NAME

# CI passes metadata through its event file, not through executable interpolation.
# A pull request is checked against all introduced commit messages, not merely the
# synthetic merge commit checked out by the runner.
if (-not [string]::IsNullOrWhiteSpace($GitHubEventPath)) {
    if (-not (Test-Path -LiteralPath $GitHubEventPath -PathType Leaf)) { throw "Publication event file is unavailable." }
    $event = Get-Content -LiteralPath $GitHubEventPath -Raw | ConvertFrom-Json
    if ($null -ne $event.PSObject.Properties['pull_request']) {
        $pull = $event.pull_request
        Add-MetadataSample -Label "pull request title" -Text $pull.title
        Add-MetadataSample -Label "pull request body" -Text $pull.body
        Add-MetadataSample -Label "pull request head branch" -Text $pull.head.ref
        $base = [string]$pull.base.sha
        $head = [string]$pull.head.sha
        if ($base -notmatch '^[0-9a-f]{40}$' -or $head -notmatch '^[0-9a-f]{40}$') { throw "Invalid pull request revision identity." }
        $introduced = @(& $gitCommand.Source -C $repoRoot rev-list "$base..$head")
        if ($LASTEXITCODE -ne 0) { throw "Unable to enumerate introduced commit messages." }
        foreach ($revision in $introduced) {
            if ($revision -notmatch '^[0-9a-f]{40}$') { throw "Invalid introduced commit identity." }
            $message = @(& $gitCommand.Source -C $repoRoot show -s --format=%B $revision)
            if ($LASTEXITCODE -ne 0) { throw "Unable to read an introduced commit message." }
            Add-MetadataSample -Label "introduced commit message $revision" -Text ($message -join "`n")
        }
    } elseif ($null -ne $event.PSObject.Properties['commits']) {
        foreach ($commit in $event.commits) {
            Add-MetadataSample -Label "pushed commit message" -Text $commit.message
        }
    }
}

foreach ($sample in $subjectSamples) {
    foreach ($rule in $rules) {
        if ([System.Text.RegularExpressions.Regex]::IsMatch(
                $sample.Text,
                $rule.Pattern,
                $rule.Options)) {
            $findings.Add("$($sample.Label): $($rule.Name)")
        }
    }
    if (@(Get-PrivateReferenceOffsets -Text $sample.Text).Count -gt 0) {
        $findings.Add("$($sample.Label): internal reference fingerprint")
    }
}
$referenceHash.Dispose()

if ($findings.Count -gt 0) {
    Write-Host "Repository hygiene check failed:"
    $findings | Sort-Object -Unique | ForEach-Object { Write-Host "  $_" }
    exit 1
}

Write-Host "[pass] Public repository hygiene check passed."
