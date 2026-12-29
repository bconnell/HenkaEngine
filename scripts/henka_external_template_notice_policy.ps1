function Assert-HenkaExternalTemplateNotices {
    param([string]$RuntimeRoot,[string]$EngineLicense,[string]$DevelopmentMarkerSource)
    $notice = Join-Path $RuntimeRoot 'third_party/henka-engine/LICENSE'
    $marker = Join-Path $RuntimeRoot 'DEVELOPMENT-ONLY.txt'
    foreach ($pair in @(
        @{Source=$EngineLicense;Output=$notice;Label='engine MIT notice'},
        @{Source=$DevelopmentMarkerSource;Output=$marker;Label='development boundary marker'}
    )) {
        if (-not (Test-Path -LiteralPath $pair.Output -PathType Leaf)) {
            throw "Missing external consumer $($pair.Label)."
        }
        if ((Get-Item -LiteralPath $pair.Output -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Unsafe external consumer $($pair.Label)."
        }
        if ((Get-FileHash -LiteralPath $pair.Output -Algorithm SHA256).Hash -ne
            (Get-FileHash -LiteralPath $pair.Source -Algorithm SHA256).Hash) {
            throw "Changed external consumer $($pair.Label)."
        }
    }
}

function Test-HenkaExternalTemplateNoticeControls {
    param([string]$FixtureParent,[string]$EngineLicense,[string]$DevelopmentMarkerSource)
    $root = Join-Path $FixtureParent ("notice-controls-" + [Guid]::NewGuid().ToString('N'))
    if (Test-Path -LiteralPath $root) { throw 'Notice fixture already exists' }
    $null = [IO.Directory]::CreateDirectory((Join-Path $root 'third_party/henka-engine'))
    try {
        $notice = Join-Path $root 'third_party/henka-engine/LICENSE'
        $marker = Join-Path $root 'DEVELOPMENT-ONLY.txt'
        Copy-Item -LiteralPath $EngineLicense -Destination $notice
        Copy-Item -LiteralPath $DevelopmentMarkerSource -Destination $marker
        $arguments = @{RuntimeRoot=$root;EngineLicense=$EngineLicense;DevelopmentMarkerSource=$DevelopmentMarkerSource}
        Assert-HenkaExternalTemplateNotices @arguments
        [IO.File]::WriteAllText($marker,'changed fixture marker')
        $rejected = $false
        try { Assert-HenkaExternalTemplateNotices @arguments }
        catch { $rejected = $_.Exception.Message -match 'Changed external consumer development boundary marker' }
        if (-not $rejected) { throw 'Altered development boundary marker accepted' }
        Remove-Item -LiteralPath $marker
        $rejected = $false
        try { Assert-HenkaExternalTemplateNotices @arguments }
        catch { $rejected = $_.Exception.Message -match 'Missing external consumer development boundary marker' }
        if (-not $rejected) { throw 'Missing development boundary marker accepted' }
        Copy-Item -LiteralPath $DevelopmentMarkerSource -Destination $marker
        [IO.File]::WriteAllText($notice,'changed fixture license')
        $rejected = $false
        try { Assert-HenkaExternalTemplateNotices @arguments }
        catch { $rejected = $_.Exception.Message -match 'Changed external consumer engine MIT notice' }
        if (-not $rejected) { throw 'Altered engine notice accepted' }
        Write-Host '[pass] External development notice positive, missing and altered controls'
    } finally {
        # The only cleanup target is the newly created GUID fixture.
        Remove-Item -LiteralPath $root -Recurse -Force
    }
}
