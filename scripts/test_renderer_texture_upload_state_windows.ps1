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

function Test-TextureUploadFunction {
    param(
        [string]$Name,
        [string]$Body
    )

    $missing = [System.Collections.Generic.List[string]]::new()
    if ($null -eq $Body) {
        $missing.Add("$Name function")
        return $missing
    }

    foreach ($pattern in @(
        'previous_active_texture',
        'previous_texture_binding',
        'previous_unpack_alignment',
        'previous_unpack_buffer',
        'previous_unpack_fields',
        'henka_opengl_capture_tight_unpack\(previous_unpack_fields\)',
        'GL_ACTIVE_TEXTURE',
        'g_gl\.ActiveTexture\(GL_TEXTURE0\)',
        'GL_TEXTURE_BINDING_2D',
        'GL_UNPACK_ALIGNMENT',
        'GL_PIXEL_UNPACK_BUFFER_BINDING',
        'g_gl\.BindBuffer\(GL_PIXEL_UNPACK_BUFFER, 0U\)',
        'glPixelStorei\(GL_UNPACK_ALIGNMENT, 1\)',
        'restore_result\s*=\s*henka_opengl_restore_texture_binding\('
    )) {
        if ($Body -notmatch $pattern) {
            $missing.Add("${Name}: $pattern")
        }
    }

    $captureMatch = [regex]::Match(
        $Body,
        'glGetIntegerv\s*\(\s*GL_UNPACK_ALIGNMENT\s*,')
    $captureIndex = $captureMatch.Index
    $unpackBufferCaptureMatch = [regex]::Match(
        $Body,
        'glGetIntegerv\s*\(\s*GL_PIXEL_UNPACK_BUFFER_BINDING\s*,')
    $unpackBufferCaptureIndex = $unpackBufferCaptureMatch.Index
    $unbindMatch = [regex]::Match(
        $Body,
        'g_gl\.BindBuffer\(GL_PIXEL_UNPACK_BUFFER, 0U\)')
    $unbindIndex = $unbindMatch.Index
    $uploadIndex = $Body.IndexOf('glPixelStorei(GL_UNPACK_ALIGNMENT, 1)')
    $restoreMatch = [regex]::Match(
        $Body,
        'restore_result\s*=\s*henka_opengl_restore_texture_binding\s*\(')
    $restoreIndex = $restoreMatch.Index
    if ($captureIndex -lt 0 -or
        $unpackBufferCaptureIndex -lt 0 -or
        $unbindIndex -le $unpackBufferCaptureIndex -or
        $uploadIndex -le $unbindIndex -or
        $restoreIndex -le $uploadIndex) {
        $missing.Add("${Name}: capture, upload, and restore order")
    }

    # Every success and early-error restoration must use the complete state.
    $calls = [regex]::Matches($Body, 'henka_opengl_restore_texture_binding\s*\([^;]*?\)')
    foreach ($call in $calls) {
        if ($call.Value -notmatch '^henka_opengl_restore_texture_binding\s*\(\s*previous_active_texture\s*,\s*previous_texture_binding\s*,\s*previous_unpack_alignment\s*,\s*previous_unpack_buffer\s*,\s*previous_unpack_fields\s*\)$') {
            $missing.Add("${Name}: complete binding/alignment/unpack-buffer/row-state restoration arguments")
        }
    }
    $tight = $Body.IndexOf('henka_opengl_capture_tight_unpack(previous_unpack_fields)')
    if ($tight -le $unpackBufferCaptureIndex -or $tight -ge $restoreIndex) {
        $missing.Add("${Name}: extended unpack capture before restore")
    }

    return $missing
}

