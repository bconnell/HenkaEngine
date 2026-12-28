$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'henka_package_license_policy.ps1')
. (Join-Path $PSScriptRoot 'henka_script_common.ps1')
# Use exact repository-authorized license bytes. This exercise tests copy/integrity, not distribution rights.
# The production packager owns the reparse guard; same interface for this test.
function Assert-NoReparsePoints {
    param([string]$Path,[string]$Description)
    if ((Get-Item -LiteralPath $Path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Unsafe fixture path: $Description" }
}
$root = Join-Path ([IO.Path]::GetTempPath()) ("henka-license-fixture-" + [Guid]::NewGuid().ToString('N'))
$null = [IO.Directory]::CreateDirectory($root)
try {
    $source = Join-Path $root 'source.txt'
    $repoRoot = Split-Path -Parent $PSScriptRoot
    Copy-Item -LiteralPath (Join-Path $repoRoot 'LICENSE') -Destination $source
    $sourceHash = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
    $stage = Join-Path $root 'stage'
    $null = [IO.Directory]::CreateDirectory($stage)
    $plan = @(foreach ($name in @('LICENSE','licenses/SDL3/LICENSE.txt','licenses/SDL3/src/hidapi/LICENSE.txt','licenses/SDL3/src/hidapi/LICENSE-bsd.txt','licenses/SDL3/src/hidapi/LICENSE-gpl3.txt','licenses/SDL3/src/hidapi/LICENSE-orig.txt','licenses/SDL3/src/video/yuv2rgb/LICENSE','licenses/MINIAUDIO/LICENSE','licenses/STB/LICENSE','licenses/LUA/lua.h')) {
        [pscustomobject]@{Source=$source;Relative=$name}
    })
    $revision = "0" * 40
    $providerPins = "Henka@repository-source, SDL3@$revision, MINIAUDIO@$revision, STB@$revision, LUA@$revision"
    $hash = Copy-HenkaPackageLicensePlan -Plan $plan -PackageRoot $stage
    if ((Get-FileHash -LiteralPath (Join-Path $stage 'LICENSE') -Algorithm SHA256).Hash -ne $sourceHash) { throw 'Actual MIT license bytes changed' }
    if (-not (Test-HenkaPackageLicenseManifest -PackageRoot $stage -ExpectedHash $hash -ProviderPins $providerPins)) { throw 'Valid fixture rejected' }
    $lua = Join-Path $stage 'licenses/LUA/lua.h'
    [IO.File]::WriteAllText($lua,'altered fixture')
    if (Test-HenkaPackageLicenseManifest -PackageRoot $stage -ExpectedHash $hash -ProviderPins $providerPins) { throw 'Altered notice accepted' }
    Remove-Item -LiteralPath $lua
    if (Test-HenkaPackageLicenseManifest -PackageRoot $stage -ExpectedHash $hash -ProviderPins $providerPins) { throw 'Missing optional linked notice accepted' }
    $manifest = Join-Path $stage 'LICENSES.sha256'
    $withoutLua = @(Get-Content -LiteralPath $manifest | Where-Object { $_ -notmatch 'licenses/LUA/' })
    Write-HenkaUtf8NoBom -Path $manifest -Text (($withoutLua -join [char]10) + [char]10)
    $mutatedHash = (Get-FileHash -LiteralPath $manifest -Algorithm SHA256).Hash
    if (Test-HenkaPackageLicenseManifest -PackageRoot $stage -ExpectedHash $mutatedHash -ProviderPins $providerPins) { throw 'Omitted enabled provider accepted after manifest rehash' }
    Remove-Item -LiteralPath $source
    $failed = $false
    try { $null = Copy-HenkaPackageLicensePlan -Plan $plan -PackageRoot $stage } catch { $failed = $true }
    if (-not $failed) { throw 'Missing license input accepted' }
    $cache = @{HENKA_BUILD_CLIENT='ON'; HENKA_ENABLE_NETWORK='OFF';
        HENKA_ENABLE_LUA='OFF'; HENKA_ENABLE_KTX2_TRANSCODER='OFF'}
    $providers = @(Get-HenkaPackageEnabledLicenseProviders -Cache $cache)
    if ($providers.Count -ne 3 -or $providers -contains 'KTXSOFTWARE') { throw 'Disabled optional providers included' }
    $cache['HENKA_ENABLE_KTX2_TRANSCODER'] = 'ON'
    if (@(Get-HenkaPackageEnabledLicenseProviders -Cache $cache) -notcontains 'KTXSOFTWARE') { throw 'Enabled KTX omitted' }
    $build = Join-Path $root 'build'
    $null = [IO.Directory]::CreateDirectory($build)
    $missingKtx = Join-Path $root 'missing-ktx'
    [IO.File]::WriteAllLines((Join-Path $build 'CMakeCache.txt'), @(
        'HENKA_BUILD_CLIENT:BOOL=ON','HENKA_ENABLE_NETWORK:BOOL=OFF',
        'HENKA_ENABLE_LUA:BOOL=OFF','HENKA_ENABLE_KTX2_TRANSCODER:BOOL=ON',
        "FETCHCONTENT_SOURCE_DIR_KTXSOFTWARE:PATH=$missingKtx"))
    $blocked = $false
    try { $null = Get-HenkaPackageLicensePlan -RepositoryRoot $repoRoot -BuildRoot $build }
    catch { $blocked = $_.Exception.Message -match 'Missing configured notice source: KTXSOFTWARE' }
    if (-not $blocked) { throw 'Enabled missing KTX source did not fail closed' }
    Write-Host 'License copy, manifest, alteration, missing-source and KTX optional feature checks PASS'
} finally {
    # Only the owned unique temporary fixture is removed.
    Remove-Item -LiteralPath $root -Recurse -Force
}
