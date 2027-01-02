# Exact prepared build admission. This does not choose or filter tests.
function Assert-HenkaPreparedIdentityData {
    param([Parameter(Mandatory=$true)][object]$Manifest,
          [Parameter(Mandatory=$true)][object]$Source,
          [Parameter(Mandatory=$true)][string]$Configuration,
          [Parameter(Mandatory=$true)][string]$RelativeArtifact,
          [Parameter(Mandatory=$true)][string]$ArtifactHash)
    if ([int]$Manifest.schema_version -ne 3 -or
        [string]$Manifest.commit_sha -cne [string]$Source.commit_sha -or
        [string]$Manifest.source_identity -cne [string]$Source.source_identity -or
        [string]$Manifest.source_state -cne [string]$Source.source_state -or
        [string]$Source.source_state -cne "clean" -or
        [string]$Manifest.configuration -cne $Configuration -or
        [string]$Manifest.artifact_kind -cne "executable" -or
        [string]$Manifest.artifact_relative_path -cne $RelativeArtifact -or
        [string]$Manifest.artifact_sha256 -ine $ArtifactHash) {
        throw "Prepared CI build does not match the exact current source, configuration and executable."
    }
}

function Get-HenkaPreparedValidationSnapshot {
    param([Parameter(Mandatory=$true)][string]$RepoRoot,
          [Parameter(Mandatory=$true)][string]$BuildRoot,
          [Parameter(Mandatory=$true)][string]$Configuration)
    $manifestPath = Join-Path $BuildRoot "henka-build-info.json"
    if (!(Test-Path -LiteralPath $manifestPath -PathType Leaf)) {
        throw "Prepared CI build provenance is missing."
    }
    $manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    $source = Get-HenkaSourceIdentity -RepoRoot $RepoRoot
    $artifact = Get-HenkaBuildArtifact -BuildRoot $BuildRoot -Configuration $Configuration
    $relative = "examples/sandbox3d/$Configuration/henka_sandbox3d.exe"
    $hash = (Get-FileHash -LiteralPath $artifact.Path -Algorithm SHA256).Hash
    Assert-HenkaPreparedIdentityData -Manifest $manifest -Source $source -Configuration $Configuration -RelativeArtifact $relative -ArtifactHash $hash
    # Record the complete registered inventory. No caller filter, no arbitrary count.
    $listing = Get-HenkaCTestJsonListing -BuildRoot $BuildRoot -Configuration $Configuration
    if ([string]::IsNullOrWhiteSpace($listing)) { throw "Prepared CI CTest listing is missing." }
    $records = @(ConvertFrom-HenkaCTestJsonListing -JsonText $listing -BuildRoot $BuildRoot)
    if (!$records.Count) { throw "Prepared CI CTest inventory is empty." }
    $names = @($records | ForEach-Object { $_.Name })
    if (@($names | Sort-Object -Unique).Count -ne $names.Count) {
        throw "Prepared CI CTest inventory contains duplicate names."
    }
    $build = [System.IO.Path]::GetFullPath($BuildRoot).TrimEnd([char[]]@("\","/")) + [System.IO.Path]::DirectorySeparatorChar
    $binaries = @{}
    foreach ($record in $records) {
        if ([string]::IsNullOrWhiteSpace($record.Command)) {
            throw "Registered CTest command is missing: $($record.Name)."
        }
        $command = [string]$record.Command
        if ([System.IO.Path]::IsPathRooted($command)) {
            $path = [System.IO.Path]::GetFullPath($command)
            if ($path.StartsWith($build,[StringComparison]::OrdinalIgnoreCase) -and !$binaries.ContainsKey($path)) {
                $binaries[$path] = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
            }
        }
    }
    # The full CTest JSON command/property inventory is the actual registered
    # graph. Do not scan arbitrary new test-owned fixture directories.
    $sha256 = [System.Security.Cryptography.SHA256]::Create()
    try {
        $listingHash = -join ($sha256.ComputeHash([Text.Encoding]::UTF8.GetBytes($listing)) | ForEach-Object { $_.ToString("x2") })
    } finally { $sha256.Dispose() }
    $binaryEntries = @($binaries.Keys | Sort-Object | ForEach-Object { [ordered]@{ path=$_; hash=$binaries[$_] } })
    # Verify app-local runtime libraries (including the separately pinned
    # software GL installation) remain stable throughout the test phase.
    $directories = @(@($binaries.Keys) + @($artifact.Path) | ForEach-Object { Split-Path -Parent $_ } | Sort-Object -Unique)
    $runtimeLibraries = @($directories | ForEach-Object {
        Get-ChildItem -LiteralPath $_ -File -Filter '*.dll' | Sort-Object FullName | ForEach-Object {
            [ordered]@{ path=$_.FullName; hash=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }
        }
    })
    [pscustomobject]@{
        TestCount = $records.Count
        Identity = ConvertTo-Json -Compress -Depth 8 -InputObject ([ordered]@{
            source=$source.source_identity
            commit=$source.commit_sha
            configuration=$Configuration
            executable_sha256=$hash
            tests=@($records)
            listing_sha256=$listingHash
            binaries=$binaryEntries
            runtime_libraries=$runtimeLibraries
        })
    }
}

# Preserve the actual CTest attempt, including an unfinished LastTest.log.tmp
# if the outer process budget terminates CTest before it renames the log.
# Do not copy stale logs from a previously prepared build.
function Copy-HenkaCTestAttemptEvidence {
    param([Parameter(Mandatory=$true)][string]$BuildRoot,
          [Parameter(Mandatory=$true)][string]$EvidenceDirectory,
          [Parameter(Mandatory=$true)][datetime]$StartedUtc)
    $temporary = Join-Path $BuildRoot 'Testing/Temporary'
    foreach ($name in 'LastTest.log','LastTest.log.tmp','LastTestsFailed.log','CTestCostData.txt','CTestCheckpoint.txt') {
        $path = Join-Path $temporary $name
        if (Test-Path -LiteralPath $path -PathType Leaf) {
            $file = Get-Item -LiteralPath $path
            if ($file.LastWriteTimeUtc -ge $StartedUtc) {
                Copy-Item -LiteralPath $path -Destination (Join-Path $EvidenceDirectory $name)
                Write-Output $name
            }
        }
    }
}
