# CI-only software renderer ownership. Neither receipt authorizes shipment.
function Get-HenkaCiSoftwareOpenGLSource {
    param([string]$SourceDirectory,[string]$ReceiptHash)
    $receiptPath = Join-Path $SourceDirectory '.henka-ci-opengl-source.json'
    Assert-HenkaCiOwnedPath -Path $receiptPath
    if ($ReceiptHash -notmatch '^[0-9a-fA-F]{64}$' -or
        (Get-FileHash -LiteralPath $receiptPath -Algorithm SHA256).Hash -ne $ReceiptHash) {
        throw 'Missing or changed authorized CI OpenGL source receipt'
    }
    $receipt = Get-Content -LiteralPath $receiptPath -Raw | ConvertFrom-Json
    $pin = 'c6e90c3117233b66f7816df05026a5fb0f88eaf7829bd07a1724b981487ec0bb'
    if ($receipt.schema_version -ne 1 -or $receipt.archive_sha256 -ne $pin) { throw 'CI OpenGL archive pin changed' }
    Assert-HenkaCiOwnedPath -Path $receipt.archive_path
    if ((Get-FileHash -LiteralPath $receipt.archive_path -Algorithm SHA256).Hash -ne $pin) {
        throw 'CI OpenGL pinned archive changed'
    }
    $rows = @($receipt.files)
    Assert-HenkaCiOpenGLFiles -Directory $SourceDirectory -Rows $rows -ExactSet
    return $rows
}

function Assert-HenkaCiOwnedPath {
    param([string]$Path)
    $full = [IO.Path]::GetFullPath($Path)
    $cursor = [IO.Path]::GetPathRoot($full)
    foreach ($part in $full.Substring($cursor.Length).Split([char[]]@('/','\'),[StringSplitOptions]::RemoveEmptyEntries)) {
        $cursor = Join-Path $cursor $part
        $item = Get-Item -LiteralPath $cursor -Force
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Unsafe CI OpenGL path: $Path" }
    }
}

function Assert-HenkaCiOpenGLFiles {
    param([string]$Directory,[object[]]$Rows,[switch]$ExactSet)
    $seen = @{}
    foreach ($row in $Rows) {
        if ($row.name -notmatch '^[A-Za-z0-9_.-]+[.]dll$' -or
            $row.sha256 -notmatch '^[0-9a-fA-F]{64}$' -or $seen.ContainsKey($row.name)) {
            throw 'Invalid CI OpenGL ownership row'
        }
        $seen[$row.name] = $true
        $path = Join-Path $Directory $row.name
        Assert-HenkaCiOwnedPath -Path $path
        if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $row.sha256) {
            throw "Changed CI OpenGL DLL: $($row.name)"
        }
    }
    if (-not $seen.ContainsKey('opengl32.dll') -or -not $seen.ContainsKey('libgallium_wgl.dll')) {
        throw 'Incomplete CI OpenGL ownership receipt'
    }
    if ($ExactSet) {
        foreach ($file in @(Get-ChildItem -LiteralPath $Directory -Filter '*.dll' -File -Force)) {
            if (-not $seen.ContainsKey($file.Name)) { throw "Unexpected CI OpenGL source DLL: $($file.Name)" }
        }
    }
}

function Get-HenkaCiOpenGLTargetReceipt {
    param([string]$TargetDirectory,[string]$SourceReceiptHash,[object[]]$Rows)
    $path = Join-Path $TargetDirectory '.henka-ci-opengl-target.json'
    Assert-HenkaCiOwnedPath -Path $path
    $receipt = Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
    if ($receipt.schema_version -ne 1 -or $receipt.source_receipt_sha256 -ne $SourceReceiptHash) {
        throw 'CI OpenGL target ownership receipt mismatch'
    }
    if (@($receipt.files).Count -ne $Rows.Count) { throw 'CI OpenGL target ownership count mismatch' }
    for ($i=0; $i -lt $Rows.Count; $i++) {
        if ($receipt.files[$i].name -cne $Rows[$i].name -or $receipt.files[$i].sha256 -cne $Rows[$i].sha256) {
            throw 'CI OpenGL target ownership bytes mismatch'
        }
    }
    Assert-HenkaCiOpenGLFiles -Directory $TargetDirectory -Rows $Rows
    return @($Rows | ForEach-Object { $_.name })
}

function Install-HenkaOwnedCiOpenGL {
    param([string]$SourceDirectory,[string]$TargetDirectory,[string]$SourceReceiptHash)
    $rows = @(Get-HenkaCiSoftwareOpenGLSource -SourceDirectory $SourceDirectory -ReceiptHash $SourceReceiptHash)
    $targetReceipt = Join-Path $TargetDirectory '.henka-ci-opengl-target.json'
    if (Test-Path -LiteralPath $targetReceipt) {
        $null = Get-HenkaCiOpenGLTargetReceipt -TargetDirectory $TargetDirectory -SourceReceiptHash $SourceReceiptHash -Rows $rows
        return
    }
    # Preflight every collision before copying any file. Never claim existing
    # unowned files, even if their bytes happen to match the authorized source.
    foreach ($row in $rows) {
        if (Test-Path -LiteralPath (Join-Path $TargetDirectory $row.name)) {
            throw "Existing unowned CI OpenGL destination: $($row.name)"
        }
    }
    foreach ($row in $rows) {
        [IO.File]::Copy((Join-Path $SourceDirectory $row.name),(Join-Path $TargetDirectory $row.name),$false)
    }
    Assert-HenkaCiOpenGLFiles -Directory $TargetDirectory -Rows $rows
    $receipt = @{schema_version=1;source_receipt_sha256=$SourceReceiptHash;files=$rows}
    # Atomic exclusive ownership marker. An interrupted unmarked installation
    # must fail closed rather than have its DLLs silently claimed next run.
    $json = $receipt | ConvertTo-Json -Depth 4
    $stream = [IO.File]::Open($targetReceipt,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try {
        $bytes = [Text.UTF8Encoding]::new($false).GetBytes($json)
        $stream.Write($bytes,0,$bytes.Length)
    } finally { $stream.Dispose() }
}

function Get-HenkaOwnedCiOpenGLNames {
    param([string]$TargetDirectory)
    if ([string]::IsNullOrWhiteSpace($env:HENKA_CI_SOFTWARE_OPENGL_ROOT) -or
        [string]::IsNullOrWhiteSpace($env:HENKA_CI_SOFTWARE_OPENGL_RECEIPT_SHA256)) {
        throw 'An undeclared runtime DLL has no explicitly authorized CI OpenGL source'
    }
    $rows = @(Get-HenkaCiSoftwareOpenGLSource -SourceDirectory $env:HENKA_CI_SOFTWARE_OPENGL_ROOT -ReceiptHash $env:HENKA_CI_SOFTWARE_OPENGL_RECEIPT_SHA256)
    return @(Get-HenkaCiOpenGLTargetReceipt -TargetDirectory $TargetDirectory -SourceReceiptHash $env:HENKA_CI_SOFTWARE_OPENGL_RECEIPT_SHA256 -Rows $rows)
}
