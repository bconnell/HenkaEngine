param([Parameter(Mandatory = $true)][string]$RepositoryRoot)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $RepositoryRoot 'scripts/henka_script_common.ps1')
. (Join-Path $RepositoryRoot 'scripts/showcase_png_writer.ps1')

function Read-UInt32BE([byte[]]$Bytes, [int]$Offset) {
    return [uint32](([uint64]$Bytes[$Offset] * 16777216) +
        ([uint64]$Bytes[$Offset + 1] * 65536) +
        ([uint64]$Bytes[$Offset + 2] * 256) + $Bytes[$Offset + 3])
}

function Assert-ExactPng([string]$Path, [byte[]]$Pixels, [int]$Width, [int]$Height) {
    [byte[]]$encoded = [IO.File]::ReadAllBytes($Path)
    if ($encoded.Length -lt 45 -or [Convert]::ToBase64String($encoded[0..7]) -cne 'iVBORw0KGgo=') {
        throw 'Invalid PNG signature.'
    }
    # Validate the format boundary via an independent consumer using the
    # framework's decompressor, then compare every filter byte and RGBA byte.
    $offset = 8
    $idat = New-Object IO.MemoryStream
    $names = New-Object 'System.Collections.Generic.List[string]'
    try {
        while ($offset -lt $encoded.Length) {
            if ($offset + 12 -gt $encoded.Length) { throw 'Truncated PNG chunk.' }
            $size = [int](Read-UInt32BE $encoded $offset)
            if ($size -lt 0 -or $offset + [long]12 + $size -gt $encoded.Length) { throw 'Invalid chunk length.' }
            $name = [Text.Encoding]::ASCII.GetString($encoded, $offset + 4, 4)
            $names.Add($name)
            if ($name -ceq 'IHDR') {
                if ($size -ne 13 -or (Read-UInt32BE $encoded ($offset+8)) -ne $Width -or
                    (Read-UInt32BE $encoded ($offset+12)) -ne $Height -or
                    $encoded[$offset+16] -ne 8 -or $encoded[$offset+17] -ne 6 -or
                    $encoded[$offset+18] -ne 0 -or $encoded[$offset+19] -ne 0 -or $encoded[$offset+20] -ne 0) {
                    throw 'PNG dimensions or RGBA8 header differ.'
                }
            }
            elseif ($name -ceq 'IDAT') { $idat.Write($encoded, $offset+8, $size) }
            elseif ($name -ceq 'IEND' -and $size -ne 0) { throw 'Invalid IEND.' }
            $offset += 12 + $size
        }
        if (($names -join ',') -cne 'IHDR,IDAT,IEND') { throw 'Unexpected PNG chunk sequence.' }
        $zlib = $idat.ToArray()
        if ($zlib.Length -lt 8 -or ($zlib[0] -band 15) -ne 8 -or
            ((([int]$zlib[0] * 256) + $zlib[1]) % 31) -ne 0) { throw 'Invalid zlib wrapper.' }
        $input = New-Object IO.MemoryStream(,([byte[]]$zlib[2..($zlib.Length-5)]))
        $output = New-Object IO.MemoryStream
        try {
            $deflate = New-Object IO.Compression.DeflateStream($input, [IO.Compression.CompressionMode]::Decompress)
            try { $deflate.CopyTo($output) } finally { $deflate.Dispose() }
            $scanlines = $output.ToArray()
        } finally { $input.Dispose(); $output.Dispose() }
        if ($scanlines.Length -ne ($Height * (1 + 4*$Width))) { throw 'PNG row size mismatch.' }
        $stride = 4*$Width
        for ($y=0; $y -lt $Height; ++$y) {
            if ($scanlines[$y*($stride+1)] -ne 0) { throw 'Expected PNG filter None.' }
            for ($x=0; $x -lt $stride; ++$x) {
                if ($scanlines[$y*($stride+1)+1+$x] -ne $Pixels[$y*$stride+$x]) {
                    throw "PNG altered an RGBA channel at row $y offset $x."
                }
            }
        }
    } finally { $idat.Dispose() }

    if ([IO.Path]::DirectorySeparatorChar -eq [char]92) {
        Add-Type -AssemblyName System.Drawing
        $bitmap = [System.Drawing.Bitmap]::new($Path)
        try {
            for ($y=0; $y -lt $Height; ++$y) {
                for ($x=0; $x -lt $Width; ++$x) {
                    $pixel = $bitmap.GetPixel($x,$y)
                    $offset = ($y*$Width+$x)*4
                    # GDI+ can normalize RGB under transparent alpha. The
                    # portable decompressor above already checks those bytes;
                    # opaque generated textures must also match this decoder.
                    if ($pixel.A -ne $Pixels[$offset+3] -or
                        ($Pixels[$offset+3] -eq 255 -and
                         ($pixel.R -ne $Pixels[$offset] -or $pixel.G -ne $Pixels[$offset+1] -or
                          $pixel.B -ne $Pixels[$offset+2]))) {
                        throw 'Independent Windows decoder did not preserve exact RGBA.'
                    }
                }
            }
        } finally { $bitmap.Dispose() }
    }
}

