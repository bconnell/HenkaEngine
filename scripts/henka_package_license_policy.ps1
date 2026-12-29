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
                $tree = @(& (Get-HenkaGitPath) --no-replace-objects -C $source ls-tree -r $pin.Commit -- 'LICENSE.md' 'NOTICE.md' 'LICENSES' 'lib/astc-encoder/LICENSE.txt' 'lib/basisu/LICENSE' 'lib/basisu/LICENSES' 'lib/basisu/zstd/LICENSE' 'lib/dfdutils/LICENSE.adoc' 'lib/dfdutils/LICENSES')
                if ($LASTEXITCODE -ne 0) { throw 'Cannot enumerate pinned KTX notices' }
                $tracked = @(foreach ($record in $tree) {
                    if ($record -cnotmatch '^([0-9]{6}) blob ([0-9a-f]{40})	([A-Za-z0-9_./-]+)$') { throw 'Unexpected KTX notice tree entry' }
                    $mode = $Matches[1]; $object = $Matches[2]; $path = $Matches[3]
                    if ($path.Split('/') -contains '..') { throw 'Unsafe KTX notice path' }
                    if ($mode -ne '100644' -and -not ($mode -eq '120000' -and
                        $pin.Commit -eq '91ace88675ac59a97e55d0378a6602a9ae6b98bd' -and
                        $path -ceq 'NOTICE.md' -and $object -eq 'f0c4298632f957385e61afc91647f6faeb78e804')) {
                        throw "Unexpected KTX notice object mode: $path"
                    }
                    $path
                })
                foreach ($required in @('LICENSE.md','NOTICE.md','lib/astc-encoder/LICENSE.txt','lib/basisu/LICENSE','lib/basisu/zstd/LICENSE','lib/dfdutils/LICENSE.adoc')) {
                    if ($tracked -notcontains $required) { throw "Missing KTX notice: $required" }
                }
                @($tracked | Sort-Object)
            }
            default { @('LICENSE') }
        }
        foreach ($relative in $relativePaths) {
            $plan += [pscustomobject]@{Provider=$provider;Revision=$pin.Commit;Source=(Join-Path $source $relative);Relative="licenses/$provider/$relative";SourceRoot=$verified.SourceRoot;RepositoryRoot=$RepositoryRoot}
        }
    }
    return $plan
}

# Only the exact KTX v4.3.2 NOTICE alias below is materialized from its
# pinned Git blob. The filesystem link itself is never followed or copied.
function Assert-HenkaNoticeOrdinaryAncestors {
    param([string]$Path,[switch]$AllowMissing)
    $parent = Split-Path -Parent ([IO.Path]::GetFullPath($Path))
    while ($parent) {
        $item = Get-Item -LiteralPath $parent -Force -ErrorAction SilentlyContinue
        if ($null -eq $item) {
            if (-not $AllowMissing) { throw "Missing notice ancestor: $parent" }
        } elseif (-not $item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Unsafe notice ancestor: $parent"
        }
        $next = Split-Path -Parent $parent
        if ($next -eq $parent) { break }
        $parent = $next
    }
}

function Get-HenkaNoticeByteHash {
    param([byte[]]$Bytes)
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try { return ([BitConverter]::ToString($algorithm.ComputeHash($Bytes))).Replace('-','') }
    finally { $algorithm.Dispose() }
}

