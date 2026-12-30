# Synthetic archive contract test only; never represents an actual native
# engine build, package, executable or hosted delivery acceptance.
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'henka_delivery_candidate.ps1')
$root = Join-Path ([IO.Path]::GetTempPath()) ('henka-delivery-fixture-' + [Guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $root
$encoding = [Text.UTF8Encoding]::new($false)
$commit = 'a' * 40
$tree = 'b' * 40
$identity = 'c' * 64
function Write-FixtureText([string]$Path,[string]$Text) {
    [IO.File]::WriteAllText($Path,$Text,$encoding)
}
function New-SyntheticPackage([string]$Name) {
    $path = Join-Path $root $Name
    $null = New-Item -ItemType Directory -Path $path
    $exe = if ($Name -eq 'HenkaSandbox3D') { 'HenkaSandbox3D.exe' } else { 'henka_dedicated_server.exe' }
    $schema = if ($Name -eq 'HenkaSandbox3D') { '5' } else { '2' }
    Write-FixtureText (Join-Path $path $exe) 'Synthetic test bytes; not a native executable.'
    Write-FixtureText (Join-Path $path 'LICENSE') 'Synthetic test notice.'
    $null = New-Item -ItemType Directory -Path (Join-Path $path 'licenses')
    Write-FixtureText (Join-Path $path 'licenses/notice.txt') 'Synthetic fixture notice.'
    $hash = Get-HenkaDeliveryHash (Join-Path $path $exe)
    $lines = @("Package schema: $schema","Source commit: $commit","Source state: clean","Source identity: $identity","Build configuration: Release","Packaged executable SHA-256: $hash","Source executable SHA-256: $hash")
    if ($Name -eq 'HenkaSandbox3D') {
        $lines += 'Package user data disposition: reset'
        Write-FixtureText (Join-Path $path '.henka-user-data-migration.json') '{"schema_version":1,"action":"reset","recorded_utc":"2026-12-29T12:00:00Z"}'
    } else {
        $null = New-Item -ItemType Directory -Path (Join-Path $path 'save')
    }
    [IO.File]::WriteAllLines((Join-Path $path 'PACKAGE_INFO.txt'),[string[]]$lines,$encoding)
    return $path
}
# Delete only the synthetic directory link itself. Windows PowerShell 5.1
# Remove-Item can throw a NullReferenceException on a junction (even after
# the rejection proved the inventory gate). Use the existing package and
# generated-lifecycle fixture convention: non-recursive .NET deletion on
# Windows and non-recursive provider deletion for a Unix symlink.
function Remove-OwnedFixtureDirectoryLink([string]$Path) {
    try { $item = Get-Item -LiteralPath $Path -Force -ErrorAction Stop }
    catch [System.Management.Automation.ItemNotFoundException] { return }
    if (-not ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Refusing to delete a fixture link path that is no longer a reparse point.'
    }
    if ([IO.Path]::DirectorySeparatorChar -eq [char]92) {
        [IO.Directory]::Delete($Path, $false)
    } else {
        Remove-Item -LiteralPath $Path -Force
    }
    try { $null = Get-Item -LiteralPath $Path -Force -ErrorAction Stop }
    catch [System.Management.Automation.ItemNotFoundException] { return }
    throw 'The synthetic directory link was not retired.'
}
$link = $null
function Assert-Rejected([string]$Label,[string]$Expected,[scriptblock]$Action) {
    $failed = $false
    try { & $Action | Out-Null }
    catch {
        if ($_.Exception.Message -notlike "*$Expected*") {
            throw "Fixture rejected $Label for an unexpected reason: $($_.Exception.Message)"
        }
        $failed = $true
        Write-Host "[pass] Rejected $Label"
    }
    if (-not $failed) { throw "Fixture negative control did not reject $Label" }
}
try {
    $sandbox = New-SyntheticPackage 'HenkaSandbox3D'
    $server = New-SyntheticPackage 'HenkaDedicatedServer'
    $output = Join-Path $root 'candidate'
    $null = New-Item -ItemType Directory -Path $output
    $packages = @(
        New-HenkaDeliveryPackageArchive -PackageRoot $sandbox -PackageName HenkaSandbox3D -OutputDirectory $output -Commit $commit -SourceIdentity $identity
        New-HenkaDeliveryPackageArchive -PackageRoot $server -PackageName HenkaDedicatedServer -OutputDirectory $output -Commit $commit -SourceIdentity $identity
    )
    $manifest = [ordered]@{ schema_version=1; scope='windows-x64-release-candidate'; source_commit=$commit; source_tree=$tree; source_identity=$identity; run_id='42'; run_attempt='1'; packages=$packages }
    $manifestPath = Join-Path $output 'candidate.json'
    Write-FixtureText $manifestPath ($manifest | ConvertTo-Json -Depth 8)
    $sums = @($packages | ForEach-Object { "$($_.sha256) *$($_.file)" }) + "$(Get-HenkaDeliveryHash $manifestPath) *candidate.json"
    [IO.File]::WriteAllLines((Join-Path $output 'SHA256SUMS'),[string[]]$sums,$encoding)
    $null = Assert-HenkaDeliveryCandidate -Directory $output -Commit $commit -Tree $tree -SourceIdentity $identity -RunId '42' -RunAttempt '1'
    Write-Host '[pass] Synthetic exact archive, hidden reset receipt, empty save directory, file hashes and readback.'
    Assert-Rejected 'wrong run attempt' 'Delivery candidate identity mismatch' { Assert-HenkaDeliveryCandidate -Directory $output -Commit $commit -Tree $tree -SourceIdentity $identity -RunId '42' -RunAttempt '2' }
    Assert-Rejected 'wrong source tree' 'Delivery candidate identity mismatch' { Assert-HenkaDeliveryCandidate -Directory $output -Commit $commit -Tree ('d'*40) -SourceIdentity $identity -RunId '42' -RunAttempt '1' }
    Assert-Rejected 'existing package archive' 'Refusing to replace a delivery archive' { New-HenkaDeliveryPackageArchive -PackageRoot $sandbox -PackageName HenkaSandbox3D -OutputDirectory $output -Commit $commit -SourceIdentity $identity }
    $user = Join-Path $sandbox 'user'; $null = New-Item -ItemType Directory -Path $user
    Write-FixtureText (Join-Path $user 'personal.settings') 'synthetic private data'
    Assert-Rejected 'user data' 'User, debug, operator or CI-only data cannot be delivered' { Get-HenkaDeliveryPackageInventory $sandbox }
    Remove-Item -LiteralPath $user -Recurse -Force
    $badConfig = Join-Path $server 'real.conf'
    Write-FixtureText $badConfig 'synthetic operator config'
    Assert-Rejected 'operator configuration' 'User, debug, operator or CI-only data cannot be delivered' { Get-HenkaDeliveryPackageInventory $server }
    Remove-Item -LiteralPath $badConfig
    $dll = Join-Path $sandbox 'opengl32.dll'
    Write-FixtureText $dll 'synthetic CI-only graphics sidecar'
    Assert-Rejected 'CI-only OpenGL' 'User, debug, operator or CI-only data cannot be delivered' { Get-HenkaDeliveryPackageInventory $sandbox }
    Remove-Item -LiteralPath $dll
    $linkTarget = Join-Path $root 'owned-link-target'
    $null = New-Item -ItemType Directory -Path $linkTarget
    $sentinel = Join-Path $linkTarget 'sentinel.txt'
    Write-FixtureText $sentinel 'owned fixture target'
    $sentinelHash = Get-HenkaDeliveryHash $sentinel
    $link = Join-Path $sandbox 'link'
    $linkType = if ([IO.Path]::DirectorySeparatorChar -eq [char]92) { 'Junction' } else { 'SymbolicLink' }
    $null = New-Item -ItemType $linkType -Path $link -Target $linkTarget
    Assert-Rejected 'reparse point before descendant walk' 'Delivery package contains a reparse point' { Get-HenkaDeliveryPackageInventory $sandbox }
    Remove-OwnedFixtureDirectoryLink $link
    if (-not (Test-Path -LiteralPath $sentinel -PathType Leaf) -or
        (Get-HenkaDeliveryHash $sentinel) -cne $sentinelHash) {
        throw 'Removing the synthetic link unexpectedly changed its target.'
    }
    Write-Host '[pass] Reparse fixture cleanup removed only the link; target hash unchanged.'
    $marker = Join-Path $sandbox 'PACKAGE_INFO.txt'
    $before = [IO.File]::ReadAllText($marker)
    Write-FixtureText $marker ($before.Replace('Build configuration: Release','Build configuration: Debug'))
    Assert-Rejected 'Debug package' 'Delivery package has unexpected Build configuration' { Assert-HenkaDeliveryPackageMarker -PackageRoot $sandbox -PackageName HenkaSandbox3D -Commit $commit -SourceIdentity $identity }
    Write-FixtureText $marker $before
    $migration = Join-Path $sandbox '.henka-user-data-migration.json'
    $beforeMigration = [IO.File]::ReadAllText($migration)
    Write-FixtureText $migration ($beforeMigration.Replace('reset','preserved-package'))
    Assert-Rejected 'migrated user data receipt' 'Delivery migration receipt was not a clean reset' { Assert-HenkaDeliveryPackageMarker -PackageRoot $sandbox -PackageName HenkaSandbox3D -Commit $commit -SourceIdentity $identity }
    Write-FixtureText $migration $beforeMigration
    # Even internally consistent rewritten archive/checksum metadata cannot
    # turn a Debug package marker into a Release delivery candidate.
    $forged = Join-Path $root 'forged-candidate'
    Copy-Item -LiteralPath $output -Destination $forged -Recurse
    $forgedManifest = Join-Path $forged 'candidate.json'
    $forgedDoc = [IO.File]::ReadAllText($forgedManifest) | ConvertFrom-Json
    $forgedPackage = $forgedDoc.packages[0]
    $forgedZipPath = Join-Path $forged $forgedPackage.file
    $forgedZip = [IO.Compression.ZipFile]::Open($forgedZipPath,[IO.Compression.ZipArchiveMode]::Update)
    $forgedMarker = $before.Replace('Build configuration: Release','Build configuration: Debug')
    $markerBytes = $encoding.GetBytes($forgedMarker)
    try {
        $forgedZip.GetEntry('HenkaSandbox3D/PACKAGE_INFO.txt').Delete()
        $entry = $forgedZip.CreateEntry('HenkaSandbox3D/PACKAGE_INFO.txt')
        $stream = $entry.Open()
        try { $stream.Write($markerBytes,0,$markerBytes.Length) } finally { $stream.Dispose() }
    } finally { $forgedZip.Dispose() }
    $markerEntry = @($forgedPackage.files | Where-Object { $_.path -ceq 'PACKAGE_INFO.txt' })[0]
    $markerEntry.size_bytes = $markerBytes.Length
    $sha = [Security.Cryptography.SHA256]::Create()
    try { $markerEntry.sha256 = -join ($sha.ComputeHash($markerBytes) | ForEach-Object { $_.ToString('x2') }) } finally { $sha.Dispose() }
    $forgedPackage.sha256 = Get-HenkaDeliveryHash $forgedZipPath
    $forgedPackage.size_bytes = (Get-Item -LiteralPath $forgedZipPath).Length
    Write-FixtureText $forgedManifest ($forgedDoc | ConvertTo-Json -Depth 8)
    $forgedSums = @($forgedDoc.packages | ForEach-Object { "$($_.sha256) *$($_.file)" }) + "$(Get-HenkaDeliveryHash $forgedManifest) *candidate.json"
    [IO.File]::WriteAllLines((Join-Path $forged 'SHA256SUMS'),[string[]]$forgedSums,$encoding)
    Assert-Rejected 'rewritten Debug marker with self-consistent archive hashes' 'Delivery package has unexpected Build configuration' { Assert-HenkaDeliveryCandidate -Directory $forged -Commit $commit -Tree $tree -SourceIdentity $identity -RunId '42' -RunAttempt '1' }
    $linkZipPath = Join-Path $root 'link-marked.zip'
    Copy-Item -LiteralPath (Join-Path $output $packages[0].file) -Destination $linkZipPath
    $linkZip = [IO.Compression.ZipFile]::Open($linkZipPath,[IO.Compression.ZipArchiveMode]::Update)
    try {
        $linkZip.GetEntry('HenkaSandbox3D/LICENSE').ExternalAttributes = [int]-1610612736
    } finally { $linkZip.Dispose() }
    Assert-Rejected 'ZIP symlink metadata even with unchanged member bytes' 'ZIP member declares a symbolic link or reparse point' { Assert-HenkaDeliveryZip -ArchivePath $linkZipPath -PackageName HenkaSandbox3D -Files @($packages[0].files) -Directories @($packages[0].directories) }
    $zipPath = Join-Path $output $packages[0].file
    $zip=[IO.Compression.ZipFile]::Open($zipPath,[IO.Compression.ZipArchiveMode]::Update)
    try {
        $entry=$zip.CreateEntry('HenkaSandbox3D/../outside')
        $writer=New-Object IO.StreamWriter($entry.Open())
        try { $writer.Write('synthetic traversal') } finally { $writer.Dispose() }
    } finally { $zip.Dispose() }
    Assert-Rejected 'ZIP traversal member despite expected archive inventory' 'Unsafe delivery-relative path' { Assert-HenkaDeliveryZip -ArchivePath $zipPath -PackageName HenkaSandbox3D -Files @($packages[0].files) -Directories @($packages[0].directories) }
    Assert-Rejected 'ZIP bytes changed after candidate receipt' 'Delivery archive hash or length mismatch' { Assert-HenkaDeliveryCandidate -Directory $output -Commit $commit -Tree $tree -SourceIdentity $identity -RunId '42' -RunAttempt '1' }
    Write-Host '[pass] Delivery archive contract and negative controls.'
} finally {
    # If the fixture failed between junction creation and ordinary cleanup,
    # never send a tree containing that directory link to recursive removal.
    # A failed link deletion deliberately leaves the owned fixture for review.
    if ($null -ne $link) { Remove-OwnedFixtureDirectoryLink $link }
    Remove-Item -LiteralPath $root -Recurse -Force
}