$root = Get-HenkaLocalRoot -RepositoryRoot $RepositoryRoot
if ([IO.Path]::DirectorySeparatorChar -ne [char]92) {
    foreach ($bad in @((Join-Path (Split-Path -Parent $root) '_LOCAL/probe'),($root+[char]92+'/probe'))) {
        $rejected = $false
        try { $null = Resolve-HenkaLocalPath -RepositoryRoot $RepositoryRoot -Path $bad }
        catch { $rejected = $true }
        if (-not $rejected) { throw "Cross-root POSIX path accepted: $bad" }
    }
}

$scratch = Join-Path $root ('temporary/showcase-png-contract-' + [Guid]::NewGuid().ToString('N'))
$created = $false
try {
    $null = New-HenkaLocalDirectory -RepositoryRoot $RepositoryRoot -Path $scratch
    $created = $true
    $source = Join-Path $RepositoryRoot 'scripts/showcase_png_writer.cs'
    $writer = Get-ShowcasePngWriterType -SourcePath $source
    $same = Get-ShowcasePngWriterType -SourcePath $source
    if ($same.Type -ne $writer.Type -or $same.Sha256 -cne $writer.Sha256) { throw 'Pinned source type reuse failed.' }
    $variant = Join-Path $scratch 'variant.cs'
    [IO.File]::WriteAllText($variant, [IO.File]::ReadAllText($source) + [Environment]::NewLine + '// source identity negative control')
    $changed = Get-ShowcasePngWriterType -SourcePath $variant
    if ($changed.Type -eq $writer.Type -or $changed.Sha256 -ceq $writer.Sha256) { throw 'Changed encoder reused stale compiled type.' }

    [byte[]]$pixels = 0,17,255,255,255,2,89,3,7,8,9,0,128,64,32,255,20,40,60,80,99,100,101,102
    $path = Join-Path $scratch 'pixels.png'
    Write-ShowcasePngFile -Path $path -Width 3 -Height 2 -Rgba $pixels -WriterType $writer.Type
    Assert-ExactPng $path $pixels 3 2
    $before = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    $rejected = $false
    try { Write-ShowcasePngFile -Path $path -Width 2 -Height 2 -Rgba $pixels -WriterType $writer.Type }
    catch { $rejected = $true }
    if (-not $rejected -or (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -cne $before) {
        throw 'Invalid dimensions altered the prior image.'
    }
    if ([IO.Path]::DirectorySeparatorChar -ne [char]92) {
        $sentinel = Join-Path $scratch 'sentinel.txt'
        [IO.File]::WriteAllText($sentinel,'must remain intact')
        $link = Join-Path $scratch 'linked.png'
        $null = New-Item -ItemType SymbolicLink -Path $link -Target $sentinel
        try {
            $rejected = $false
            try { Write-ShowcasePngFile -Path $link -Width 3 -Height 2 -Rgba $pixels -WriterType $writer.Type }
            catch { $rejected = $true }
            if (-not $rejected -or [IO.File]::ReadAllText($sentinel) -cne 'must remain intact') {
                throw 'Reparse-point PNG destination was not rejected intact.'
            }
        } finally { Remove-Item -LiteralPath $link -Force }

        $generatorOutput = Join-Path $scratch 'generator-preflight'
        $null = New-HenkaLocalDirectory -RepositoryRoot $RepositoryRoot -Path $generatorOutput
        $linkedOutput = Join-Path $generatorOutput 'giraffe_base_color.png'
        $null = New-Item -ItemType SymbolicLink -Path $linkedOutput -Target $sentinel
        try {
            $rejected = $false
            try { & (Join-Path $RepositoryRoot 'scripts/generate_showcase_assets.ps1') -OutputDirectory $generatorOutput }
            catch { $rejected = $_.Exception.Message -match 'reparse point' }
            if (-not $rejected -or [IO.File]::ReadAllText($sentinel) -cne 'must remain intact' -or
                @(Get-ChildItem -LiteralPath $generatorOutput -Force).Count -ne 1) {
                throw 'Generator did not reject an existing linked output before any generation.'
            }
        } finally { Remove-Item -LiteralPath $linkedOutput -Force }
    }
    $pixels[0]=91
    Write-ShowcasePngFile -Path $path -Width 3 -Height 2 -Rgba $pixels -WriterType $changed.Type
    Assert-ExactPng $path $pixels 3 2
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ceq $before) { throw 'Successful replacement did not change pixels.' }
    if (@(Get-ChildItem -LiteralPath $scratch -Force -File | Where-Object { $_.Name -match '\.(tmp|bak)$' }).Count) {
        throw 'PNG publication left temporary or backup files.'
    }
    Write-Output '[pass] Portable PNG exact RGBA, source-hash identity, failure preservation, retry and cleanup.'
}
finally {
    if ($created -and (Test-Path -LiteralPath $scratch)) {
        $null = Resolve-HenkaLocalPath -RepositoryRoot $RepositoryRoot -Path $scratch
        Remove-Item -LiteralPath $scratch -Recurse -Force
    }
}
