# Use one encoder on both Windows PowerShell and PowerShell 7. The source hash
# keys the loaded type so a long-running host cannot accidentally use an old
# compiled encoder after the cache fingerprint changes.
function Get-ShowcasePngWriterType {
    param([Parameter(Mandatory = $true)][string]$SourcePath)
    $sourceBytes = [IO.File]::ReadAllBytes($SourcePath)
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        $sourceHash = ([BitConverter]::ToString($sha.ComputeHash($sourceBytes))).Replace('-', '').ToLowerInvariant()
    }
    finally { $sha.Dispose() }
    $namespace = "Henka.Showcase.Generated.V$sourceHash"
    $typeName = "$namespace.Writer"
    $writer = $typeName -as [type]
    if ($null -eq $writer) {
        $source = [Text.Encoding]::UTF8.GetString($sourceBytes)
        $source = $source.Replace("namespace Henka.Showcase.PngSource", "namespace $namespace")
        Add-Type -TypeDefinition $source -Language CSharp
        $writer = $typeName -as [type]
    }
    if ($null -eq $writer) { throw "Portable Showcase PNG encoder did not load." }
    return [pscustomobject]@{ Type = $writer; Sha256 = $sourceHash }
}

function Write-ShowcasePngFile {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][int]$Width,
        [Parameter(Mandatory = $true)][int]$Height,
        [Parameter(Mandatory = $true)][byte[]]$Rgba,
        [Parameter(Mandatory = $true)][type]$WriterType
    )
    $fullPath = [IO.Path]::GetFullPath($Path)
    $existing = Get-Item -LiteralPath $fullPath -Force -ErrorAction SilentlyContinue
    if ($null -ne $existing -and ($existing.PSIsContainer -or
        (($existing.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0))) {
        throw "Showcase PNG destination is not an ordinary file: $fullPath"
    }
    $id = [Guid]::NewGuid().ToString('N')
    $temporaryPath = "$fullPath.$id.tmp"
    $backupPath = "$fullPath.$id.bak"
    if ($null -ne (Get-Item -LiteralPath $backupPath -Force -ErrorAction SilentlyContinue)) {
        throw "Showcase PNG backup reservation already exists: $backupPath"
    }
    $stream = $null
    $ownsTemporary = $false
    $published = $false
    try {
        $stream = [IO.File]::Open($temporaryPath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
        $ownsTemporary = $true
        $WriterType::WriteRgba32($stream, $Width, $Height, $Rgba)
        $stream.Flush()
        $stream.Dispose()
        $stream = $null
        if ([IO.File]::Exists($fullPath)) {
            [IO.File]::Replace($temporaryPath, $fullPath, $backupPath, $true)
        }
        else {
            [IO.File]::Move($temporaryPath, $fullPath)
        }
        $published = $true
    }
    catch {
        if ([IO.File]::Exists($backupPath) -and -not [IO.File]::Exists($fullPath)) {
            throw "Showcase PNG publication failed; prior image preserved at '$backupPath': $($_.Exception.Message)"
        }
        throw
    }
    finally {
        if ($null -ne $stream) { $stream.Dispose() }
        if ($ownsTemporary -and [IO.File]::Exists($temporaryPath)) { [IO.File]::Delete($temporaryPath) }
        if ([IO.File]::Exists($backupPath) -and $published) { [IO.File]::Delete($backupPath) }
    }
}
