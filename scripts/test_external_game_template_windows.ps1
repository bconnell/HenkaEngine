param(
    [switch]$NoLocalProviders
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")
. (Join-Path $PSScriptRoot "henka_external_template_notice_policy.ps1")

function Write-Step {
    param([string]$Message)
    Write-Host "[template] $Message"
}

function Invoke-ExternalNativeDirect {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @(),
        [Parameter(Mandatory = $true)][string]$WorkingDirectory,
        [Parameter(Mandatory = $true)][string]$Label,
        [int]$TimeoutMilliseconds = 600000
    )
    Invoke-HenkaNative -FilePath $FilePath -Arguments $Arguments -WorkingDirectory $WorkingDirectory -Label $Label -TimeoutMilliseconds $TimeoutMilliseconds
}

$repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$templateRoot = Join-Path $repoRoot "templates\external_game_minimal"
$templateLicense = Join-Path $templateRoot 'HENKA_TEMPLATE_LICENSE.txt'
$engineLicense = Join-Path $repoRoot 'LICENSE'
if ((Get-FileHash -LiteralPath $templateLicense -Algorithm SHA256).Hash -ne
    (Get-FileHash -LiteralPath $engineLicense -Algorithm SHA256).Hash) {
    throw "Template source MIT notice differs from its engine source authority."
}
$templateScriptRoot = Join-Path $templateRoot "assets\scripts"
$validationParent = Join-Path (Get-HenkaBuildRoot -RepositoryRoot $repoRoot) "tv"
$validationRoot = Join-Path $validationParent "external_game_minimal"
$validationSource = Join-Path $validationRoot "external_game_minimal_src"
$validationBuild = Join-Path $validationRoot "external_game_minimal_build"
$cmake = Get-HenkaCMakePath
$configureArguments = @(
    "-S", $validationSource,
    "-B", $validationBuild,
    "-DHENKA_ENGINE_DIR=$repoRoot"
)
$dependencySelection = Resolve-HenkaBuildDependencyRoot `
    -RepositoryRoot $repoRoot `
    -BuildRoot $validationBuild
$fetchArguments = @{
    DependencyRoot = $dependencySelection.Root
    Providers = @("SDL3", "KTXSOFTWARE", "ENET", "LUA", "MINIAUDIO", "STB")
    PinnedRevisions = (Get-HenkaCMakeDependencyPins -RepositoryRoot $repoRoot)
}
if ($NoLocalProviders) {
    $fetchArguments.NoLocalProviders = $true
}
$fetchContent = Get-HenkaCMakeFetchContentArguments @fetchArguments
$configureArguments += @($fetchContent.Arguments)
Write-HenkaCMakeFetchContentStatus -Resolution $fetchContent

# The nested SDL project uses configure-time source globs. Suppress the
# generated ALL_BUILD regeneration target after configure so a stable source
# tree cannot re-enter that nested custom rule during the consumer build.
$configureArguments += "-DCMAKE_SUPPRESS_REGENERATION=ON"

Write-Host "cmake: $cmake"
Write-Host "repo: $repoRoot"

foreach ($scriptAsset in @("publisher.hks", "subscriber.lua", "native-interact.lua")) {
    $scriptAssetPath = Join-Path $templateScriptRoot $scriptAsset
    if (-not (Test-Path -LiteralPath $scriptAssetPath -PathType Leaf)) {
        throw "The external game template is missing its package-owned script asset: $scriptAsset"
    }
}

function Remove-GeneratedValidationTree {
    param([Parameter(Mandatory = $true)][string]$Path)

    $fullPath = [System.IO.Path]::GetFullPath($Path)
    $parentPath = [System.IO.Path]::GetFullPath($validationParent)
    $stableRoot = [System.IO.Path]::Combine($parentPath, "external_game_minimal")
    $stableSource = [System.IO.Path]::Combine($stableRoot, "external_game_minimal_src")
    if ($fullPath -ne $stableRoot -and $fullPath -ne $stableSource -and
        -not ($fullPath.StartsWith($parentPath + [System.IO.Path]::DirectorySeparatorChar, [System.StringComparison]::OrdinalIgnoreCase) -and
            [System.IO.Path]::GetFileName($fullPath) -match '^ext_[0-9]{8}_[0-9]{6}$')) {
        throw "Refusing to remove a non-owned external-template generated path: $fullPath"
    }
    if (Test-Path -LiteralPath $fullPath) {
        Remove-Item -LiteralPath $fullPath -Recurse -Force -ErrorAction Stop
    }
}

