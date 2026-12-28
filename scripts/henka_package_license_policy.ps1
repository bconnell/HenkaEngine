function Get-HenkaPackageEnabledLicenseProviders {
    param([hashtable]$Cache,[ValidateSet("Sandbox","DedicatedServer")][string]$Target="Sandbox")
    foreach ($option in @('HENKA_BUILD_CLIENT','HENKA_ENABLE_NETWORK','HENKA_ENABLE_LUA','HENKA_ENABLE_KTX2_TRANSCODER')) {
        if (-not $cache.ContainsKey($option) -or $cache[$option] -notmatch '^(ON|OFF)$') { throw "Unproven runtime feature: $option" }
    }
    $providers = @('MINIAUDIO','STB')
    if ($Target -eq 'Sandbox') {
        if ($cache['HENKA_BUILD_CLIENT'] -ne 'ON') { throw 'Sandbox package requires a client build' }
        $providers = @('SDL3') + $providers
    } else {
        if (-not $cache.ContainsKey('HENKA_BUILD_DEDICATED_SERVER') -or $cache['HENKA_BUILD_DEDICATED_SERVER'] -ne 'ON') {
            throw 'Dedicated server package requires a configured server target'
        }
    }
    if ($cache['HENKA_ENABLE_NETWORK'] -eq 'ON') { $providers += 'ENET' }
    if ($cache['HENKA_ENABLE_LUA'] -eq 'ON') { $providers += 'LUA' }
    if ($Target -eq 'Sandbox' -and $cache['HENKA_ENABLE_KTX2_TRANSCODER'] -eq 'ON') { $providers = @('KTXSOFTWARE') + $providers }
    return $providers
}

function Get-HenkaPackageLicensePlan {
    param([string]$RepositoryRoot, [string]$BuildRoot,[ValidateSet("Sandbox","DedicatedServer")][string]$Target="Sandbox")
    $cache = @{}
    foreach ($line in Get-Content -LiteralPath (Join-Path $BuildRoot 'CMakeCache.txt')) {
        if ($line -match '^([^#/][^:]*):[^=]+=(.*)$') { $cache[$Matches[1]] = $Matches[2] }
    }
    $providers = @(Get-HenkaPackageEnabledLicenseProviders -Cache $cache -Target $Target)
    $definitions = Get-HenkaCMakeFetchContentDefinitions
    $pins = Get-HenkaCMakeFetchContentPins -PinSourceRoot $RepositoryRoot
    $plan = @([pscustomobject]@{Provider='Henka'; Revision='repository-source'; Source=(Join-Path $RepositoryRoot 'LICENSE'); Relative='LICENSE'})
    foreach ($provider in $providers) {
        $definition = $definitions[$provider]
        $pin = $pins[$definition.FetchContentName.ToUpperInvariant()]
        if ($null -eq $pin -or -not $pin.Immutable) { throw "Missing pinned provider: $provider" }
        $override = "FETCHCONTENT_SOURCE_DIR_$provider"
        if ($cache.ContainsKey($override) -and $cache[$override]) { $source = $cache[$override] }
        else {
            if (-not $cache.ContainsKey('FETCHCONTENT_BASE_DIR')) { throw 'Missing configured dependency base' }
            $source = Join-Path $cache['FETCHCONTENT_BASE_DIR'] $definition.RelativePath
        }
        if (-not (Test-Path -LiteralPath $source -PathType Container)) { throw "Missing configured notice source: $provider" }
        $verificationArguments = @{RepositoryRoot=$RepositoryRoot;SourceRoot=$source;Marker=$definition.Marker;PinnedCommit=$pin.Commit;PinnedRepository=$pin.Repository}
        $verified = Test-HenkaPinnedFetchContentSource @verificationArguments
        if (-not $verified.Available) { throw "Notice source $provider is unverified: $($verified.RejectionReason)" }
        $relativePaths = switch ($provider) {
            'SDL3' { @('LICENSE.txt','src/hidapi/LICENSE.txt','src/hidapi/LICENSE-bsd.txt','src/hidapi/LICENSE-gpl3.txt','src/hidapi/LICENSE-orig.txt','src/video/yuv2rgb/LICENSE') }
            'LUA' { @('lua.h') } # Exact upstream header includes its copyright/license block.
            'KTXSOFTWARE' {
                # Reference notice collections include optional source components;
                # presence of a notice is not an assertion of linkage.
                $tracked = @(& (Get-HenkaGitPath) -C $source ls-files -- 'LICENSE.md' 'NOTICE.md' 'LICENSES/*' 'lib/astc-encoder/LICENSE.txt' 'lib/basisu/LICENSE' 'lib/basisu/LICENSES/*' 'lib/basisu/zstd/LICENSE' 'lib/dfdutils/LICENSE.adoc' 'lib/dfdutils/LICENSES/*')
                if ($LASTEXITCODE -ne 0) { throw 'Cannot enumerate KTX notices' }
                foreach ($required in @('LICENSE.md','NOTICE.md','lib/astc-encoder/LICENSE.txt','lib/basisu/LICENSE','lib/basisu/zstd/LICENSE','lib/dfdutils/LICENSE.adoc')) {
                    if ($tracked -notcontains $required) { throw "Missing KTX notice: $required" }
                }
                @($tracked | Sort-Object)
            }
            default { @('LICENSE') }
        }
        foreach ($relative in $relativePaths) {
            $plan += [pscustomobject]@{Provider=$provider;Revision=$pin.Commit;Source=(Join-Path $source $relative);Relative="licenses/$provider/$relative"}
        }
    }
    return $plan
}

