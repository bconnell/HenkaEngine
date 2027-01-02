$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
$renderer = Get-Content (Join-Path $repoRoot 'engine/src/renderer/renderer_opengl.c') -Raw
$presentation = Get-Content (Join-Path $repoRoot 'engine/src/renderer/renderer_presentation_shader.h') -Raw
$shader = Get-Content (Join-Path $repoRoot 'assets/shaders/basic_lit.frag') -Raw
$sandbox = Get-Content (Join-Path $repoRoot 'examples/sandbox3d/main.c') -Raw
$missing = @()

if ($renderer -notmatch 'hdr_roughness_texture') {
    $missing += 'HDR roughness attachment ownership'
}
if ($renderer -notmatch 'GLuint roughness_texture = 0U') {
    $missing += 'transactional roughness texture allocation'
}
if ($renderer -notmatch 'GL_COLOR_ATTACHMENT3') {
    $missing += 'HDR roughness color attachment'
}
if ($renderer -notmatch 'DrawBuffers\(4') {
    $missing += 'HDR four-target draw-buffer declaration'
}
if ($renderer -notmatch '#include "renderer_presentation_shader\.h"' -or
    $renderer -notmatch 'henka_compile_program_from_source_parts\(henka_presentation_tone_vertex,\s*henka_presentation_tone_fragment') {
    $missing += 'production renderer consumes verified presentation shader source'
}
if ($renderer -notmatch 'roughnessTexture') {
    $missing += 'tone roughness sampler'
}
if ($presentation -notmatch 'materialRoughnessAt') {
    $missing += 'per-pixel roughness sampling'
}
if ($presentation -notmatch 'schlickFresnel' -or
    $presentation -notmatch 'fresnelConfidence' -or
    $presentation -notmatch 'screenReflectionSurface' -or
    $presentation -notmatch 'candidateLengthSquared' -or
    $presentation -notmatch 'inversesqrt\(candidateLengthSquared\)' -or
    $presentation -notmatch 'dot\(normal,-position\)' -or
    $presentation -notmatch 'reflect\(normalize\(position\),normal\)' -or
    $presentation -notmatch 'roughnessConfidence=\(1\.0-materialRoughness\)\*\(1\.0-materialRoughness\)' -or
    $presentation -notmatch 'materialRoughness>0\.55' -or
    $presentation -notmatch 'filteredScreenReflection') {
    $missing += 'validated Fresnel-weighted screen-space reflection surface and roughness safeguards'
}
if ($presentation -notmatch 'previousValid=depthDelta<0\.0;') {
    $missing += 'SSR refinement bracket limited to samples in front of the depth surface'
}
if ($renderer -notmatch 'hdr_roughness_texture != 0U') {
    $missing += 'fail-closed SSR roughness readiness gate'
}
if ($renderer -notmatch 'hdr_framebuffer_complete = false') {
    $missing += 'fail-closed HDR target teardown state'
}
if ($shader -notmatch 'layout\(location\s*=\s*3\)\s*out\s+vec4\s+outRoughness') {
    $missing += 'material roughness output target'
}
if ($shader -notmatch 'outRoughness\s*=\s*vec4\(clamp\(surfaceRoughness,\s*0\.045,\s*1\.0\),\s*0\.0,\s*0\.0,\s*0\.0\)') {
    $missing += 'authored roughness output'
}
if ($sandbox -notmatch 'screen_space_reflections_active') {
    $missing += 'runtime reflection readiness evidence'
}

if ($missing.Count -gt 0) {
    throw "SSR roughness-buffer contract is incomplete: $($missing -join ', ')"
}

Write-Output 'SSR roughness-buffer source contract test passed.'
