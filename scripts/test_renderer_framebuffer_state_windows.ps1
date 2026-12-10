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

function Test-RendererFramebufferStateContract {
    param([string]$Source)

    $build = Get-FunctionBody -Source $Source -FunctionName 'henka_opengl_build_ibl_resources'
    if ($null -eq $build) {
        return @('IBL resource build function')
    }

    $missing = [System.Collections.Generic.List[string]]::new()
    foreach ($capture in @(
        'glGetIntegerv\(GL_DRAW_FRAMEBUFFER_BINDING, &previous_draw_framebuffer\);',
        'glGetIntegerv\(GL_READ_FRAMEBUFFER_BINDING, &previous_read_framebuffer\);',
        'glGetIntegerv\(GL_CURRENT_PROGRAM, &previous_program\);',
        'glGetIntegerv\(GL_VERTEX_ARRAY_BINDING, &previous_vertex_array\);')) {
        if ($build -notmatch $capture) {
            $missing.Add("framebuffer state capture: $capture")
        }
    }
    # Draw/read-buffer selections belong to their framebuffer objects. Restoring
    # the caller's separate draw/read framebuffer bindings restores those owners.
    if ([regex]::Matches($build, 'g_gl\.BindFramebuffer\(GL_DRAW_FRAMEBUFFER,\s*\(GLuint\)previous_draw_framebuffer\);').Count -lt 2) {
        $missing.Add('draw-framebuffer restoration on both success and failure')
    }
    if ([regex]::Matches($build, 'g_gl\.BindFramebuffer\(GL_READ_FRAMEBUFFER,\s*\(GLuint\)previous_read_framebuffer\);').Count -lt 2) {
        $missing.Add('read-framebuffer restoration on both success and failure')
    }
    if ([regex]::Matches($build, 'g_gl\.UseProgram\(\(GLuint\)previous_program\);').Count -lt 2) {
        $missing.Add('program restoration on both success and failure')
    }
    if ([regex]::Matches($build, 'g_gl\.BindVertexArray\(\(GLuint\)previous_vertex_array\);').Count -lt 2) {
        $missing.Add('vertex-array restoration on both success and failure')
    }

    # Draw/read selections belong to the original framebuffer.
    if ($build -match 'glDrawBuffer\(\(GLenum\)previous_draw_buffer\)' -or
        $build -match 'glReadBuffer\(\(GLenum\)previous_read_buffer\)') {
        $missing.Add('unsafe single-buffer restoration after FBO rebind')
    }
    return $missing
}

$rendererPath = Join-Path $RepositoryRoot 'engine/src/renderer/renderer_opengl.c'
$renderer = Get-Content -LiteralPath $rendererPath -Raw
$missing = Test-RendererFramebufferStateContract -Source $renderer
if ($missing.Count -gt 0) {
    throw "Renderer framebuffer-state contract failed: $($missing -join ', ')"
}

$negativeCases = @(
    @{ Name = 'draw binding capture'; Needle = 'glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previous_draw_framebuffer);' },
    @{ Name = 'read binding capture'; Needle = 'glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous_read_framebuffer);' },
    @{ Name = 'draw binding restoration'; Needle = 'g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)previous_draw_framebuffer);' },
    @{ Name = 'read binding restoration'; Needle = 'g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)previous_read_framebuffer);' }
)
foreach ($negativeCase in $negativeCases) {
    if ($renderer.IndexOf($negativeCase.Needle, [StringComparison]::Ordinal) -lt 0) {
        throw "Could not construct framebuffer-state negative control for $($negativeCase.Name)."
    }
    $negative = $renderer.Replace($negativeCase.Needle, '/* deliberate negative-control omission */')
    $negativeMissing = Test-RendererFramebufferStateContract -Source $negative
    if ($negativeMissing.Count -eq 0) {
        throw "Framebuffer-state negative control unexpectedly passed: $($negativeCase.Name)."
    }
}

$unsafeCases = @(
    @{ Needle = 'g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)previous_draw_framebuffer);'; Bad = 'glDrawBuffer((GLenum)previous_draw_buffer);' },
    @{ Needle = 'g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)previous_read_framebuffer);'; Bad = 'glReadBuffer((GLenum)previous_read_buffer);' }
)
foreach ($case in $unsafeCases) {
    $unsafe = $renderer.Replace($case.Needle, ($case.Needle + ' ' + $case.Bad))
    if ($unsafe -ceq $renderer) { throw 'Could not construct unsafe framebuffer negative control.' }
    if ('unsafe single-buffer restoration after FBO rebind' -notin @(Test-RendererFramebufferStateContract -Source $unsafe)) {
        throw 'Unsafe framebuffer restoration negative control unexpectedly passed.'
    }
}

Write-Output 'Renderer framebuffer-state contract passed.'
Write-Output 'Renderer framebuffer-state negative controls passed.'