function Copy-HenkaPackageLicensePlan {
    param([object[]]$Plan,[string]$PackageRoot)
    $rows = @()
    foreach ($entry in $Plan) {
        if (-not (Test-Path -LiteralPath $entry.Source -PathType Leaf)) { throw "Missing license input: $($entry.Source)" }
        Assert-NoReparsePoints -Path $entry.Source -Description 'License source'
        $destination = Join-Path $PackageRoot $entry.Relative
        $null = [IO.Directory]::CreateDirectory((Split-Path -Parent $destination))
        $hash = (Get-FileHash -LiteralPath $entry.Source -Algorithm SHA256).Hash
        Copy-Item -LiteralPath $entry.Source -Destination $destination -ErrorAction Stop
        if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -ne $hash) { throw "License copy hash mismatch: $($entry.Relative)" }
        $rows += "$hash  $($entry.Relative)"
    }
    $manifest = Join-Path $PackageRoot 'LICENSES.sha256'
    Write-HenkaUtf8NoBom -Path $manifest -Text (($rows -join [char]10) + [char]10)
    return (Get-FileHash -LiteralPath $manifest -Algorithm SHA256).Hash
}

function Test-HenkaPackageLicenseManifest {
    param([string]$PackageRoot,[string]$ExpectedHash,[string]$ProviderPins,[ValidateSet("Sandbox","DedicatedServer")][string]$Target="Sandbox")
    try {
        $providers = @{}
        foreach ($entry in @($ProviderPins -split ', ')) {
            if ($entry -notmatch '^(Henka|SDL3|MINIAUDIO|STB|ENET|LUA|KTXSOFTWARE)@(repository-source|[0-9a-fA-F]{40})$') { return $false }
            $provider = $Matches[1]; $revision = $Matches[2]
            if ($providers.ContainsKey($provider) -or (($provider -eq 'Henka') -ne ($revision -eq 'repository-source'))) { return $false }
            $providers[$provider] = $true
        }
        $requiredProviders = @('Henka','MINIAUDIO','STB')
        if ($Target -eq 'Sandbox') { $requiredProviders += 'SDL3' }
        elseif ($providers.ContainsKey('SDL3') -or $providers.ContainsKey('KTXSOFTWARE')) { return $false }
        foreach ($required in $requiredProviders) {
            if (-not $providers.ContainsKey($required)) { return $false }
        }
        $manifest = Join-Path $PackageRoot 'LICENSES.sha256'
        if ($ExpectedHash -notmatch '^[0-9a-fA-F]{64}$' -or
            (Get-FileHash -LiteralPath $manifest -Algorithm SHA256).Hash -ne $ExpectedHash) { return $false }
        $seen = @{}
        foreach ($line in Get-Content -LiteralPath $manifest) {
            if ($line -notmatch '^([0-9a-fA-F]{64})  (LICENSE|licenses/[A-Za-z0-9_./-]+)$') { return $false }
            $hash = $Matches[1]; $relative = $Matches[2]
            if ($relative.Split('/') -contains '..' -or $seen.ContainsKey($relative)) { return $false }
            if ($relative.StartsWith('licenses/') -and -not $providers.ContainsKey($relative.Split('/')[1])) { return $false }
            $seen[$relative] = $true
            $path = Join-Path $PackageRoot $relative
            Assert-NoReparsePoints -Path $path -Description 'License package verification'
            if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $hash) { return $false }
        }
        $requiredNotices = @('LICENSE','licenses/MINIAUDIO/LICENSE','licenses/STB/LICENSE')
        if ($Target -eq 'Sandbox') {
            $requiredNotices += @('licenses/SDL3/LICENSE.txt','licenses/SDL3/src/hidapi/LICENSE.txt',
                'licenses/SDL3/src/hidapi/LICENSE-bsd.txt','licenses/SDL3/src/hidapi/LICENSE-gpl3.txt',
                'licenses/SDL3/src/hidapi/LICENSE-orig.txt','licenses/SDL3/src/video/yuv2rgb/LICENSE')
        }
        if ($providers.ContainsKey('ENET')) { $requiredNotices += 'licenses/ENET/LICENSE' }
        if ($providers.ContainsKey('LUA')) { $requiredNotices += 'licenses/LUA/lua.h' }
        if ($providers.ContainsKey('KTXSOFTWARE')) {
            $requiredNotices += @('licenses/KTXSOFTWARE/LICENSE.md','licenses/KTXSOFTWARE/NOTICE.md',
                'licenses/KTXSOFTWARE/lib/astc-encoder/LICENSE.txt','licenses/KTXSOFTWARE/lib/basisu/LICENSE',
                'licenses/KTXSOFTWARE/lib/basisu/zstd/LICENSE','licenses/KTXSOFTWARE/lib/dfdutils/LICENSE.adoc')
        }
        foreach ($required in $requiredNotices) { if (-not $seen.ContainsKey($required)) { return $false } }
        return $true
    } catch { return $false }
}