[System.IO.Directory]::CreateDirectory($validationParent) | Out-Null
$legacyValidationRoots = @(
    Get-ChildItem -LiteralPath $validationParent -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '^ext_[0-9]{8}_[0-9]{6}$' }
)
foreach ($legacyRoot in $legacyValidationRoots) {
    Remove-GeneratedValidationTree -Path $legacyRoot.FullName
}
if ($legacyValidationRoots.Count -gt 0) {
    Write-Host "Retired $($legacyValidationRoots.Count) superseded external-game validation tree(s)."
}

Write-Step "Preparing repo-local template validation folder"
[System.IO.Directory]::CreateDirectory($validationRoot) | Out-Null
Write-HenkaGeneratedRootMarker `
    -RepoRoot $repoRoot `
    -Path $validationRoot `
    -Purpose "stable external game template validation scratch" `
    -RetentionClass "CACHE" `
    -Active $true `
    -CleanupEligible $false `
    -CleanupCondition "retained_for_reuse" | Out-Null
Remove-GeneratedValidationTree -Path $validationSource
Copy-Item -LiteralPath $templateRoot -Destination $validationSource -Recurse

Invoke-ExternalNativeDirect `
    -FilePath $cmake `
    -Arguments $configureArguments `
    -WorkingDirectory $repoRoot `
    -Label "Configure external game template"

Invoke-ExternalNativeDirect `
    -FilePath $cmake `
    -Arguments @(
        "--build", $validationBuild,
        "--config", "Debug",
        "--target", "external_game_minimal"
    ) `
    -WorkingDirectory $repoRoot `
    -Label "Build explicit external game executable target"

$templateExe = Join-Path $validationBuild "Debug\external_game_minimal.exe"
if (-not (Test-Path -LiteralPath $templateExe -PathType Leaf)) {
    throw "The external game template executable was not produced: $templateExe"
}
$noticeOutputRoot = Split-Path -Parent $templateExe
$developmentMarkerSource = Join-Path $templateRoot 'DEVELOPMENT-ONLY.txt'
Assert-HenkaExternalTemplateNotices -RuntimeRoot $noticeOutputRoot -EngineLicense $engineLicense -DevelopmentMarkerSource $developmentMarkerSource
Write-Host "[pass] External consumer development notices; not a distribution package"
$validationSourceIdentity = Get-HenkaSourceIdentity -RepoRoot $repoRoot
Write-Host ("External consumer validation-only engine source identity: " + $validationSourceIdentity.source_identity)
Write-Host ("External consumer validation-only executable SHA-256: " + (Get-FileHash -LiteralPath $templateExe -Algorithm SHA256).Hash.ToLowerInvariant())
Write-Host ("External consumer engine notice SHA-256: " + (Get-FileHash -LiteralPath $engineLicense -Algorithm SHA256).Hash.ToLowerInvariant())

Test-HenkaExternalTemplateNoticeControls -FixtureParent $validationRoot -EngineLicense $engineLicense -DevelopmentMarkerSource $developmentMarkerSource


$templateRuntimeRoot = Split-Path -Parent $templateExe
foreach ($runtimeAsset in @(
    "assets\scripts\publisher.hks",
    "assets\scripts\subscriber.lua",
    "assets\scripts\native-interact.lua",
    "assets\shaders\basic_lit.vert",
    "assets\shaders\basic_lit.frag"
)) {
    $runtimeAssetPath = Join-Path $templateRuntimeRoot $runtimeAsset
    if (-not (Test-Path -LiteralPath $runtimeAssetPath -PathType Leaf)) {
        throw "The explicit external_game_minimal target did not synchronize required runtime asset: $runtimeAsset"
    }
}

$softwareOpenGLRoot = [string]$env:HENKA_CI_SOFTWARE_OPENGL_ROOT
if (-not [string]::IsNullOrWhiteSpace($softwareOpenGLRoot)) {
    $softwareOpenGLInstaller = Join-Path $repoRoot "scripts\install_windows_software_opengl.ps1"
    & powershell.exe -NoProfile -File $softwareOpenGLInstaller `
        -SourceDirectory $softwareOpenGLRoot -TargetDirectory (Split-Path -Parent $templateExe)
    if ($LASTEXITCODE -ne 0) {
        throw "The CI-only OpenGL runtime could not be installed into the external game-template runtime."
    }
}

