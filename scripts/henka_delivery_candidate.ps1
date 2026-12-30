# Clean Release delivery candidates. Packaging and runtime tests remain owned
# by the existing native package scripts. This layer freezes and verifies
# their exact distribution bytes, without deploying or publishing a release.
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

function Get-HenkaDeliveryHash {
    param([Parameter(Mandatory = $true)][string]$Path)
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Assert-HenkaDeliveryRelativePath {
    param([Parameter(Mandatory = $true)][string]$Path)
    if ([string]::IsNullOrWhiteSpace($Path) -or $Path -match '[\\:\x00-\x1f]' -or
        $Path.StartsWith('/') -or $Path.EndsWith('/') -or
        @($Path.Split('/') | Where-Object { $_ -eq '' -or $_ -eq '.' -or $_ -eq '..' -or
            $_ -match '[. ]$' -or $_ -match '^(?i:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|$)' }).Count) {
        throw "Unsafe delivery-relative path: $Path"
    }
}

function Assert-HenkaDeliveryFilePolicy {
    param([Parameter(Mandatory = $true)][string]$Path)
    Assert-HenkaDeliveryRelativePath $Path
    $leaf = $Path.Split('/')[-1]
    if (($leaf -ieq '.henka-user-data-migration.json' -and $Path -cne '.henka-user-data-migration.json') -or
        $Path -match '^(?i:user|save)/' -or $Path -match '(?i:\.pdb$|\.log$|\.tmp$|\.conf$)' -or
        $leaf -match '^(?i:opengl32|libgallium.*|libglapi|mesa.*)\.dll$') {
        throw "User, debug, operator or CI-only data cannot be delivered: $Path"
    }
}

function Get-HenkaDeliveryPackageInventory {
    param([Parameter(Mandatory = $true)][string]$PackageRoot)
    $root = Get-Item -LiteralPath $PackageRoot -Force
    if (-not $root.PSIsContainer -or ($root.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Delivery package must be an ordinary directory.'
    }
    $prefix = $root.FullName.TrimEnd([char[]]@('/', '\')) + [IO.Path]::DirectorySeparatorChar
    $seen = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    $files = New-Object 'System.Collections.Generic.List[object]'
    $directories = New-Object 'System.Collections.Generic.List[string]'
    # Walk one directory at a time so a reparse point is rejected BEFORE
    # enumerating its descendants, including on Windows PowerShell 5.1.
    $pending = New-Object 'System.Collections.Generic.Stack[string]'
    $pending.Push($root.FullName)
    while ($pending.Count -gt 0) {
        foreach ($item in @(Get-ChildItem -LiteralPath $pending.Pop() -Force)) {
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Delivery package contains a reparse point: $($item.Name)"
            }
            if (-not $item.FullName.StartsWith($prefix,[StringComparison]::OrdinalIgnoreCase)) {
                throw 'Package member escaped the source tree.'
            }
            $relative = $item.FullName.Substring($prefix.Length).Replace('\','/')
            Assert-HenkaDeliveryRelativePath $relative
            if (-not $seen.Add($relative)) { throw "Case-colliding package member: $relative" }
            if ($item.PSIsContainer) { $directories.Add($relative); $pending.Push($item.FullName); continue }
            Assert-HenkaDeliveryFilePolicy $relative
            $files.Add([pscustomobject]@{ path=$relative; size_bytes=[long]$item.Length; sha256=(Get-HenkaDeliveryHash $item.FullName) })
        }
    }
    if ($files.Count -eq 0) { throw 'Delivery package is empty.' }
    return [pscustomobject]@{ Files=@($files | Sort-Object -Property path); Directories=@($directories | Sort-Object) }
}

function Get-HenkaDeliveryMarkerValue {
    param([Parameter(Mandatory = $true)][string]$Text,[Parameter(Mandatory = $true)][string]$Name)
    $matches = [regex]::Matches($Text,'(?m)^'+[regex]::Escape($Name)+':[ \t]*(?<value>[^\r\n]+)\r?$')
    if ($matches.Count -ne 1) { throw "Missing or duplicate package marker: $Name" }
    return $matches[0].Groups['value'].Value.Trim()
}

function Assert-HenkaDeliveryMarkerText {
    param(
        [Parameter(Mandatory = $true)][string]$Marker,
        [AllowEmptyString()][string]$MigrationText = '',
        [Parameter(Mandatory = $true)][ValidateSet('HenkaSandbox3D','HenkaDedicatedServer')][string]$PackageName,
        [Parameter(Mandatory = $true)][string]$Commit,
        [Parameter(Mandatory = $true)][string]$SourceIdentity,
        [Parameter(Mandatory = $true)][string]$ExecutableHash
    )
    $schema = if ($PackageName -eq 'HenkaSandbox3D') { '5' } else { '2' }
    foreach ($field in @(
        @('Package schema',$schema), @('Source commit',$Commit), @('Source state','clean'),
        @('Source identity',$SourceIdentity), @('Build configuration','Release')
    )) {
        if ((Get-HenkaDeliveryMarkerValue -Text $Marker -Name $field[0]) -cne $field[1]) {
            throw "Delivery package has unexpected $($field[0])."
        }
    }
    if ($PackageName -eq 'HenkaSandbox3D') {
        if ((Get-HenkaDeliveryMarkerValue -Text $Marker -Name 'Package user data disposition') -cne 'reset') {
            throw 'Delivery sandbox must be built with reset user data.'
        }
        # The native package contract requires a clean reset receipt even
        # when no user files are carried forward.
        $migration = $MigrationText | ConvertFrom-Json
        $keys = @($migration.PSObject.Properties.Name | Sort-Object)
        $date = [DateTimeOffset]::MinValue
        if ($migration.schema_version -ne 1 -or $migration.action -cne 'reset' -or
            ($keys -join ',') -cne 'action,recorded_utc,schema_version' -or
            -not [DateTimeOffset]::TryParse([string]$migration.recorded_utc,[ref]$date)) {
            throw 'Delivery migration receipt was not a clean reset.'
        }
    } elseif ($MigrationText.Length -ne 0) {
        throw 'Unexpected migration receipt in the dedicated-server package.'
    }
    if ($ExecutableHash -cne (Get-HenkaDeliveryMarkerValue -Text $Marker -Name 'Packaged executable SHA-256') -or
        $ExecutableHash -cne (Get-HenkaDeliveryMarkerValue -Text $Marker -Name 'Source executable SHA-256')) {
        throw 'Release package executable provenance mismatch.'
    }
}

function Assert-HenkaDeliveryPackageMarker {
    param(
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $true)][ValidateSet('HenkaSandbox3D','HenkaDedicatedServer')][string]$PackageName,
        [Parameter(Mandatory = $true)][string]$Commit,
        [Parameter(Mandatory = $true)][string]$SourceIdentity
    )
    $exe = if ($PackageName -eq 'HenkaSandbox3D') { 'HenkaSandbox3D.exe' } else { 'henka_dedicated_server.exe' }
    $hash = Get-HenkaDeliveryHash (Join-Path $PackageRoot $exe)
    $marker = [IO.File]::ReadAllText((Join-Path $PackageRoot 'PACKAGE_INFO.txt'))
    $migrationPath = Join-Path $PackageRoot '.henka-user-data-migration.json'
    $migration = if (Test-Path -LiteralPath $migrationPath -PathType Leaf) { [IO.File]::ReadAllText($migrationPath) } else { '' }
    Assert-HenkaDeliveryMarkerText -Marker $marker -MigrationText $migration -PackageName $PackageName -Commit $Commit -SourceIdentity $SourceIdentity -ExecutableHash $hash
    return $hash
}

function Get-HenkaDeliveryZipText {
    param([string]$ArchivePath,[string]$EntryName)
    $zip = [IO.Compression.ZipFile]::OpenRead($ArchivePath)
    try {
        $entries = @($zip.Entries | Where-Object { $_.FullName -ceq $EntryName })
        if ($entries.Count -ne 1) { throw "Expected exactly one ZIP text entry: $EntryName" }
        $reader = New-Object IO.StreamReader($entries[0].Open())
        try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
    } finally { $zip.Dispose() }
}

function Assert-HenkaDeliveryZip {
    param(
        [Parameter(Mandatory = $true)][string]$ArchivePath,
        [Parameter(Mandatory = $true)][string]$PackageName,
        [Parameter(Mandatory = $true)][object[]]$Files,
        [Parameter(Mandatory = $true)][AllowEmptyCollection()][string[]]$Directories
    )
    $expected = New-Object 'System.Collections.Generic.Dictionary[string,object]' ([StringComparer]::OrdinalIgnoreCase)
    $expectedDirectories = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::Ordinal)
    [void]$expectedDirectories.Add($PackageName)
    foreach ($directory in $Directories) {
        Assert-HenkaDeliveryRelativePath $directory
        if (-not $expectedDirectories.Add("$PackageName/$directory")) {
            throw "Duplicate archive directory inventory: $directory"
        }
    }
    foreach ($file in $Files) {
        Assert-HenkaDeliveryFilePolicy ([string]$file.path)
        if ([long]$file.size_bytes -lt 0 -or [string]$file.sha256 -cnotmatch '^[0-9a-f]{64}$') {
            throw 'Invalid delivery inventory entry.'
        }
        $full = "$PackageName/$($file.path)"
        if ($expected.ContainsKey($full)) { throw "Duplicate archive inventory: $full" }
        $expected.Add($full,$file)
        $parts = $full.Split('/')
        for ($i = 1; $i -lt $parts.Length; $i++) {
            $parent = $parts[0..($i-1)] -join '/'
            if (-not $expectedDirectories.Contains($parent)) { throw "Archive inventory is missing directory: $parent" }
        }
    }
    $seen = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    $zip = [IO.Compression.ZipFile]::OpenRead($ArchivePath)
    try {
        foreach ($entry in $zip.Entries) {
            # Never endorse an archive member marked as a symbolic link or
            # Windows reparse point, even if its raw bytes happen to match.
            $external = $entry.ExternalAttributes
            if ((($external -shr 16) -band 0xF000) -eq 0xA000 -or
                ($external -band [int][IO.FileAttributes]::ReparsePoint)) {
                throw "ZIP member declares a symbolic link or reparse point: $($entry.FullName)"
            }
            $full = $entry.FullName
            $isDirectory = $full.EndsWith('/')
            if ($isDirectory) { $full = $full.TrimEnd('/') }
            Assert-HenkaDeliveryRelativePath $full
            if (-not $seen.Add($full)) { throw "Duplicate ZIP entry: $full" }
            if ($isDirectory) {
                if ($entry.Length -ne 0 -or -not $expectedDirectories.Remove($full)) { throw "Unexpected ZIP directory: $full" }
                continue
            }
            if (-not $expected.ContainsKey($full)) { throw "Unexpected ZIP file: $full" }
            $file = $expected[$full]
            if ($full -cne "$PackageName/$($file.path)" -or $entry.Length -ne [long]$file.size_bytes) {
                throw "ZIP name or length mismatch: $full"
            }
            $stream = $entry.Open()
            $hasher = [Security.Cryptography.SHA256]::Create()
            try {
                $hash = -join ($hasher.ComputeHash($stream) | ForEach-Object { $_.ToString('x2') })
            }
            finally { $hasher.Dispose(); $stream.Dispose() }
            if ($hash -cne [string]$file.sha256) { throw "ZIP member hash mismatch: $full" }
            [void]$expected.Remove($full)
        }
        if ($expected.Count -ne 0 -or $expectedDirectories.Count -ne 0) { throw 'ZIP inventory is incomplete.' }
        if ($PackageName -eq 'HenkaDedicatedServer' -and -not $seen.Contains("$PackageName/save")) {
            throw 'Dedicated archive lost its empty save root.'
        }
    }
    finally { $zip.Dispose() }
}

function New-HenkaDeliveryPackageArchive {
    param(
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $true)][ValidateSet('HenkaSandbox3D','HenkaDedicatedServer')][string]$PackageName,
        [Parameter(Mandatory = $true)][string]$OutputDirectory,
        [Parameter(Mandatory = $true)][string]$Commit,
        [Parameter(Mandatory = $true)][string]$SourceIdentity
    )
    $inventory = Get-HenkaDeliveryPackageInventory $PackageRoot
    $files = @($inventory.Files)
    $directories = @($inventory.Directories)
    $exeHash = Assert-HenkaDeliveryPackageMarker -PackageRoot $PackageRoot -PackageName $PackageName -Commit $Commit -SourceIdentity $SourceIdentity
    if ((Split-Path -Leaf $PackageRoot) -cne $PackageName) { throw 'Unexpected package root name.' }
    $archiveName = "$PackageName-win-x64.zip"
    $archive = Join-Path $OutputDirectory $archiveName
    if (Test-Path -LiteralPath $archive) { throw 'Refusing to replace a delivery archive.' }
    # Explicit ZIP entry names avoid differing separator conventions between
    # .NET Framework and modern .NET; preserve every directory, even empty.
    $stream = [IO.File]::Open($archive,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try {
        $zip = [IO.Compression.ZipArchive]::new($stream,[IO.Compression.ZipArchiveMode]::Create,$true)
        try {
            [void]$zip.CreateEntry("$PackageName/")
            foreach ($directory in $directories) { [void]$zip.CreateEntry("$PackageName/$directory/") }
            foreach ($file in $files) {
                $path = Join-Path $PackageRoot $file.path
                $item = Get-Item -LiteralPath $path -Force
                if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                    throw "Package file changed type: $($file.path)"
                }
                $entry = $zip.CreateEntry("$PackageName/$($file.path)",[IO.Compression.CompressionLevel]::Optimal)
                $inputStream = [IO.File]::OpenRead($path)
                try {
                    $outputStream = $entry.Open()
                    try { $inputStream.CopyTo($outputStream) } finally { $outputStream.Dispose() }
                } finally { $inputStream.Dispose() }
            }
        } finally { $zip.Dispose() }
    } finally { $stream.Dispose() }
    Assert-HenkaDeliveryZip -ArchivePath $archive -PackageName $PackageName -Files $files -Directories $directories
    $after = Get-HenkaDeliveryPackageInventory $PackageRoot
    if ((ConvertTo-Json -InputObject $inventory -Compress -Depth 4) -cne
        (ConvertTo-Json -InputObject $after -Compress -Depth 4)) {
        throw 'Native package changed while being archived.'
    }
    return [pscustomobject]@{
        package=$PackageName; file=$archiveName; size_bytes=[long](Get-Item -LiteralPath $archive).Length
        sha256=(Get-HenkaDeliveryHash $archive); executable_sha256=$exeHash; files=$files; directories=$directories
    }
}

