. (Join-Path $PSScriptRoot "henka_ci_software_opengl_policy.ps1")

# CMake target-declared local DLLs only. Windows and MSVC runtime servicing
# remains outside this app-local lineage contract.
function Resolve-HenkaRuntimeDllFile {
    param([string]$BuildRoot,[string]$Path)
    $root = [IO.Path]::GetFullPath($BuildRoot).TrimEnd([char[]]@('/','\'))
    $full = [IO.Path]::GetFullPath($Path)
    $prefix = $root + [IO.Path]::DirectorySeparatorChar
    if (-not $full.StartsWith($prefix,[StringComparison]::OrdinalIgnoreCase)) {
        throw "Declared runtime DLL leaves build root: $Path"
    }
    $relative = $full.Substring($prefix.Length).Replace('\','/')
    $cursor = $root
    foreach ($part in $relative.Split('/')) {
        $cursor = Join-Path $cursor $part
        $item = Get-Item -LiteralPath $cursor -Force
        if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
            throw "Declared runtime DLL crosses a reparse point: $Path"
        }
    }
    if (-not (Test-Path -LiteralPath $full -PathType Leaf)) { throw "Declared runtime DLL missing: $Path" }
    return $full
}

function Get-HenkaDeclaredRuntimeDllPlan {
    param([string]$BuildRoot,[string]$Configuration,[string]$ExecutablePath)
    $listFile = Join-Path $BuildRoot "henka-sandbox-runtime-dlls-$Configuration.txt"
    if (-not (Test-Path -LiteralPath $listFile -PathType Leaf)) { throw 'Missing CMake runtime DLL declaration; rebuild before packaging' }
    $listFile = Resolve-HenkaRuntimeDllFile -BuildRoot $BuildRoot -Path $listFile
    $seen = @{}
    $plan = @(foreach ($line in Get-Content -LiteralPath $listFile) {
        if ([string]::IsNullOrWhiteSpace($line)) { continue }
        if (-not [IO.Path]::IsPathRooted($line)) { throw "Runtime DLL declaration is not absolute: $line" }
        $full = Resolve-HenkaRuntimeDllFile -BuildRoot $BuildRoot -Path $line
        $name = [IO.Path]::GetFileName($full)
        if ($name -notmatch '^[A-Za-z0-9_.-]+[.]dll$' -or $seen.ContainsKey($name)) { throw "Invalid or duplicate declared runtime DLL name: $name" }
        $hash = (Get-FileHash -LiteralPath $full -Algorithm SHA256).Hash.ToLowerInvariant()
        $seen[$name] = $hash
        [pscustomobject]@{name=$name;relative_path=$full.Substring(([IO.Path]::GetFullPath($BuildRoot).TrimEnd([char[]]@('/','\')) + [IO.Path]::DirectorySeparatorChar).Length).Replace('\','/');sha256=$hash}
    })
    $siblingDirectory = Split-Path -Parent $ExecutablePath
    $ciNames = @()
    if (Test-Path -LiteralPath (Join-Path $siblingDirectory '.henka-ci-opengl-target.json')) {
        $ciNames = @(Get-HenkaOwnedCiOpenGLNames -TargetDirectory $siblingDirectory)
        foreach ($ciName in $ciNames) {
            if ($seen.ContainsKey($ciName)) { throw "CI-only DLL collides with declared distribution DLL: $ciName" }
        }
    }
    foreach ($dll in @(Get-ChildItem -LiteralPath $siblingDirectory -Filter '*.dll' -File -Force)) {
        if (-not $seen.ContainsKey($dll.Name)) {
            if ($null -eq $ciNames -or $ciNames -notcontains $dll.Name) {
                throw "Undeclared DLL beside Sandbox executable: $($dll.Name)"
            }
            continue
        }
        $full = Resolve-HenkaRuntimeDllFile -BuildRoot $BuildRoot -Path $dll.FullName
        if ((Get-FileHash -LiteralPath $full -Algorithm SHA256).Hash -ne $seen[$dll.Name]) { throw "Declared sibling DLL differs: $($dll.Name)" }
    }
    return @($plan | Sort-Object name)
}

function Assert-HenkaRuntimeDllPlanMatches {
    param([object[]]$Current,[object[]]$Recorded)
    if ($Current.Count -ne $Recorded.Count) { throw 'Build runtime DLL count changed' }
    for ($i=0; $i -lt $Current.Count; $i++) {
        if ($Current[$i].name -cne $Recorded[$i].name -or
            $Current[$i].relative_path -cne $Recorded[$i].relative_path -or
            $Current[$i].sha256 -cne $Recorded[$i].sha256) { throw 'Build runtime DLL lineage changed' }
    }
}

function Copy-HenkaRuntimeDllPlan {
    param([string]$BuildRoot,[string]$PackageRoot,[object[]]$Plan)
    $rows = @()
    foreach ($entry in $Plan) {
        $source = Resolve-HenkaRuntimeDllFile -BuildRoot $BuildRoot -Path (Join-Path $BuildRoot $entry.relative_path)
        if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash -ne $entry.sha256) { throw "Runtime DLL changed: $($entry.name)" }
        $destination = Join-Path $PackageRoot $entry.name
        if (Test-Path -LiteralPath $destination) { throw "Runtime DLL staging collision: $($entry.name)" }
        Copy-Item -LiteralPath $source -Destination $destination
        if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -ne $entry.sha256) { throw "Runtime DLL copy changed: $($entry.name)" }
        $rows += "$($entry.sha256)  $($entry.name)"
    }
    $manifest = Join-Path $PackageRoot 'RUNTIME-DLLS.sha256'
    # Empty manifest is legitimate for the static dependency build.
    $content = if ($rows.Count) { ($rows -join [char]10) + [char]10 } else { '' }
    [IO.File]::WriteAllText($manifest,$content,[Text.UTF8Encoding]::new($false))
    return (Get-FileHash -LiteralPath $manifest -Algorithm SHA256).Hash
}

function Test-HenkaPackagedRuntimeDllManifest {
    param([string]$PackageRoot,[string]$ExpectedHash)
    try {
        $manifest = Join-Path $PackageRoot 'RUNTIME-DLLS.sha256'
        if ((Get-Item -LiteralPath $manifest -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { return $false }
        if ($ExpectedHash -notmatch '^[0-9a-fA-F]{64}$' -or (Get-FileHash -LiteralPath $manifest -Algorithm SHA256).Hash -ne $ExpectedHash) { return $false }
        $seen = @{}
        foreach ($line in Get-Content -LiteralPath $manifest) {
            if ($line -notmatch '^([0-9a-fA-F]{64})  ([A-Za-z0-9_.-]+[.]dll)$') { return $false }
            $hash=$Matches[1];$name=$Matches[2]
            if ($seen.ContainsKey($name)) { return $false }; $seen[$name]=$true
            $path=Join-Path $PackageRoot $name
            if ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) { return $false }
            if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $hash) { return $false }
        }
        foreach ($dll in @(Get-ChildItem -LiteralPath $PackageRoot -Filter '*.dll' -File -Force)) {
            if (-not $seen.ContainsKey($dll.Name)) { return $false }
        }
        return $true
    } catch { return $false }
}