$result = Invoke-HenkaNativeCapture `
    -FilePath $templateExe `
    -WorkingDirectory (Split-Path -Parent $templateExe) `
    -Label "Run external game template smoke test" `
    -TimeoutMilliseconds 30000

if ($result.Stdout -notmatch "External game template initialized\." -or
    $result.Stdout -notmatch "External Terrain material, edit, collision, render-data, save, and restart workflow passed\." -or
    $result.Stdout -notmatch "External public authoring mesh, scene, runtime clone isolation, collision, duplicate/delete, and reload handoff passed\." -or
    $result.Stdout -notmatch "External public material asset/instance load, changed-source reload, override refresh/reset, and definition rebind passed \(revision [1-9][0-9]*->[1-9][0-9]*\)\." -or
    $result.Stdout -notmatch "External public native material file save/load, texture dependency, scene binding, and source reload passed \(revision [1-9][0-9]*->[1-9][0-9]*\)\." -or
    $result.Stdout -notmatch "External public Audio asset, stream asset, real scene object, persistence, spatial movement, listener movement, and stale cleanup workflow passed\." -or
    $result.Stdout -notmatch "External Lua/HenkaScript mixed-language gameplay host workflow passed\." -or
    $result.Stdout -notmatch "External public Prefab save/load/instantiate/override/duplicate/detach workflow passed\." -or
    $result.Stdout -notmatch "External Terrain graphical Rendered path passed\.") {
    throw "The external game template public-API workflow did not complete its expected checks."
}

# A draw-call diagnostic alone cannot prove a visible material. Parse the
# renderer's documented 24-bit top-down BMP output and measure the cyan
# fixture itself independently of sky pixels and unrelated frame changes.
function Get-NativeRigUpperPixels {
    param([Parameter(Mandatory = $true)][string]$Path)
    $bytes = [System.IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 54 -or $bytes[0] -ne 66 -or $bytes[1] -ne 77 -or
        [BitConverter]::ToUInt32($bytes, 10) -ne 54 -or
        [BitConverter]::ToUInt32($bytes, 14) -ne 40 -or
        [BitConverter]::ToUInt16($bytes, 26) -ne 1 -or
        [BitConverter]::ToUInt16($bytes, 28) -ne 24 -or
        [BitConverter]::ToUInt32($bytes, 30) -ne 0) {
        throw "Unexpected native rig framebuffer format."
    }
    $width = [BitConverter]::ToInt32($bytes, 18)
    $height = -[BitConverter]::ToInt32($bytes, 22)
    if ($width -lt 320 -or $width -gt 4096 -or $height -lt 240 -or $height -gt 4096) {
        throw "Unexpected native rig framebuffer dimensions."
    }
    $stride = [int](4 * [Math]::Ceiling($width * 3 / 4.0))
    if ($bytes.Length -ne 54 + $stride * $height) {
        throw "Native rig framebuffer is truncated."
    }
    $count = 0
    $sumX = 0.0
    for ($y = [int]($height * 0.20); $y -lt [int]($height * 0.50); $y += 2) {
        for ($x = [int]($width * 0.28); $x -lt [int]($width * 0.72); $x += 2) {
            $i = 54 + $stride * $y + $x * 3
            $red = [int]$bytes[$i + 2]
            if ([int]$bytes[$i + 1] - $red -gt 35 -and [int]$bytes[$i] - $red -gt 35) {
                ++$count
                $sumX += $x
            }
        }
    }
    if ($count -lt [Math]::Max(60, [int]($width * $height * 0.0008))) {
        throw "Native rig colored geometry is not visibly rendered."
    }
    return [pscustomobject]@{Count = $count; CenterX = $sumX / $count / $width}
}

