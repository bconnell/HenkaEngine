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

function Get-BracedBlock {
    param(
        [string]$Source,
        [int]$StartIndex
    )

    if ($StartIndex -lt 0) {
        return $null
    }
    $openBrace = $Source.IndexOf('{', $StartIndex)
    if ($openBrace -lt 0) {
        return $null
    }

    $depth = 0
    for ($index = $openBrace; $index -lt $Source.Length; ++$index) {
        if ($Source[$index] -eq '{') {
            ++$depth
        } elseif ($Source[$index] -eq '}') {
            --$depth
            if ($depth -eq 0) {
                return $Source.Substring($StartIndex, $index - $StartIndex + 1)
            }
        }
    }

    return $null
}

function Test-AllocationFailureState {
    param(
        [string]$Name,
        [string]$Body,
        [string]$AllocationMarker,
        [string[]]$Patterns
    )

    $missing = [System.Collections.Generic.List[string]]::new()
    if ($null -eq $Body) {
        $missing.Add("$Name function")
        return $missing
    }

    $markerIndex = $Body.IndexOf($AllocationMarker)
    $block = Get-BracedBlock -Source $Body -StartIndex $markerIndex
    if ($null -eq $block) {
        $missing.Add("$Name allocation-failure branch")
        return $missing
    }

    foreach ($pattern in $Patterns) {
        if ($block -notmatch $pattern) {
            $missing.Add("$Name allocation-failure branch: $pattern")
        }
    }
    return $missing
}

