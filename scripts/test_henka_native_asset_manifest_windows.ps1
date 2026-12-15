Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "henka_ui_automation_helpers.ps1")

$manifest = @'
asset.version=6
asset.name=NativeFixture
asset.part_count=1
asset.provenance=HENKA_PRODUCT_NATIVE_AUTHORED
asset.revision=1
part.0.primitive=5
part.0.modifiers.version=1
part.0.modifiers.count=00000000
'@
$required = @('asset.revision=1', 'part.0.primitive=5')
Assert-HenkaNativeAssetManifestText -ManifestText $manifest -Name NativeFixture -PartCount 1 `
    -AdditionalRequiredFields $required
Assert-HenkaNativeAssetManifestText -ManifestText ($manifest -replace '\r?\n', "`r`n") -Name NativeFixture -PartCount 1 `
    -AdditionalRequiredFields $required

$invalid = @(
    ($manifest -replace 'asset.version=6', 'asset.version=5'),
    ($manifest -replace 'asset.version=6', 'asset.version=60'),
    ($manifest -replace 'asset.part_count=1', 'asset.part_count=10'),
    ($manifest -replace 'asset.name=NativeFixture', 'asset.name=NativeFixtureOther'),
    ($manifest -replace 'asset.revision=1', 'asset.revision=10'),
    ($manifest -replace 'part.0.primitive=5', 'part.0.primitive=50'),
    ($manifest -replace 'part.0.modifiers.version=1', 'part.0.modifiers.version=2'),
    ($manifest -replace 'part.0.modifiers.count=00000000', 'part.0.modifiers.count=nope'),
    ($manifest -replace '(?m)^part\.0\.modifiers\.count=.*$', ''),
    ($manifest + "`nasset.version=5"),
    ($manifest + "`nmalformed")
)
foreach ($candidate in $invalid) {
    $rejected = $false
    try {
        Assert-HenkaNativeAssetManifestText -ManifestText $candidate -Name NativeFixture -PartCount 1 `
            -AdditionalRequiredFields $required
    }
    catch {
        $rejected = $true
    }
    if (-not $rejected) { throw "The native asset manifest acceptance contract admitted an invalid new save." }
}
Write-Output "[pass] Native asset manifest acceptance requires exact v6 fields and per-part recipe metadata; obsolete, ambiguous and malformed saves are rejected."