function Assert-HenkaDeliveryCandidate {
    param(
        [Parameter(Mandatory = $true)][string]$Directory,
        [Parameter(Mandatory = $true)][string]$Commit,
        [Parameter(Mandatory = $true)][string]$Tree,
        [Parameter(Mandatory = $true)][string]$SourceIdentity,
        [Parameter(Mandatory = $true)][string]$RunId,
        [Parameter(Mandatory = $true)][string]$RunAttempt
    )
    $root = Get-Item -LiteralPath $Directory -Force
    if (-not $root.PSIsContainer -or ($root.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unsafe delivery candidate directory.' }
    $names = @('candidate.json','SHA256SUMS','HenkaSandbox3D-win-x64.zip','HenkaDedicatedServer-win-x64.zip')
    $items = @(Get-ChildItem -LiteralPath $Directory -Force)
    if ($items.Count -ne $names.Count) { throw 'Unexpected delivery candidate inventory.' }
    foreach ($item in $items) {
        if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $item.Name -cnotin $names) {
            throw "Unexpected candidate item: $($item.Name)"
        }
    }
    $manifestPath = Join-Path $Directory 'candidate.json'
    $m = [IO.File]::ReadAllText($manifestPath) | ConvertFrom-Json
    if ($m.schema_version -ne 1 -or $m.scope -cne 'windows-x64-release-candidate' -or
        $m.source_commit -cne $Commit -or $m.source_tree -cne $Tree -or $m.source_identity -cne $SourceIdentity -or
        $m.run_id -cne $RunId -or $m.run_attempt -cne $RunAttempt -or @($m.packages).Count -ne 2) {
        throw 'Delivery candidate identity mismatch.'
    }
    $seen = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::Ordinal)
    $sums = New-Object 'System.Collections.Generic.List[string]'
    foreach ($package in @($m.packages)) {
        if ($package.package -cnotin @('HenkaSandbox3D','HenkaDedicatedServer') -or
            -not $seen.Add([string]$package.package) -or $package.file -cne "$($package.package)-win-x64.zip") {
            throw 'Delivery package inventory mismatch.'
        }
        $archive = Join-Path $Directory $package.file
        $hash = Get-HenkaDeliveryHash $archive
        if ($hash -cne $package.sha256 -or (Get-Item -LiteralPath $archive).Length -ne [long]$package.size_bytes) {
            throw "Delivery archive hash or length mismatch: $($package.file)"
        }
        $exe = if ($package.package -eq 'HenkaSandbox3D') { 'HenkaSandbox3D.exe' } else { 'henka_dedicated_server.exe' }
        $exeEntry = @($package.files | Where-Object { $_.path -ceq $exe })
        if ($exeEntry.Count -ne 1 -or $exeEntry[0].sha256 -cne $package.executable_sha256) {
            throw 'Delivery executable identity is absent from the inventory.'
        }
        Assert-HenkaDeliveryZip -ArchivePath $archive -PackageName $package.package -Files @($package.files) -Directories @($package.directories)
        $marker = Get-HenkaDeliveryZipText -ArchivePath $archive -EntryName "$($package.package)/PACKAGE_INFO.txt"
        $migration = ''
        if ($package.package -eq 'HenkaSandbox3D') {
            $migration = Get-HenkaDeliveryZipText -ArchivePath $archive -EntryName "$($package.package)/.henka-user-data-migration.json"
        } elseif (@($package.files | Where-Object { $_.path -ieq '.henka-user-data-migration.json' }).Count) {
            throw 'Dedicated-server delivery contains a migration receipt.'
        }
        Assert-HenkaDeliveryMarkerText -Marker $marker -MigrationText $migration -PackageName $package.package -Commit $Commit -SourceIdentity $SourceIdentity -ExecutableHash $package.executable_sha256
        $sums.Add("$hash *$($package.file)")
    }
    $sums.Add("$(Get-HenkaDeliveryHash $manifestPath) *candidate.json")
    $actual = @([IO.File]::ReadAllLines((Join-Path $Directory 'SHA256SUMS')))
    if (($actual -join [char]10) -cne (@($sums) -join [char]10)) { throw 'Delivery checksum index mismatch.' }
    return $m
}
