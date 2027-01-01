param(
    [string]$RepositoryRoot = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = 'Stop'

function Get-FunctionBody {
    param(
        [string]$Source,
        [string]$FunctionName
    )

    $signature = [regex]::Match(
        $Source,
        "(?ms)^\s*(?:static\s+)?[\w\s*]+\b$([regex]::Escape($FunctionName))\s*\([^;]*\)\s*\{")
    if (-not $signature.Success) {
        return $null
    }

    $openBrace = $Source.IndexOf('{', $signature.Index)
    $depth = 0
    for ($index = $openBrace; $index -lt $Source.Length; ++$index) {
        if ($Source[$index] -eq '{') {
            ++$depth
        } elseif ($Source[$index] -eq '}') {
            --$depth
            if ($depth -eq 0) {
                return $Source.Substring($signature.Index, $index - $signature.Index + 1)
            }
        }
    }

    return $null
}

function Test-RendererMaterialPreviewContract {
    param(
        [string]$PolicySource,
        [string]$DrawSource
    )

    $missing = [System.Collections.Generic.List[string]]::new()
    $policy = Get-FunctionBody -Source $PolicySource -FunctionName 'henka_viewport_render_policy_resolve'
    $draw = Get-FunctionBody -Source $DrawSource -FunctionName 'henka_opengl_renderer_draw_scene'
    if ($null -eq $policy) {
        $missing.Add('viewport render policy function')
    }
    if ($null -eq $draw) {
        $missing.Add('OpenGL scene draw function')
    }
    if ($missing.Count -gt 0) {
        return $missing
    }

    $previewCase = [regex]::Match(
        $policy,
        '(?s)case\s+HENKA_VIEWPORT_SHADING_MATERIAL_PREVIEW\s*:\s*(?<body>.*?)case\s+HENKA_VIEWPORT_SHADING_RENDERED\s*:').Groups['body'].Value
    $renderedCase = [regex]::Match(
        $policy,
        '(?s)case\s+HENKA_VIEWPORT_SHADING_RENDERED\s*:\s*(?<body>.*?)case\s+HENKA_VIEWPORT_SHADING_COUNT\s*:').Groups['body'].Value
    if ([string]::IsNullOrWhiteSpace($previewCase)) {
        $missing.Add('Material Preview policy case')
    } elseif ($previewCase -notmatch 'policy\.use_scene_environment\s*=\s*false\s*;') {
        $missing.Add('Material Preview disables scene environment')
    }
    if ([string]::IsNullOrWhiteSpace($renderedCase)) {
        $missing.Add('Rendered policy case')
    } elseif ($renderedCase -notmatch 'policy\.use_scene_environment\s*=\s*true\s*;') {
        $missing.Add('Rendered enables scene environment')
    }

    foreach ($pattern in @(
        # Both the capacity preflight and the actual local-light collection
        # must be gated. Extended lights cannot leak into Material Preview.
        # Both light collections count enabled profiles inside the same
        # scene-lighting guard, before capacity and buffer admission.
        ('if\s*\(\s*policy\.use_scene_lighting\s*\)\s*\{\s*' +
         'for\s*\(\s*size_t\s+i\s*=\s*0\s*;\s*i\s*<\s*HENKA_SCENE_MAX_LOCAL_LIGHTS\s*;\s*\+\+i\s*\)\s*' +
         'if\s*\(\s*scene->local_light_active\[i\]\s*&&\s*scene->local_lights\[i\]\.enabled\s*\)\s*\{\s*' +
         '\+\+enabled_lights\s*;\s*if\s*\(\s*scene->local_lights\[i\]\.upper_cutoff\.enabled\s*\)\s*\+\+profile_count\s*;\s*\}\s*' +
         'for\s*\(\s*size_t\s+i\s*=\s*0\s*;\s*i\s*<\s*scene->extended_lights\.count\s*;\s*\+\+i\s*\)\s*' +
         'if\s*\(\s*scene->extended_lights\.entries\[i\]\.light\.enabled\s*\)\s*\{\s*' +
         '\+\+enabled_lights\s*;\s*if\s*\(\s*scene->extended_lights\.entries\[i\]\.light\.upper_cutoff\.enabled\s*\)\s*\+\+profile_count\s*;\s*\}\s*' +
         'extended_count\s*=\s*enabled_lights[^;]+;\s*' +
         'if\s*\(\s*extended_count\s*>\s*state->extended_light_capacity\s*\|\|\s*profile_count\s*>\s*state->spot_cutoff_capacity\s*\|\|\s*' +
         '\(\s*extended_count\s*&&\s*!state->extended_light_buffer\s*\)\s*\|\|\s*\(\s*profile_count\s*&&\s*!state->spot_cutoff_buffer\s*\)\s*\|\|'),
        'if\s*\(\s*policy\.use_scene_lighting\s*\)\s*\{\s*for\s*\(\s*size_t\s+i\s*=\s*0\s*;\s*i\s*<\s*HENKA_SCENE_MAX_LOCAL_LIGHTS\s*\+\s*scene->extended_lights\.count\s*;\s*\+\+i\s*\)\s*\{\s*const\s+henka_scene_light_desc\s*\*\s*light\s*=\s*NULL\s*;',
        'use_reflection_probe\s*=\s*policy\.use_scene_environment\s*&&',
        'if\s*\(\s*policy\.use_scene_environment\s*\)\s*\{\s*(?:/\*[\s\S]*?\*/\s*)?if\s*\(\s*henka_opengl_capture_next_reflection_probe\s*\(\s*renderer\s*,\s*scene\s*\)\s*&&\s*state->temporal_history_valid\s*\)\s*\{\s*henka_opengl_invalidate_temporal_history\s*\(\s*state\s*,\s*"reflection probe published"\s*\)\s*;',
        '"useEnvironment"\s*,\s*policy\.use_scene_environment\s*&&',
        '"useEnvironmentTexture"\s*,\s*policy\.use_scene_environment\s*&&',
        '"useIBL"\s*,\s*policy\.use_scene_environment\s*&&'
    )) {
        if ($draw -notmatch $pattern) {
            $missing.Add("scene-preview consumer: $pattern")
        }
    }

    return $missing
}

$policyPath = Join-Path $RepositoryRoot 'engine/src/renderer/renderer.c'
$drawPath = Join-Path $RepositoryRoot 'engine/src/renderer/renderer_opengl.c'
$policySource = Get-Content -LiteralPath $policyPath -Raw
$drawSource = Get-Content -LiteralPath $drawPath -Raw
$missing = Test-RendererMaterialPreviewContract -PolicySource $policySource -DrawSource $drawSource
if ($missing.Count -gt 0) {
    throw "Renderer Material Preview contract failed: $($missing -join ', ')"
}

$negativeDraw = $drawSource.Replace(
    'policy.use_scene_environment &&',
    '/* deliberate negative-control omission */')
$negativeMissing = Test-RendererMaterialPreviewContract -PolicySource $policySource -DrawSource $negativeDraw
if ($negativeMissing.Count -eq 0) {
    throw 'Renderer Material Preview negative control unexpectedly passed.'
}

# Remove one guard at a time, not both; each path must independently fail.
$guards = [regex]::Matches($drawSource, 'if\s*\(\s*policy\.use_scene_lighting\s*\)\s*\{\s*for\s*\(\s*size_t\s+i\s*=\s*0\s*;\s*i\s*<\s*HENKA_SCENE_MAX_LOCAL_LIGHTS\b')
if ($guards.Count -ne 2) { throw 'Expected distinct preflight and collection guards.' }
foreach ($guard in $guards) {
    $edited = $drawSource.Remove($guard.Index, $guard.Length).Insert(
        $guard.Index, $guard.Value.Replace('policy.use_scene_lighting', 'true'))
    $negativeMissing = Test-RendererMaterialPreviewContract -PolicySource $policySource -DrawSource $edited
    if ($negativeMissing.Count -eq 0) { throw 'An unguarded scene-light path unexpectedly passed.' }
}

# Each source collection must count only enabled cutoff profiles. Removing
# either predicate or either profile resource admission check must fail
# independently; the ordinary light guards alone are insufficient.
foreach ($omission in @(
    @('scene->local_lights[i].upper_cutoff.enabled', 'true'),
    @('scene->extended_lights.entries[i].light.upper_cutoff.enabled', 'true'),
    @('profile_count>state->spot_cutoff_capacity', 'false'),
    @('profile_count&&!state->spot_cutoff_buffer', 'false')
)) {
    $edited = $drawSource.Replace($omission[0], $omission[1])
    if ($edited -eq $drawSource) { throw 'Cutoff negative control could not remove its guard.' }
    $negativeMissing = Test-RendererMaterialPreviewContract -PolicySource $policySource -DrawSource $edited
    if ($negativeMissing.Count -eq 0) { throw 'An unguarded scene-light cutoff path unexpectedly passed.' }
}

# Probe publication is still exclusively a Rendered scene-environment path.
# Success and valid-history guards are separate: do not invalidate if capture
# is skipped, fails, or an authoritative scene reset already invalidated history.
$probeBranch = [regex]::Match($drawSource,
    'if\s*\(\s*policy\.use_scene_environment\s*\)\s*\{\s*(?:/\*[\s\S]*?\*/\s*)?if\s*\(\s*henka_opengl_capture_next_reflection_probe\s*\(\s*renderer\s*,\s*scene\s*\)\s*&&\s*state->temporal_history_valid\s*\)')
if (-not $probeBranch.Success) { throw 'Expected a guarded probe-publication branch.' }
foreach ($omission in @(
    @('policy.use_scene_environment', 'true'),
    @('henka_opengl_capture_next_reflection_probe(renderer, scene)', 'true'),
    @('state->temporal_history_valid', 'true')
)) {
    $changed = $probeBranch.Value.Replace($omission[0], $omission[1])
    if ($changed -eq $probeBranch.Value) { throw 'Probe negative control could not remove its guard.' }
    $edited = $drawSource.Remove($probeBranch.Index, $probeBranch.Length).Insert(
        $probeBranch.Index, $changed)
    $negativeMissing = Test-RendererMaterialPreviewContract -PolicySource $policySource -DrawSource $edited
    if ($negativeMissing.Count -eq 0) { throw 'An unguarded probe-publication path unexpectedly passed.' }
}

Write-Output 'Renderer Material Preview contract passed.'
Write-Output 'Renderer Material Preview negative control passed.'
