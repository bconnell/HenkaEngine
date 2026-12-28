param(
    [int]$Port = 7813
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")
. (Join-Path $PSScriptRoot "henka_package_license_policy.ps1")

function Assert-NoReparsePoints {
    param([string]$Path,[string]$Description)
    if ((Get-Item -LiteralPath $Path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Unsafe package path: $Description" }
}

$repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$packageRoot = Get-HenkaPackageRoot -RepositoryRoot $repoRoot -PackageName "HenkaDedicatedServer"
$packageExe = Join-Path $packageRoot "henka_dedicated_server.exe"
$packageInfo = Join-Path $packageRoot "PACKAGE_INFO.txt"
$saveRoot = Join-Path $packageRoot "save"

function Get-PackageValue {
    param([string]$Name)
    $match = Select-String -LiteralPath $packageInfo -Pattern ("^" + [Regex]::Escape($Name) + ":\s*(.+)$") | Select-Object -First 1
    if ($null -eq $match) { throw "Package field was not found: $Name" }
    return $match.Matches[0].Groups[1].Value.Trim()
}

if ($Port -lt 1 -or $Port -gt 65535) { throw "Port must be in the range 1-65535." }
foreach ($relative in @("henka_dedicated_server.exe", "server.conf.example", "README.txt", "docs\dedicated-server.md", "PACKAGE_INFO.txt", "save")) {
    if (-not (Test-Path -LiteralPath (Join-Path $packageRoot $relative))) { throw "Required package path is missing: $relative" }
}
$distributionPaths = @(Get-ChildItem -LiteralPath $packageRoot -File -Force | Where-Object { $_.Extension -ine '.conf' })
foreach ($directory in @('docs','licenses')) {
    if (Test-Path -LiteralPath (Join-Path $packageRoot $directory)) {
        $distributionPaths += @(Get-ChildItem -LiteralPath (Join-Path $packageRoot $directory) -Recurse -File -Force)
    }
}
$forbidden = @($distributionPaths | Where-Object { $_.Name -match "HenkaSandbox3D|sandbox3d|SDL|ktx|KTX|opengl|OpenGL|renderer|\.pdb$" })
if ($forbidden.Count -gt 0) { throw "The headless package contains a graphical or debug artifact: $($forbidden[0].FullName)" }
$allowedRootNames = @("henka_dedicated_server.exe", "server.conf.example", "README.txt", "PACKAGE_INFO.txt", "docs", "save", "LICENSE", "LICENSES.sha256", "licenses")
foreach ($item in @(Get-ChildItem -LiteralPath $packageRoot -Force)) {
    if ($allowedRootNames -notcontains $item.Name -and -not (-not $item.PSIsContainer -and $item.Extension -ieq ".conf")) { throw "Unexpected root package item: $($item.Name)" }
}
foreach ($textPath in @((Join-Path $packageRoot "server.conf.example"), (Join-Path $packageRoot "README.txt"), (Join-Path $packageRoot "PACKAGE_INFO.txt"), (Join-Path $packageRoot "docs\dedicated-server.md"))) {
    $text = Get-Content -LiteralPath $textPath -Raw
    $userPathPattern = [Regex]::Escape(("C:" + [char]92 + "Users" + [char]92))
    $tempPathPattern = [Regex]::Escape(([char]92 + "Temp" + [char]92))
    $sourcePathPattern = [Regex]::Escape(("source" + [char]92 + "repos"))
    if ($text -match (("(?i)" + $userPathPattern) + "|AppData|" + $tempPathPattern + "|" + $sourcePathPattern)) {
        throw "Package text contains a machine-specific or source-tree path: $textPath"
    }
}
$packageSchema = Get-PackageValue "Package schema"
if ($packageSchema -ne "2") { throw "The dedicated-server package schema is unsupported." }
$git = Get-HenkaGitPath
$currentCommit = ([string](& $git -C $repoRoot rev-parse HEAD)).Trim()
if ($LASTEXITCODE -ne 0 -or $currentCommit -ne (Get-PackageValue "Source commit")) { throw "Package source commit does not match the current checkout." }
$sourceIdentity = Get-HenkaSourceIdentity -RepoRoot $repoRoot
$sourceState = $sourceIdentity.source_state
if ($sourceState -ne (Get-PackageValue "Source state")) { throw "Package source state does not match the current checkout." }
if ($sourceIdentity.source_identity -ne (Get-PackageValue "Source identity")) { throw "Package source identity does not match the current checkout." }
$packagedHash = (Get-FileHash -LiteralPath $packageExe -Algorithm SHA256).Hash.ToLowerInvariant()
if ($packagedHash -ne (Get-PackageValue "Packaged executable SHA-256") -or $packagedHash -ne (Get-PackageValue "Source executable SHA-256")) { throw "Package executable provenance hash failed." }

if (-not (Test-HenkaPackageLicenseManifest -PackageRoot $packageRoot -ExpectedHash (Get-PackageValue "Runtime notice manifest SHA-256") -ProviderPins (Get-PackageValue "Runtime notice provider pins") -Target DedicatedServer)) {
    throw "Dedicated-server runtime notice manifest failed."
}
if (@(Get-ChildItem -LiteralPath $packageRoot -Filter '*.dll' -File -Force).Count) {
    throw "Unexpected app-local DLL in dedicated-server package."
}
# Do not write smoke-test revisions into operator-owned saves.
$smokeRoot = New-HenkaTemporaryDirectory -RepositoryRoot $repoRoot -Purpose "dedicated-package-smoke"
function Invoke-ServerSmoke {
    param([string]$Label)
    $result = Invoke-HenkaNativeCapture `
        -FilePath $packageExe `
        -Arguments @("--smoke", "--bind", "127.0.0.1", "--port", [string]$Port, "--save-root", $smokeRoot, "--config", "server.conf.example") `
        -WorkingDirectory $packageRoot `
        -Label $Label `
        -TimeoutMilliseconds 30000
    if ($result.Stdout -notmatch "Henka dedicated server running: 127\.0\.0\.1:$Port") { throw "$Label did not prove the requested bind." }
    if ($result.Stdout -notmatch "loopback client connected") { throw "$Label did not prove loopback client connectivity." }
    if ($result.Stdout -notmatch "terrain revision [1-9][0-9]*") { throw "$Label did not report a recovered or committed Terrain revision." }
    if ($result.Stdout -notmatch "Dedicated server smoke initialized") { throw "$Label did not reach clean smoke completion." }
    return $result.Stdout
}

Write-Host "[check] Running packaged dedicated-server startup, bind, loopback, and persistence smoke"
$first = Invoke-ServerSmoke -Label "First packaged dedicated-server smoke"
$regionPath = Join-Path $smokeRoot "region_0_0.htr"
if (-not (Test-Path -LiteralPath $regionPath -PathType Leaf)) { throw "The smoke edit did not leave a committed region snapshot." }
$second = Invoke-ServerSmoke -Label "Restarted packaged dedicated-server smoke"
$firstMatch = [Regex]::Match($first, "terrain revision ([1-9][0-9]*)")
$secondMatch = [Regex]::Match($second, "terrain revision ([1-9][0-9]*)")
if (-not $firstMatch.Success -or -not $secondMatch.Success) { throw "Terrain revision output was malformed." }
$firstRevision = [uint64]$firstMatch.Groups[1].Value
$secondRevision = [uint64]$secondMatch.Groups[1].Value
if ($firstRevision -ne $secondRevision) { throw "Restart did not restore the same committed Terrain revision." }
Write-Host "[pass] Dedicated-server isolated smoke evidence: $smokeRoot"
Write-Host "[pass] Dedicated-server package contains only headless inputs and passed startup, bind, loopback, clean shutdown, and restart persistence checks at revision $secondRevision."