# Real interaction and save-game continuation on two fresh process launches.
# Keep generated chapter and state inside an explicitly owned scratch folder.
$interactionRoot = New-HenkaTemporaryDirectory -RepositoryRoot $repoRoot -Purpose "external-native-interaction"
try {
    $interactionScripts = Join-Path $interactionRoot "assets\scripts"
    [System.IO.Directory]::CreateDirectory($interactionScripts) | Out-Null
    Copy-Item -LiteralPath (Join-Path $templateRuntimeRoot "assets\scripts\native-interact.lua") -Destination $interactionScripts
    [System.IO.File]::WriteAllText(
        (Join-Path $interactionRoot "henka-interaction-fixture.owner"),
        "HENKA-INTERACTION-FIXTURE-1", [System.Text.Encoding]::ASCII)
    $create = Invoke-HenkaNativeCapture -FilePath $templateExe -Arguments @("--native-interaction-create") `
        -WorkingDirectory $interactionRoot -Label "Create native standalone interaction state" -TimeoutMilliseconds 10000
    if ($create.Stdout -notmatch "PUBLIC STANDALONE STATE CREATE PASS, count 1") {
        throw "Native standalone first process did not validate actual interaction."
    }
    $scenePath = Join-Path $interactionRoot "chapter.hscene"
    $statePath = Join-Path $interactionRoot "save.state"
    $sceneHash = (Get-FileHash -LiteralPath $scenePath -Algorithm SHA256).Hash
    $stateHash = (Get-FileHash -LiteralPath $statePath -Algorithm SHA256).Hash
    $resume = Invoke-HenkaNativeCapture -FilePath $templateExe -Arguments @("--native-interaction-resume") `
        -WorkingDirectory $interactionRoot -Label "Resume native standalone interaction state" -TimeoutMilliseconds 10000
    if ($resume.Stdout -notmatch "PUBLIC STANDALONE STATE RESUME PASS, count 2" -or
        (Get-FileHash -LiteralPath $scenePath -Algorithm SHA256).Hash -ne $sceneHash -or
        (Get-FileHash -LiteralPath $statePath -Algorithm SHA256).Hash -eq $stateHash) {
        throw "Native standalone persisted continuation or authored-scene preservation failed."
    }
    $rigRoot = Join-Path $interactionRoot "rig"
    [System.IO.Directory]::CreateDirectory($rigRoot) | Out-Null
    [System.IO.File]::WriteAllText(
        (Join-Path $rigRoot "henka-rig-fixture.owner"),
        "HENKA-RIG-FIXTURE-1", [System.Text.Encoding]::ASCII)
    $rig = Invoke-HenkaNativeCapture -FilePath $templateExe -Arguments @("--native-rig-render") `
        -WorkingDirectory $rigRoot -Label "Render native rig playback and isolated scene clone" -TimeoutMilliseconds 15000
    if ($rig.Stdout -notmatch "NATIVE RIG SCENE CLONE RENDER PASS") {
        throw "Native rig playback did not complete."
    }
    $restPixels = Get-NativeRigUpperPixels (Join-Path $rigRoot "rest.bmp")
    $midPixels = Get-NativeRigUpperPixels (Join-Path $rigRoot "mid.bmp")
    $finalPixels = Get-NativeRigUpperPixels (Join-Path $rigRoot "final.bmp")
    if ($midPixels.CenterX - $restPixels.CenterX -lt 0.015 -or
        $finalPixels.CenterX - $midPixels.CenterX -lt 0.010) {
        throw "Native rig framebuffer did not visibly advance through the expected pose direction."
    }
    Write-Host ("Native rig visible upper pixels: {0}/{1}/{2}; centers: {3:N4}/{4:N4}/{5:N4}" -f
        $restPixels.Count,$midPixels.Count,$finalPixels.Count,$restPixels.CenterX,$midPixels.CenterX,$finalPixels.CenterX)
}
finally {
    Remove-Item -LiteralPath $interactionRoot -Recurse -Force -ErrorAction Stop
}

Write-HenkaGeneratedRootMarker `
    -RepoRoot $repoRoot `
    -Path $validationRoot `
    -Purpose "stable external game template validation scratch" `
    -RetentionClass "CACHE" `
    -Active $false `
    -CleanupEligible $false `
    -CleanupCondition "retained_for_reuse" | Out-Null

Write-Host "[pass] External game template configured, built, and ran successfully."