function Test-RendererTextureUploadStateContract {
    param([string]$Source)

    $missing = [System.Collections.Generic.List[string]]::new()
    $pixelUpload = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_create_texture_from_pixels'
    $ktxUpload = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_renderer_create_texture_from_ktx2_memory_with_mip_limit'

    foreach ($entry in @(
        @{ Name = 'decoded pixel upload'; Body = $pixelUpload },
        @{ Name = 'KTX2 upload'; Body = $ktxUpload }
    )) {
        foreach ($failure in (Test-TextureUploadFunction -Name $entry.Name -Body $entry.Body)) {
            $missing.Add($failure)
        }
    }

    # The shared helper is authoritative for all five extended GL fields.
    $capture = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_capture_tight_unpack'
    $restore = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_restore_texture_binding'
    $fields = [regex]::Match($Source, 'henka_texture_unpack_fields\[\]\s*=\s*\{([^}]+)\}')
    if (-not $fields.Success -or
        (($fields.Groups[1].Value -replace '\s','') -cne 'GL_UNPACK_ROW_LENGTH,GL_UNPACK_SKIP_ROWS,GL_UNPACK_SKIP_PIXELS,GL_UNPACK_SWAP_BYTES,GL_UNPACK_LSB_FIRST') -or
        $capture -notmatch 'glGetIntegerv\(henka_texture_unpack_fields\[i\],\s*&previous\[i\]\)' -or
        $capture -notmatch 'glPixelStorei\(henka_texture_unpack_fields\[i\],\s*0\)' -or
        $restore -notmatch 'glPixelStorei\(henka_texture_unpack_fields\[i\],\s*previous_unpack_fields\[i\]\)') {
        $missing.Add('shared extended unpack capture and restoration')
    }
    $stream = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_renderer_update_rgba8_back_buffer'
    if ($stream -notmatch 'henka_opengl_capture_tight_unpack\(unpack\)' -or
        $stream -notmatch 'henka_opengl_restore_texture_binding\(active,binding,alignment,buffer,unpack\)' -or
        $stream.IndexOf('henka_opengl_capture_tight_unpack(unpack)') -ge $stream.IndexOf('glTexSubImage2D(') -or
        $stream.IndexOf('glTexSubImage2D(') -ge $stream.IndexOf('henka_opengl_restore_texture_binding(')) {
        $missing.Add('stream extended unpack capture, upload and restoration')
    }

    return $missing
}

$rendererPath = Join-Path $RepositoryRoot 'engine/src/renderer/renderer_opengl.c'
$renderer = Get-Content -LiteralPath $rendererPath -Raw
$missing = Test-RendererTextureUploadStateContract -Source $renderer
if ($missing.Count -gt 0) {
    throw "Renderer texture-upload state contract failed: $($missing -join ', ')"
}

$negative = $renderer.Replace(
    '    restore_result = henka_opengl_restore_texture_binding(',
    '    /* deliberate negative-control omission */')
if ($negative -eq $renderer) {
    throw 'Renderer texture-upload state negative control did not alter the source.'
}
$negativeMissing = Test-RendererTextureUploadStateContract -Source $negative
if ($negativeMissing.Count -eq 0) {
    throw 'Renderer texture-upload state negative control unexpectedly passed.'
}

foreach ($mutation in @(
    @{ Old = 'previous_unpack_buffer,previous_unpack_fields);'; New = 'previous_unpack_buffer);' },
    @{ Old = 'glPixelStorei(henka_texture_unpack_fields[i],previous_unpack_fields[i]);'; New = 'glPixelStorei(henka_texture_unpack_fields[i],0);' },
    @{ Old = 'henka_opengl_capture_tight_unpack(previous_unpack_fields);'; New = '/* omitted capture */' },
    @{ Old = 'henka_opengl_restore_texture_binding(active,binding,alignment,buffer,unpack)'; New = 'henka_opengl_restore_texture_binding(active,binding,alignment,buffer,NULL)' }
)) {
    $mutated = $renderer.Replace($mutation.Old, $mutation.New)
    if ($mutated -ceq $renderer -or (Test-RendererTextureUploadStateContract -Source $mutated).Count -eq 0) {
        throw "Extended unpack negative control failed: $($mutation.Old)"
    }
}

Write-Output 'Renderer texture-upload state contract passed.'
Write-Output 'Renderer texture-upload state negative control passed.'