function Test-RendererTargetFailureStateContract {
    param([string]$Source)

    $missing = [System.Collections.Generic.List[string]]::new()
    $common = @(
        'g_gl\.BindFramebuffer\(GL_FRAMEBUFFER, \(GLuint\)previous_framebuffer\);',
        'g_gl\.ActiveTexture\(\(GLenum\)previous_active_texture\);',
        'glBindTexture\(GL_TEXTURE_2D, \(GLuint\)previous_texture\);'
    )
    $drawRead = @(
        'glDrawBuffer\(\(GLenum\)previous_draw_buffer\);',
        'glReadBuffer\(\(GLenum\)previous_read_buffer\);'
    )

    foreach ($entry in @(
        @{ Name = 'HDR target'; Function = 'henka_opengl_create_hdr_target'; Marker = 'if (framebuffer == 0U || color_texture == 0U'; Patterns = $common + @('g_gl\.DeleteFramebuffers\(1, &framebuffer\);') },
        @{ Name = 'bloom target'; Function = 'henka_opengl_create_bloom_target'; Marker = 'if (framebuffer == 0U || blur_framebuffer == 0U'; Patterns = $common + @('g_gl\.DeleteFramebuffers\(1, &framebuffer\);') },
        @{ Name = 'shared directional/weather depth raster'; Function = 'henka_opengl_allocate_depth_raster'; Marker = 'if (framebuffer == 0U || depth_texture == 0U'; Patterns = $common + $drawRead },
        @{ Name = 'local shadow target'; Function = 'henka_opengl_create_local_shadow_target'; Marker = 'if (framebuffer == 0U || depth_texture == 0U'; Patterns = $common + $drawRead },
        @{ Name = 'cascade shadow target'; Function = 'henka_opengl_create_cascade_shadow_target'; Marker = 'if (framebuffer == 0U || depth_texture == 0U'; Patterns = $common + $drawRead },
        @{ Name = 'point shadow target'; Function = 'henka_opengl_create_point_shadow_target'; Marker = 'if (framebuffer == 0U || depth_texture == 0U'; Patterns = @(
            'g_gl\.BindFramebuffer\(GL_FRAMEBUFFER, \(GLuint\)previous_framebuffer\);',
            'henka_opengl_restore_texture_binding_state\(&texture_state\);',
            'glDrawBuffer\(\(GLenum\)previous_draw_buffer\);',
            'glReadBuffer\(\(GLenum\)previous_read_buffer\);'
        ) }
    )) {
        $body = Get-FunctionBody -Source $Source -FunctionName $entry.Function
        foreach ($failure in (Test-AllocationFailureState -Name $entry.Name -Body $body -AllocationMarker $entry.Marker -Patterns $entry.Patterns)) {
            $missing.Add($failure)
        }
    }

    # The directional and shelter callers now share the allocator. Both
    # must reject failure before retiring the prior ready allocation.
    $directional = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_create_shadow_target'
    $shelter = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_prepare_weather_shelter'
    if ($directional -notmatch 'result\s*=\s*henka_opengl_allocate_depth_raster\(resolution,resolution,\s*&framebuffer,&depth_texture,state->shadow_failure_reason,sizeof\(state->shadow_failure_reason\)\);\s*if\s*\(result\s*!=\s*HENKA_SUCCESS\)\s*return\s+result\s*;\s*henka_opengl_delete_shadow_target\(state\);') {
        $missing.Add('directional target must retain old allocation on shared depth failure')
    }
    if ($shelter -notmatch 'result\s*=\s*henka_opengl_allocate_depth_raster\(candidate.width,candidate.height,\s*&candidate.framebuffer,&candidate.texture,reason,sizeof\(reason\)\);\s*if\s*\(result\s*!=\s*HENKA_SUCCESS\)\s*\{\s*HENKA_LOG_ERROR\([^;]+;\s*break\s*;\s*\}\s*henka_opengl_delete_weather_target\(state,target\);\s*\*target\s*=\s*candidate\s*;') {
        $missing.Add('weather target must retain old allocation on shared depth failure')
    }
    $sharedDepth = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_allocate_depth_raster'
    foreach ($marker in @('if (texture_storage_result != HENKA_SUCCESS)', 'if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)')) {
        foreach ($failure in (Test-AllocationFailureState -Name "shared depth raster $marker" -Body $sharedDepth -AllocationMarker $marker -Patterns ($common + $drawRead + @('glDeleteTextures\(1, &depth_texture\);','g_gl\.DeleteFramebuffers\(1, &framebuffer\);','return\s+\w+\s*;')))) {
            $missing.Add($failure)
        }
    }

    $bloomBody = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_create_bloom_target'
    $bloomMarkerIndex = $bloomBody.IndexOf('if (framebuffer == 0U || blur_framebuffer == 0U')
    $bloomAllocationFailure = Get-BracedBlock -Source $bloomBody -StartIndex $bloomMarkerIndex
    if ($null -ne $bloomAllocationFailure -and
        $bloomAllocationFailure -match 'state->bloom_ready\s*=\s*false\s*;') {
        $missing.Add('bloom allocation-failure branch must retain the prior ready target')
    }

    $bloomInvalidIndex = $bloomBody.IndexOf('if (state != NULL)')
    $bloomInvalidBranch = Get-BracedBlock -Source $bloomBody -StartIndex $bloomInvalidIndex
    if ($null -ne $bloomInvalidBranch -and
        $bloomInvalidBranch -match 'state->bloom_ready\s*=\s*false\s*;') {
        $missing.Add('bloom invalid-input branch must retain the prior ready target')
    }

    foreach ($pattern in @(
        'while\s*\(glGetError\(\)\s*!=\s*GL_NO_ERROR\)\s*\{\}',
        'color_texture_error\s*=\s*glGetError\(\);',
        'blur_texture_error\s*=\s*glGetError\(\);',
        'texture_error\s*=\s*color_texture_error\s*!=\s*GL_NO_ERROR\s*\?\s*color_texture_error\s*:\s*blur_texture_error\s*;',
        'if\s*\(texture_error\s*!=\s*GL_NO_ERROR\)\s*goto\s+bloom_target_failure\s*;'
    )) {
        if ($bloomBody -notmatch $pattern) {
            $missing.Add("bloom texture allocation error contract: $pattern")
        }
    }

    foreach ($entry in @(
        @{ Name = 'HDR target'; Function = 'henka_opengl_create_hdr_target'; Operation = 'HDR target texture storage'; Count = 5 },
        @{ Name = 'shared directional/weather depth raster'; Function = 'henka_opengl_allocate_depth_raster'; Operation = 'depth raster texture storage'; Count = 1 },
        @{ Name = 'local shadow target'; Function = 'henka_opengl_create_local_shadow_target'; Operation = 'local shadow texture storage'; Count = 1 },
        @{ Name = 'cascade shadow target'; Function = 'henka_opengl_create_cascade_shadow_target'; Operation = 'cascade shadow texture storage'; Count = 1 },
        @{ Name = 'point shadow target'; Function = 'henka_opengl_create_point_shadow_target'; Operation = 'point shadow texture storage'; Count = 1 }
    )) {
        $body = Get-FunctionBody -Source $Source -FunctionName $entry.Function
        if ($null -eq $body) {
            $missing.Add("$($entry.Name) function")
            continue
        }

        $escapedOperation = [regex]::Escape($entry.Operation)
        $discardPattern = 'henka_opengl_discard_prior_texture_errors\(\s*"' + $escapedOperation + '"\s*\);'
        if ($body -notmatch $discardPattern) {
            $missing.Add("$($entry.Name) must discard stale texture errors before allocation")
        }
        $collectPattern = 'henka_opengl_collect_texture_errors\(\s*"' + $escapedOperation + '"\s*\)'
        $collectCount = [regex]::Matches($body, $collectPattern).Count
        if ($collectCount -ne $entry.Count) {
            $missing.Add("$($entry.Name) must collect $($entry.Count) texture-storage result(s); found $collectCount")
        }

        $failureIndex = $body.IndexOf('if (texture_storage_result != HENKA_SUCCESS)')
        $framebufferCheckIndex = $body.IndexOf('g_gl.CheckFramebufferStatus')
        if ($failureIndex -lt 0 -or $framebufferCheckIndex -lt 0 -or
            $failureIndex -gt $framebufferCheckIndex) {
            $missing.Add("$($entry.Name) must reject texture-storage failure before framebuffer validation")
        }
    }

    return $missing
}

