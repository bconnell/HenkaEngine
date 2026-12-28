# The dedicated target currently uses static runtime dependencies only.
# Reject new app-local dynamic libraries until their lineage and notice policy
# is explicitly reviewed; system-serviced Windows/MSVC runtimes are separate.
function Assert-HenkaDedicatedServerStaticRuntime {
    param([string]$BuildRoot,[string]$Configuration,[string]$ExecutablePath)
    $declaration = Join-Path $BuildRoot "henka-dedicated-runtime-dlls-$Configuration.txt"
    if (-not (Test-Path -LiteralPath $declaration -PathType Leaf)) {
        throw 'Missing dedicated-server target DLL declaration; rebuild'
    }
    if (-not [string]::IsNullOrWhiteSpace([IO.File]::ReadAllText($declaration))) {
        throw 'Dedicated-server build declares app-local dynamic libraries; review distribution and notices before packaging'
    }
    $unexpected = @(Get-ChildItem -LiteralPath (Split-Path -Parent $ExecutablePath) -Filter '*.dll' -File -Force)
    if ($unexpected.Count) { throw "Unexpected DLL beside dedicated server: $($unexpected[0].Name)" }
}

function Assert-HenkaDedicatedServerBuildReceipt {
    param($Receipt,[string]$BuildRoot,[string]$Configuration,[string]$ExecutablePath,
        [string]$SourceCommit,[string]$SourceState,[string]$SourceIdentity)
    $relative = "examples/dedicated_server/$Configuration/henka_dedicated_server.exe"
    if ($Receipt.schema_version -ne 3 -or $Receipt.configuration -ne $Configuration -or
        $Receipt.artifact_kind -ne 'executable' -or $Receipt.executable_relative_path -ne $relative -or
        $Receipt.artifact_relative_path -ne $relative -or
        $Receipt.commit_sha -ne $SourceCommit -or $Receipt.source_state -ne $SourceState -or
        $Receipt.source_identity -ne $SourceIdentity) { throw 'Dedicated-server build receipt does not match exact candidate' }
    $hash = (Get-FileHash -LiteralPath $ExecutablePath -Algorithm SHA256).Hash
    if ($Receipt.executable_sha256 -ne $hash -or $Receipt.artifact_sha256 -ne $hash) {
        throw 'Dedicated-server executable changed after build receipt'
    }
    if ($Receipt.dedicated_cache_sha256 -ne (Get-FileHash -LiteralPath (Join-Path $BuildRoot 'CMakeCache.txt') -Algorithm SHA256).Hash) {
        throw 'Dedicated-server configure state changed after build receipt'
    }
    Assert-HenkaDedicatedServerStaticRuntime -BuildRoot $BuildRoot -Configuration $Configuration -ExecutablePath $ExecutablePath
}

function Copy-HenkaDedicatedServerSave {
    param([string]$Source,[string]$StagingRoot)
    $destination = Join-Path $StagingRoot 'save'
    if (Test-Path -LiteralPath $destination) { throw 'Save staging destination already exists' }
    Copy-Item -LiteralPath $Source -Destination $StagingRoot -Recurse -Force
    $sourcePrefix = [IO.Path]::GetFullPath($Source).TrimEnd([char[]]@('/','\')) + [IO.Path]::DirectorySeparatorChar
    $files = @(Get-ChildItem -LiteralPath $Source -File -Recurse -Force)
    $copied = @(Get-ChildItem -LiteralPath $destination -File -Recurse -Force)
    if ($files.Count -ne $copied.Count) { throw 'Operator save copy count changed' }
    foreach ($file in $files) {
        $relative = $file.FullName.Substring($sourcePrefix.Length)
        if ((Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash -ne
            (Get-FileHash -LiteralPath (Join-Path $destination $relative) -Algorithm SHA256).Hash) {
            throw "Operator save copy changed: $relative"
        }
    }
}
