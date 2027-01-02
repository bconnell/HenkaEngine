param(
    [string]$RepositoryRoot = (Split-Path -Parent $PSScriptRoot)
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Test-EnvironmentTransmissionFresnel {
    param([string]$Source)

    return [regex]::IsMatch(
        $Source,
        '(?s)\(useDynamicIBL\s*\?\s*textureLod\(iblPrefilterMap,\s*transmissionDirection,\s*0\.0\)\.rgb\s*\*\s*max\(environmentIntensity,\s*0\.0\)\s*:\s*sampleEnvironment\(transmissionDirection\)\)\s*\*\s*albedo\s*\*\s*dielectricTransmission\s*\*\s*volumeTransmittance\s*\*\s*\(1\.0\s*-\s*environmentFresnel\)')
}

function Test-DielectricTransmissionPartition {
    param([string]$Source)

    return [regex]::IsMatch($Source, '(?s)surfaceMetallic\s*=\s*saturate\(surfaceMetallic\s*\*\s*materialData\.b\);.*?float\s+dielectricTransmission\s*=\s*surfaceTransmission\s*\*\s*\(1\.0\s*-\s*surfaceMetallic\)\s*;') -and
        [regex]::Matches($Source, 'albedo\s*\*\s*volumeTransmittance\s*\*\s*dielectricTransmission').Count -eq 2 -and
        [regex]::IsMatch($Source, 'max\(dielectricTransmission\s*\*\s*0\.65,') -and
        -not [regex]::IsMatch($Source, 'albedo\s*\*\s*volumeTransmittance\s*\*\s*surfaceTransmission')
}

function Test-EnvironmentSpecularFresnel {
    param([string]$Source)

    return [regex]::IsMatch($Source, 'vec3 environmentSpecularFresnel\s*=\s*useIblBrdfLut\s*\?\s*f0\s*:\s*environmentFresnel\s*;') -and
        [regex]::IsMatch($Source, 'vec2 brdf\s*=\s*useIblBrdfLut\s*\?\s*texture\(iblBrdfLut,\s*vec2\(nDotV,\s*1\.0\s*-\s*surfaceRoughness\)\)\.rg\s*:\s*vec2\(1\.0,\s*0\.0\)') -and
        [regex]::IsMatch($Source, 'environmentSpecular\s*\*\s*\(environmentSpecularFresnel\s*\*\s*brdf\.x\s*\+\s*brdf\.y\)')
}

$shaderPath = Join-Path $RepositoryRoot 'assets/shaders/basic_lit.frag'
$shader = Get-Content -LiteralPath $shaderPath -Raw
$missing = @()

# Direct-light Fresnel is evaluated from the directional-light half vector.
# The split-sum LUT already integrates the view-dependent Schlick term. Its
# coefficient is material F0. Analytical/live fallback and transmission keep
# view-dependent Fresnel; no term inherits the directional-light half vector.
$environmentBlockMatch = [regex]::Match(
    $shader,
    '(?s)if \(useEnvironment\)\s*\{.*?\n\s*\}\s*\n\s*for \(int lightIndex')
if (-not $environmentBlockMatch.Success) {
    throw 'IBL environment block could not be located for the Fresnel contract.'
}
$environmentBlock = $environmentBlockMatch.Value

if ($environmentBlock -notmatch 'vec3 environmentFresnel\s*=\s*(?:fresnelSchlick\(nDotV,\s*f0\)|viewFresnel)') {
    $missing += 'view-dependent environment Fresnel factor'
}
if (-not (Test-EnvironmentSpecularFresnel -Source $environmentBlock)) {
    $missing += 'material F0 coefficient for integrated split-sum IBL; view Fresnel for fallback'
}
if (-not (Test-EnvironmentTransmissionFresnel -Source $environmentBlock)) {
    $missing += 'environment Fresnel used by IBL transmission response'
}
if ($environmentBlock -match 'environmentSpecular\s*\*\s*\((?<![A-Za-z])fresnel\s*\*\s*brdf\.x') {
    $missing += 'direct-light Fresnel reused by IBL specular response'
}

if (-not (Test-DielectricTransmissionPartition -Source $shader)) {
    $missing += 'metallic material transmission partition and reactive mask'
}

if ($shader -notmatch 'vec3 viewFresnel\s*=\s*fresnelSchlick\(nDotV,\s*f0\)') {
    $missing += 'view-dependent fallback Fresnel factor'
}
if ($shader -notmatch 'safeAmbient\s*\*\s*\(\(1\.0\s*-\s*surfaceTransmission\).*?viewFresnel\s*\*\s*0\.5') {
    $missing += 'view-dependent Fresnel used by ambient fallback'
}
if ($shader -match 'safeAmbient\s*\*\s*\(\(1\.0\s*-\s*surfaceTransmission\).*?(?<![A-Za-z])fresnel\s*\*\s*0\.5') {
    $missing += 'direct-light Fresnel reused by ambient fallback'
}

if ($shader -notmatch 'diagnosticEnvironment\s*\*\s*\(f0\s*\*\s*diagnosticBrdf\.x\s*\+\s*diagnosticBrdf\.y\)') {
    $missing += 'specular diagnostic must use the integrated F0 coefficient'
}
if ($missing.Count -gt 0) {
    throw "IBL environment Fresnel contract failed: $($missing -join ', ')"
}

$negativeEnvironmentBlock = [regex]::Replace(
    $environmentBlock,
    '\(1\.0\s*-\s*environmentFresnel\)',
    '(1.0)')
if ($negativeEnvironmentBlock -ceq $environmentBlock) {
    throw 'Could not construct the missing-transmission-Fresnel negative control.'
}
if (Test-EnvironmentTransmissionFresnel -Source $negativeEnvironmentBlock) {
    throw 'IBL transmission Fresnel negative control unexpectedly passed.'
}

$doubleWeightedSpecular = $environmentBlock.Replace('useIblBrdfLut ? f0 : environmentFresnel', 'environmentFresnel')
if ($doubleWeightedSpecular -ceq $environmentBlock -or (Test-EnvironmentSpecularFresnel -Source $doubleWeightedSpecular)) {
    throw 'Double-weighted static Fresnel negative control unexpectedly passed.'
}
$missingFallback = $environmentBlock.Replace('useIblBrdfLut ? f0 : environmentFresnel', 'f0')
if ($missingFallback -ceq $environmentBlock -or (Test-EnvironmentSpecularFresnel -Source $missingFallback)) {
    throw 'Lost analytical/live Fresnel negative control unexpectedly passed.'
}

$mismatchedLookup = $environmentBlock.Replace('vec2 brdf = useIblBrdfLut ?', 'vec2 brdf = useIBL ?')
if ($mismatchedLookup -ceq $environmentBlock -or (Test-EnvironmentSpecularFresnel -Source $mismatchedLookup)) {
    throw 'Static-only LUT lookup negative control unexpectedly passed.'
}
$unpartitionedMetal = $shader.Replace('surfaceTransmission * (1.0 - surfaceMetallic)', 'surfaceTransmission')
if ($unpartitionedMetal -ceq $shader -or (Test-DielectricTransmissionPartition -Source $unpartitionedMetal)) {
    throw 'Metallic transmission partition negative control unexpectedly passed.'
}

Write-Output 'IBL environment Fresnel contract passed.'
Write-Output 'Shared LUT lookup negative control passed.'
Write-Output 'IBL double-weighted Fresnel and missing-fallback negative controls passed.'
Write-Output 'IBL transmission Fresnel negative control passed.'