$rendererPath = Join-Path $RepositoryRoot 'engine/src/renderer/renderer_opengl.c'
$renderer = Get-Content -LiteralPath $rendererPath -Raw
$missing = Test-RendererTargetFailureStateContract -Source $renderer
if ($missing.Count -gt 0) {
    throw "Renderer target allocation-failure state contract failed: $($missing -join ', ')"
}

$hdrBody = Get-FunctionBody -Source $renderer -FunctionName 'henka_opengl_create_hdr_target'
$hdrMarkerIndex = $hdrBody.IndexOf('if (framebuffer == 0U || color_texture == 0U')
$hdrBlock = Get-BracedBlock -Source $hdrBody -StartIndex $hdrMarkerIndex
$negativeBlock = $hdrBlock.Replace(
    '    g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);',
    '    /* deliberate negative-control omission */')
if ($negativeBlock -eq $hdrBlock) {
    throw 'Renderer target allocation-failure negative control could not remove HDR state restoration.'
}
$negativeHdrBody = $hdrBody.Replace($hdrBlock, $negativeBlock)
$negativeRenderer = $renderer.Replace($hdrBody, $negativeHdrBody)
$negativeMissing = Test-RendererTargetFailureStateContract -Source $negativeRenderer
if ($negativeMissing.Count -eq 0) {
    throw 'Renderer target allocation-failure negative control unexpectedly passed.'
}

$bloomBody = Get-FunctionBody -Source $renderer -FunctionName 'henka_opengl_create_bloom_target'
$negativeBloomBody = $bloomBody.Replace(
    '    blur_texture_error = glGetError();',
    '    /* deliberate negative-control omission */')
if ($negativeBloomBody -eq $bloomBody) {
    throw 'Renderer bloom allocation-error negative control could not remove the second error read.'
}
$negativeRenderer = $renderer.Replace($bloomBody, $negativeBloomBody)
$negativeMissing = Test-RendererTargetFailureStateContract -Source $negativeRenderer
if ($negativeMissing.Count -eq 0) {
    throw 'Renderer bloom allocation-error negative control unexpectedly passed.'
}

$shadowBody = Get-FunctionBody -Source $renderer -FunctionName 'henka_opengl_allocate_depth_raster'
$negativeShadowBody = $shadowBody.Replace(
    '    texture_storage_result = henka_opengl_collect_texture_errors("depth raster texture storage");',
    '    /* deliberate negative-control omission */')
if ($negativeShadowBody -eq $shadowBody) {
    throw 'Renderer shadow allocation-error negative control could not remove error collection.'
}
$negativeRenderer = $renderer.Replace($shadowBody, $negativeShadowBody)
$negativeMissing = Test-RendererTargetFailureStateContract -Source $negativeRenderer
if ($negativeMissing.Count -eq 0) {
    throw 'Renderer shadow allocation-error negative control unexpectedly passed.'
}

# Independently remove each caller's failure barrier. Neither may
# silently overwrite a live raster with a rejected candidate.
foreach ($case in @(
    @{ Function='henka_opengl_create_shadow_target'; Text='if (result != HENKA_SUCCESS) return result;' },
    @{ Function='henka_opengl_prepare_weather_shelter'; Text='if(result!=HENKA_SUCCESS){HENKA_LOG_ERROR("Weather shelter allocation: %s",reason);break;}' }
)) {
    $body = Get-FunctionBody -Source $renderer -FunctionName $case.Function
    $edited = $body.Replace($case.Text, '/* deliberate negative-control omission */')
    if ($edited -eq $body) { throw "Failed to mutate $($case.Function)" }
    $negativeMissing = Test-RendererTargetFailureStateContract -Source ($renderer.Replace($body,$edited))
    if ($negativeMissing.Count -eq 0) { throw "Unprotected $($case.Function) passed." }
}

Write-Output 'Renderer target allocation-failure state contract passed.'
Write-Output 'Renderer target allocation-failure state negative control passed.'
Write-Output 'Renderer bloom allocation-error negative control passed.'
Write-Output 'Renderer target texture-storage error negative control passed.'