function Assert-HenkaKtxNoticeCheckout {
    param([string]$SourceRoot,[string]$ExpectedTargetHash,[string]$ExpectedCrLfHash,[switch]$AllowNormalizedTarget)
    $linkPath = Join-Path $SourceRoot 'NOTICE.md'
    $targetPath = Join-Path $SourceRoot 'LICENSE.md'
    Assert-HenkaNoticeOrdinaryAncestors -Path $linkPath
    $link = Get-Item -LiteralPath $linkPath -Force -ErrorAction Stop
    if ($link.PSIsContainer) { throw 'KTX NOTICE alias is not a file' }
    if ($link.Attributes -band [IO.FileAttributes]::ReparsePoint) {
        $targets = @($link.Target)
        # Windows PowerShell may expose the normalized absolute target
        # instead of the stored relative link. Permit only the exact
        # confined path, and only after the caller has independently
        # verified the clean, normal pinned Git index and symlink mode.
        $targetMatches = $targets.Count -eq 1 -and ([string]$targets[0] -ceq 'LICENSE.md' -or
            ($AllowNormalizedTarget -and [string]::Equals([string]$targets[0],
                [IO.Path]::GetFullPath($targetPath),(Get-HenkaPathComparison))))
        if ($link.LinkType -cne 'SymbolicLink' -or -not $targetMatches) {
            throw 'KTX NOTICE alias target differs from the pinned Git link'
        }
    } else {
        # Git for Windows may check out mode 120000 as its literal link text.
        if ((Get-FileHash -LiteralPath $linkPath -Algorithm SHA256).Hash -ne
            '4673A3ABA01813B595DE187A7A6E9E63A3491D55821606FECD9F13A10C188A1D') {
            throw 'KTX NOTICE alias text differs from the pinned Git link'
        }
    }
    # Never follow the link to read the target. Name and parent are fixed;
    # target must be a normal file and match only the exact pinned bytes
    # or Git's ordinary full LF->CRLF checkout transformation.
    $target = Get-Item -LiteralPath $targetPath -Force -ErrorAction Stop
    if ($target.PSIsContainer -or ($target.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'KTX NOTICE target is not an ordinary file'
    }
    $targetHash = (Get-FileHash -LiteralPath $targetPath -Algorithm SHA256).Hash
    if ($targetHash -ne $ExpectedTargetHash -and $targetHash -ne $ExpectedCrLfHash) {
        throw 'KTX NOTICE target bytes differ from the pinned Git blob'
    }
}

function Get-HenkaRawPinnedNoticeBlob {
    param([string]$SourceRoot,[string]$Object,[int]$ExpectedLength,[string]$ExpectedSha256)
    if ($Object -cnotmatch '^[0-9a-f]{40}$' -or $ExpectedLength -le 0 -or $ExpectedLength -gt 4096) {
        throw 'Invalid pinned notice blob contract'
    }
    # Binary stream avoids Windows PowerShell's native text redirection
    # encoding/newline transformations. Read at most the exact known length.
    $process = New-Object Diagnostics.Process
    $process.StartInfo.FileName = Get-HenkaGitPath
    $process.StartInfo.WorkingDirectory = [IO.Path]::GetFullPath($SourceRoot)
    $process.StartInfo.Arguments = "--no-replace-objects cat-file blob $Object"
    $process.StartInfo.UseShellExecute = $false
    $process.StartInfo.CreateNoWindow = $true
    $process.StartInfo.RedirectStandardOutput = $true
    $process.StartInfo.RedirectStandardInput = $true
    $process.StartInfo.EnvironmentVariables['GIT_TERMINAL_PROMPT'] = '0'
    $process.StartInfo.EnvironmentVariables['GIT_NO_LAZY_FETCH'] = '1'
    $started = $false
    try {
        $started = $process.Start()
        if (-not $started) { throw 'Cannot read pinned notice Git blob' }
        # Bound the entire stream read, EOF verification and process exit
        # with one deadline. No interactive stdin or lazy object fetching.
        $process.StandardInput.Close()
        $clock = [Diagnostics.Stopwatch]::StartNew()
        $bytes = New-Object byte[] $ExpectedLength
        $stream = $process.StandardOutput.BaseStream
        $offset = 0
        while ($offset -lt $bytes.Length) {
            $read = $stream.ReadAsync($bytes,$offset,$bytes.Length-$offset)
            $remaining = [int][Math]::Max(0,10000-$clock.ElapsedMilliseconds)
            if (-not $read.Wait($remaining)) { throw 'Pinned notice Git blob read timed out' }
            $count = $read.Result
            if ($count -le 0) { break }
            $offset += $count
        }
        $extraByte = New-Object byte[] 1
        $extraRead = $stream.ReadAsync($extraByte,0,1)
        $remaining = [int][Math]::Max(0,10000-$clock.ElapsedMilliseconds)
        if (-not $extraRead.Wait($remaining)) { throw 'Pinned notice Git blob EOF timed out' }
        if ($offset -ne $bytes.Length -or $extraRead.Result -ne 0) {
            throw 'Pinned notice Git blob length differs'
        }
        $remaining = [int][Math]::Max(0,10000-$clock.ElapsedMilliseconds)
        if (-not $process.WaitForExit($remaining) -or $process.ExitCode -ne 0 -or
            (Get-HenkaNoticeByteHash -Bytes $bytes) -ne $ExpectedSha256) {
            throw 'Pinned notice Git blob bytes differ'
        }
        return ,$bytes
    } finally {
        if ($started -and -not $process.HasExited) {
            try { $process.Kill(); $null = $process.WaitForExit(2000) } catch { }
        }
        $process.Dispose()
    }
}

function Get-HenkaPinnedKtxNoticeBytes {
    param([string]$RepositoryRoot,[string]$SourceRoot)
    $pin = '91ace88675ac59a97e55d0378a6602a9ae6b98bd'
    $targetObject = '7b6d05fe48078bd0f9450f896c7fac39c1e720d5'
    $linkObject = 'f0c4298632f957385e61afc91647f6faeb78e804'
    $targetHash = '0F92B4CE771585DFEBC963EDE074A30B4431B9E327911DB44097D83CCF372128'
    $targetCrLfHash = '0C70883014A1F57B46F0F50D0BFB7D2C056FBAB12D75190CCB48CBE4C7627C24'
    $verification = Test-HenkaPinnedFetchContentSource -RepositoryRoot $RepositoryRoot -SourceRoot $SourceRoot -Marker 'CMakeLists.txt' -PinnedCommit $pin -PinnedRepository 'https://github.com/KhronosGroup/KTX-Software.git'
    if (-not $verification.Available) { throw "KTX NOTICE source lost pinned ownership: $($verification.RejectionReason)" }
    $source = $verification.SourceRoot
    Assert-HenkaNoticeOrdinaryAncestors -Path (Join-Path $source 'NOTICE.md')
    $git = Get-HenkaGitPath
    $head = [string](& $git --no-replace-objects -C $source rev-parse --verify HEAD)
    if ($LASTEXITCODE -ne 0 -or $head.Trim() -ne $pin) { throw 'KTX NOTICE source is not the exact pinned commit' }
    $tree = @(& $git --no-replace-objects -C $source ls-tree $pin -- 'LICENSE.md' 'NOTICE.md')
    if ($LASTEXITCODE -ne 0 -or $tree.Count -ne 2 -or
        $tree -cnotcontains "100644 blob $targetObject`tLICENSE.md" -or
        $tree -cnotcontains "120000 blob $linkObject`tNOTICE.md") {
        throw 'KTX NOTICE alias or target differs from the pinned Git tree'
    }
    $normalIndex = @(& $git --no-replace-objects -C $source ls-files -v -- 'LICENSE.md' 'NOTICE.md')
    if ($LASTEXITCODE -ne 0 -or $normalIndex.Count -ne 2 -or
        $normalIndex -cnotcontains 'H LICENSE.md' -or $normalIndex -cnotcontains 'H NOTICE.md') {
        throw 'KTX NOTICE index is missing a normal tracked path or masks working-tree changes'
    }
    $allowNormalizedTarget = $false
    if ([IO.Path]::DirectorySeparatorChar -eq [char]92) {
        $symbolicLinks = [string](& $git -C $source config --bool core.symlinks)
        $allowNormalizedTarget = $symbolicLinks.Trim() -ne 'false'
    }
    Assert-HenkaKtxNoticeCheckout -SourceRoot $source -ExpectedTargetHash $targetHash -ExpectedCrLfHash $targetCrLfHash -AllowNormalizedTarget:$allowNormalizedTarget
    $linkBytes = Get-HenkaRawPinnedNoticeBlob -SourceRoot $source -Object $linkObject -ExpectedLength 10 -ExpectedSha256 '4673A3ABA01813B595DE187A7A6E9E63A3491D55821606FECD9F13A10C188A1D'
    if ([Text.Encoding]::ASCII.GetString($linkBytes) -cne 'LICENSE.md') { throw 'KTX NOTICE Git link target differs' }
    return ,(Get-HenkaRawPinnedNoticeBlob -SourceRoot $source -Object $targetObject -ExpectedLength 1523 -ExpectedSha256 $targetHash)
}

function Copy-HenkaPackageLicensePlan {
    param([object[]]$Plan,[string]$PackageRoot)
    $rows = @()
    foreach ($entry in $Plan) {
        $destination = Join-Path $PackageRoot $entry.Relative
        if ($entry.PSObject.Properties['Provider'] -and $entry.Provider -eq 'KTXSOFTWARE' -and
            $entry.PSObject.Properties['Revision'] -and $entry.Revision -eq '91ace88675ac59a97e55d0378a6602a9ae6b98bd' -and
            $entry.Relative -ceq 'licenses/KTXSOFTWARE/NOTICE.md') {
            if (-not $entry.PSObject.Properties['SourceRoot'] -or -not $entry.PSObject.Properties['RepositoryRoot'] -or
                -not [string]::Equals([IO.Path]::GetFullPath($entry.Source),
                    [IO.Path]::GetFullPath((Join-Path $entry.SourceRoot 'NOTICE.md')),(Get-HenkaPathComparison))) {
                throw 'KTX NOTICE plan path does not match the pinned provider'
            }
            $bytes = Get-HenkaPinnedKtxNoticeBytes -RepositoryRoot $entry.RepositoryRoot -SourceRoot $entry.SourceRoot
            $hash = Get-HenkaNoticeByteHash -Bytes $bytes
            Assert-HenkaNoticeOrdinaryAncestors -Path $destination -AllowMissing
            $null = [IO.Directory]::CreateDirectory((Split-Path -Parent $destination))
            Assert-HenkaNoticeOrdinaryAncestors -Path $destination
            $existing = Get-Item -LiteralPath $destination -Force -ErrorAction SilentlyContinue
            if ($null -ne $existing -and ($existing.PSIsContainer -or
                ($existing.Attributes -band [IO.FileAttributes]::ReparsePoint))) {
                throw 'KTX NOTICE destination is not an ordinary file'
            }
            Assert-NoReparsePoints -Path $destination -Description 'KTX NOTICE destination'
            [IO.File]::WriteAllBytes($destination,$bytes)
        } else {
            if (-not (Test-Path -LiteralPath $entry.Source -PathType Leaf)) { throw "Missing license input: $($entry.Source)" }
            Assert-NoReparsePoints -Path $entry.Source -Description 'License source'
            $null = [IO.Directory]::CreateDirectory((Split-Path -Parent $destination))
            $hash = (Get-FileHash -LiteralPath $entry.Source -Algorithm SHA256).Hash
            Copy-Item -LiteralPath $entry.Source -Destination $destination -ErrorAction Stop
        }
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
            $providers[$provider] = $revision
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
            if ($relative -ceq 'licenses/KTXSOFTWARE/NOTICE.md' -and
                $providers['KTXSOFTWARE'] -eq '91ace88675ac59a97e55d0378a6602a9ae6b98bd' -and
                $hash -ne '0F92B4CE771585DFEBC963EDE074A30B4431B9E327911DB44097D83CCF372128') { return $false }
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
