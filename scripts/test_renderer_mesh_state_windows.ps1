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
        "(?s)(?:static\s+)?[^\r\n;]*\b$([regex]::Escape($FunctionName))\s*\([^;]*\)\s*\{")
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

function Test-MeshStateContract {
    param([string]$Source)

    # Both allocation entry points must traverse the same state-preserving
    # implementation. Inspect its body rather than the thin public wrapper.
    $body = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_renderer_create_mesh_with_usage'
    if ($null -eq $body) {
        return @('mesh creation function')
    }

    $missing = [System.Collections.Generic.List[string]]::new()
    foreach ($pattern in @(
        'previous_array_buffer',
        'previous_vertex_array',
        'GL_ARRAY_BUFFER_BINDING',
        'GL_VERTEX_ARRAY_BINDING',
        'g_gl\.BindVertexArray\(mesh_data->vao\)',
        'g_gl\.BindBuffer\(GL_ARRAY_BUFFER, mesh_data->vertex_buffer\)',
        'g_gl\.BindVertexArray\(\(GLuint\)previous_vertex_array\)',
        'g_gl\.BindBuffer\(GL_ARRAY_BUFFER, \(GLuint\)previous_array_buffer\)'
    )) {
        if ($body -notmatch $pattern) {
            $missing.Add($pattern)
        }
    }

    $captureArray = $body.IndexOf('GL_ARRAY_BUFFER_BINDING')
    $captureVertex = $body.IndexOf('GL_VERTEX_ARRAY_BINDING')
    $bindVertex = $body.IndexOf('g_gl.BindVertexArray(mesh_data->vao)')
    $bindArray = $body.IndexOf('g_gl.BindBuffer(GL_ARRAY_BUFFER, mesh_data->vertex_buffer)')
    $restoreVertex = $body.IndexOf('g_gl.BindVertexArray((GLuint)previous_vertex_array)')
    $restoreArray = $body.IndexOf('g_gl.BindBuffer(GL_ARRAY_BUFFER, (GLuint)previous_array_buffer)')
    if ($captureArray -lt 0 -or
        $captureVertex -lt 0 -or
        $bindVertex -le [Math]::Max($captureArray, $captureVertex) -or
        $bindArray -le $bindVertex -or
        $restoreVertex -le $bindArray -or
        $restoreArray -le $restoreVertex) {
        $missing.Add('capture, bind, and restore order')
    }

    $staticBody = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_renderer_create_mesh_from_data'
    $streamBody = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_renderer_create_stream_mesh'
    if ($null -eq $staticBody -or $staticBody -notmatch 'return\s+henka_opengl_renderer_create_mesh_with_usage\s*\([^;]*GL_STATIC_DRAW\s*,\s*out_mesh\s*\)') {
        $missing.Add('static creation delegates to shared allocator with static usage')
    }
    if ($null -eq $streamBody -or $streamBody -notmatch 'result\s*=\s*henka_opengl_renderer_create_mesh_with_usage\s*\([^;]*GL_DYNAMIC_DRAW\s*,\s*&mesh\s*\)') {
        $missing.Add('stream creation delegates to shared allocator with dynamic usage')
    }
    if ($body -notmatch 'g_gl\.BufferData\(GL_ARRAY_BUFFER,[^;]*,\s*usage\)' -or
        $body -notmatch 'g_gl\.BufferData\(GL_ELEMENT_ARRAY_BUFFER,[^;]*,\s*usage\)') {
        $missing.Add('shared allocator honors usage for both buffers')
    }

    $update = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_renderer_update_stream_mesh'
    if ($null -eq $update) {
        $missing.Add('stream update function')
    } else {
        $updateSteps = @(
            'glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&previous_vao)',
            'glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&previous_array)',
            'g_gl.BindVertexArray(data->vao)',
            'g_gl.BindBuffer(GL_ARRAY_BUFFER,data->vertex_buffer)',
            'g_gl.BufferSubData(GL_ARRAY_BUFFER',
            'g_gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER,data->index_buffer)',
            'g_gl.BufferSubData(GL_ELEMENT_ARRAY_BUFFER',
            'g_gl.BindVertexArray((GLuint)previous_vao)',
            'g_gl.BindBuffer(GL_ARRAY_BUFFER,(GLuint)previous_array)'
        )
        $last = -1
        foreach ($step in $updateSteps) {
            $position = $update.IndexOf($step)
            if ($position -le $last) {
                $missing.Add("stream update state order: $step")
            }
            $last = [Math]::Max($last, $position)
        }
    }

    return $missing
}

$rendererPath = Join-Path $RepositoryRoot 'engine/src/renderer/renderer_opengl.c'
$renderer = Get-Content -LiteralPath $rendererPath -Raw
$missing = Test-MeshStateContract -Source $renderer
if ($missing.Count -gt 0) {
    throw "Renderer mesh state contract failed: $($missing -join ', ')"
}

# Mutate only the function that owns the behavior. The same contract must
# catch missing restoration, bypassed wrappers, and stream state leakage.
foreach ($control in @(
    @{ Function = 'henka_opengl_renderer_create_mesh_with_usage'; Omit = 'g_gl.BindVertexArray((GLuint)previous_vertex_array);' },
    @{ Function = 'henka_opengl_renderer_create_mesh_with_usage'; Omit = 'g_gl.BindBuffer(GL_ARRAY_BUFFER, (GLuint)previous_array_buffer);' },
    @{ Function = 'henka_opengl_renderer_create_mesh_from_data'; Omit = 'GL_STATIC_DRAW' },
    @{ Function = 'henka_opengl_renderer_create_stream_mesh'; Omit = 'GL_DYNAMIC_DRAW' },
    @{ Function = 'henka_opengl_renderer_update_stream_mesh'; Omit = 'g_gl.BindVertexArray((GLuint)previous_vao);' },
    @{ Function = 'henka_opengl_renderer_update_stream_mesh'; Omit = 'g_gl.BindBuffer(GL_ARRAY_BUFFER,(GLuint)previous_array);' }
)) {
    $original = Get-FunctionBody -Source $renderer -FunctionName $control.Function
    if ($null -eq $original -or -not $original.Contains($control.Omit)) {
        throw "Renderer mesh state negative control source missing: $($control.Function)"
    }
    $mutated = $original.Replace($control.Omit, '/* deliberate negative-control omission */')
    $negative = $renderer.Replace($original, $mutated)
    if ($negative -eq $renderer) {
        throw "Renderer mesh state negative control did not alter $($control.Function)."
    }
    $negativeMissing = Test-MeshStateContract -Source $negative
    if ($negativeMissing.Count -eq 0) {
        throw "Renderer mesh state negative control unexpectedly passed: $($control.Omit)"
    }
}

Write-Output 'Renderer mesh state contract passed.'
Write-Output 'Renderer mesh state negative controls passed (6).'
