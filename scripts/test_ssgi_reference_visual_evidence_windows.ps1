Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")
$repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$fixtureRoot = $null
$rendererSource = Get-Content (Join-Path $repoRoot 'engine/src/renderer/renderer_opengl.c') -Raw
$presentationSource = Get-Content (Join-Path $repoRoot 'engine/src/renderer/renderer_presentation_shader.h') -Raw
if ($rendererSource -notmatch '#include "renderer_presentation_shader\.h"' -or
    $rendererSource -notmatch 'henka_compile_program_from_source_parts\(henka_presentation_tone_vertex,\s*henka_presentation_tone_fragment' -or
    $presentationSource -notmatch 'ssgiSourceFacing' -or
    $presentationSource -notmatch 'ssgiSourceFacing\(sampleUv') {
    throw "SSGI source-facing visibility guard is missing from the renderer gather."
}
$fixtureRoot = New-HenkaTemporaryDirectory -RepositoryRoot $repoRoot -Purpose "ssgi-visual-validator"
Add-Type -AssemblyName System.Drawing

try {
    $bitmap = [System.Drawing.Bitmap]::new(640, 360)
    try {
        for ($y = 0; $y -lt $bitmap.Height; ++$y) {
            for ($x = 0; $x -lt $bitmap.Width; ++$x) {
                $wave = [int](22.0 * [Math]::Sin($x * 0.035) + 14.0 * [Math]::Cos($y * 0.045))
                $red = [Math]::Max(0, [Math]::Min(255, 64 + $wave + [int]($x / 18)))
                $green = [Math]::Max(0, [Math]::Min(255, 76 + $wave + [int]($y / 24)))
                $blue = [Math]::Max(0, [Math]::Min(255, 58 + $wave))
                $bitmap.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($red, $green, $blue))
            }
        }
        $bitmap.Save((Join-Path $fixtureRoot "ssgi-reference-close-rendered.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    }
    finally { $bitmap.Dispose() }

    $metadata = "CAPTURE_READY_SSGI_REFERENCE mode=rendered view=close reference_layout=close_grid reference_texture_edge=32 reference_exposure_stops=0.0000 reference_ssgi_active=1 reference_probe_diffuse_active=1 viewport=0,0,640,360 aspect=1.777778 camera_position=0.0000,0.0000,5.0000 yaw=-1.570796 pitch=0.000000 roll=0.000000 fov=1.047198 reference_bounds=0.0000,1.9000,-3.5000,2.8500,1.8500,1.2500 reference_midpoint=320.00,180.00 reference_count=9 settled_frames=3 draw_expected=1"
    # Keep the temporary fixture aligned with the runtime record without touching repository documentation.
    $metadata = $metadata -replace 'reference_probe_diffuse_active=1 ', 'reference_probe_diffuse_active=1 reference_probe_prefilter_active=1 reference_probe_blend_active=1 reference_probe_enabled_count=2 reference_probe_captured_count=2 reference_probe_capture_generation=1 reference_probe_capture_failures=0 '
    @(
        "Source: henka_sandbox3d.exe",
        "Evidence profile: SSGI_REFERENCE",
        "SSGI reference: deterministic rendered capture proving the bounded screen-space indirect-diffuse path is active; same nine-subject camera and view=close",
        $metadata
    ) | Set-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt")
    "Realism reference capture: debug grid hidden." | Set-Content -LiteralPath (Join-Path $fixtureRoot "ssgi_reference.stdout.txt")
    "" | Set-Content -LiteralPath (Join-Path $fixtureRoot "ssgi_reference.stderr.txt")

    & (Join-Path $PSScriptRoot "check_ssgi_reference_visual_evidence_windows.ps1") -InputDirectory $fixtureRoot | Out-Null

    $bitmap = [System.Drawing.Bitmap]::new(640, 360)
    try {
        for ($y = 0; $y -lt $bitmap.Height; ++$y) {
            for ($x = 0; $x -lt $bitmap.Width; ++$x) {
                $bitmap.SetPixel($x, $y, [System.Drawing.Color]::FromArgb(250, 245, 240))
            }
        }
        foreach ($centerY in @(0.194, 0.5, 0.806)) {
            foreach ($centerX in @(0.3125, 0.5, 0.6875)) {
                $centerPixelX = $bitmap.Width * $centerX
                $centerPixelY = $bitmap.Height * $centerY
                for ($y = 0; $y -lt $bitmap.Height; ++$y) {
                    for ($x = 0; $x -lt $bitmap.Width; ++$x) {
                        $dx = $x - $centerPixelX
                        $dy = $y - $centerPixelY
                        $distance = [Math]::Sqrt(($dx * $dx) + ($dy * $dy))
                        if ($distance -le 75.0) {
                            $shade = if ($distance -le 42.0) {
                                [Math]::Max(40, [Math]::Min(210, [int](190.0 - ($distance * 2.1))))
                            }
                            else {
                                220
                            }
                            $bitmap.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($shade, [Math]::Max(0, $shade - 20), [Math]::Max(0, $shade - 35)))
                        }
                    }
                }
            }
        }
        $bitmap.Save((Join-Path $fixtureRoot "ssgi-reference-close-rendered.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    }
    finally { $bitmap.Dispose() }
    & (Join-Path $PSScriptRoot "check_ssgi_reference_visual_evidence_windows.ps1") -InputDirectory $fixtureRoot | Out-Null

    (Get-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt") -Raw) -replace 'view=close reference_layout=close_grid', 'view=wide reference_layout=wide_row' |
        Set-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt")
    $wideBitmap = [System.Drawing.Bitmap]::new(640, 360)
    try {
        for ($y = 0; $y -lt $wideBitmap.Height; ++$y) {
            for ($x = 0; $x -lt $wideBitmap.Width; ++$x) {
                $wideBitmap.SetPixel($x, $y, [System.Drawing.Color]::FromArgb(250, 245, 240))
            }
        }
        foreach ($centerX in @(0.118, 0.229, 0.338, 0.445, 0.499, 0.555, 0.663, 0.771, 0.879)) {
            $centerPixelX = $wideBitmap.Width * $centerX
            $centerPixelY = $wideBitmap.Height * 0.5
            for ($y = 0; $y -lt $wideBitmap.Height; ++$y) {
                for ($x = 0; $x -lt $wideBitmap.Width; ++$x) {
                    $dx = $x - $centerPixelX
                    $dy = $y - $centerPixelY
                    $distance = [Math]::Sqrt(($dx * $dx) + ($dy * $dy))
                    if ($distance -le 40.0) {
                        $shade = [Math]::Max(40, [Math]::Min(210, [int](190.0 - ($distance * 2.1))))
                        $wideBitmap.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($shade, [Math]::Max(0, $shade - 20), [Math]::Max(0, $shade - 35)))
                    }
                }
            }
        }
        $wideBitmap.Save((Join-Path $fixtureRoot "ssgi-reference-wide-rendered.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    }
    finally { $wideBitmap.Dispose() }
    & (Join-Path $PSScriptRoot "check_ssgi_reference_visual_evidence_windows.ps1") -InputDirectory $fixtureRoot | Out-Null

    (Get-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt") -Raw) -replace 'view=wide reference_layout=wide_row', 'view=close reference_layout=close_grid' |
        Set-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt")
    $bitmap = [System.Drawing.Bitmap]::new(640, 360)
    try {
        for ($y = 0; $y -lt $bitmap.Height; ++$y) {
            for ($x = 0; $x -lt $bitmap.Width; ++$x) {
                $wave = [int](22.0 * [Math]::Sin($x * 0.035) + 14.0 * [Math]::Cos($y * 0.045))
                $red = [Math]::Max(0, [Math]::Min(255, 64 + $wave + [int]($x / 18)))
                $green = [Math]::Max(0, [Math]::Min(255, 76 + $wave + [int]($y / 24)))
                $blue = [Math]::Max(0, [Math]::Min(255, 58 + $wave))
                $distance = [Math]::Sqrt((($x - 200.0) * ($x - 200.0)) + (($y - 69.84) * ($y - 69.84)))
                if ($distance -ge 54.0 -and $distance -le 60.0) {
                    $red = 255
                    $green = 255
                    $blue = 255
                }
                $bitmap.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($red, $green, $blue))
            }
        }
        $bitmap.Save((Join-Path $fixtureRoot "ssgi-reference-close-rendered.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    }
    finally { $bitmap.Dispose() }
    $rejected = $false
    $message = ""
    try {
        & (Join-Path $PSScriptRoot "check_ssgi_reference_visual_evidence_windows.ps1") -InputDirectory $fixtureRoot | Out-Null
    }
    catch {
        $rejected = $true
        $message = $_.Exception.Message
    }
    if (-not $rejected -or $message -notmatch "bright subject-edge halo") {
        throw "The SSGI reference validator did not reject a localized bright subject-edge halo."
    }

    (Get-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt") -Raw) -replace "reference_ssgi_active=1", "reference_ssgi_active=0" |
        Set-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt")
    $rejected = $false
    $message = ""
    try {
        & (Join-Path $PSScriptRoot "check_ssgi_reference_visual_evidence_windows.ps1") -InputDirectory $fixtureRoot | Out-Null
    }
    catch {
        $rejected = $true
        $message = $_.Exception.Message
    }
    if (-not $rejected -or $message -notmatch "exactly one rendered readiness record") {
        throw "The SSGI reference validator did not reject an inactive readiness record."
    }

    (Get-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt") -Raw) -replace "reference_ssgi_active=0", "reference_ssgi_active=1" -replace "reference_probe_capture_failures=0", "reference_probe_capture_failures=1" |
        Set-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt")
    $rejected = $false
    $message = ""
    try {
        & (Join-Path $PSScriptRoot "check_ssgi_reference_visual_evidence_windows.ps1") -InputDirectory $fixtureRoot | Out-Null
    }
    catch {
        $rejected = $true
        $message = $_.Exception.Message
    }
    if (-not $rejected -or $message -notmatch "local reflection-probe prefiltering was active") {
        throw "The SSGI reference validator did not reject probe capture failures."
    }
    (Get-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt") -Raw) -replace "reference_probe_capture_failures=1", "reference_probe_capture_failures=0" |
        Set-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt")

    $bitmap = [System.Drawing.Bitmap]::new(640, 360)
    try {
        for ($y = 0; $y -lt $bitmap.Height; ++$y) {
            for ($x = 0; $x -lt $bitmap.Width; ++$x) {
                $wave = [int](22.0 * [Math]::Sin($x * 0.035) + 14.0 * [Math]::Cos($y * 0.045))
                $red = [Math]::Max(0, [Math]::Min(255, 64 + $wave + [int]($x / 18)))
                $green = [Math]::Max(0, [Math]::Min(255, 76 + $wave + [int]($y / 24)))
                $blue = [Math]::Max(0, [Math]::Min(255, 58 + $wave))
                $bitmap.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($red, $green, $blue))
            }
        }
        for ($y = 40; $y -le 100; ++$y) {
            for ($x = 170; $x -le 230; ++$x) {
                $bitmap.SetPixel($x, $y, [System.Drawing.Color]::Black)
            }
        }
        $bitmap.Save((Join-Path $fixtureRoot "ssgi-reference-close-rendered.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    }
    finally { $bitmap.Dispose() }
    $rejected = $false
    $message = ""
    try {
        & (Join-Path $PSScriptRoot "check_ssgi_reference_visual_evidence_windows.ps1") -InputDirectory $fixtureRoot | Out-Null
    }
    catch {
        $rejected = $true
        $message = $_.Exception.Message
    }
    if (-not $rejected -or $message -notmatch "all nine evaluated subjects visually legible") {
        throw "The SSGI reference validator did not reject an unreadable evaluated subject."
    }

    $bitmap = [System.Drawing.Bitmap]::new(640, 360)
    try {
        for ($y = 0; $y -lt $bitmap.Height; ++$y) {
            for ($x = 0; $x -lt $bitmap.Width; ++$x) {
                $wave = [int](8.0 * [Math]::Sin($x * 0.035) + 6.0 * [Math]::Cos($y * 0.045))
                $value = [Math]::Max(0, [Math]::Min(255, 245 + $wave))
                $bitmap.SetPixel($x, $y, [System.Drawing.Color]::FromArgb($value, $value, $value))
            }
        }
        $bitmap.Save((Join-Path $fixtureRoot "ssgi-reference-close-rendered.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    }
    finally { $bitmap.Dispose() }
    (Get-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt") -Raw) -replace "reference_ssgi_active=0", "reference_ssgi_active=1" |
        Set-Content -LiteralPath (Join-Path $fixtureRoot "INDEX.txt")
    $rejected = $false
    $message = ""
    try {
        & (Join-Path $PSScriptRoot "check_ssgi_reference_visual_evidence_windows.ps1") -InputDirectory $fixtureRoot | Out-Null
    }
    catch {
        $rejected = $true
        $message = $_.Exception.Message
    }
    if (-not $rejected -or $message -notmatch "excessively clipped or over-bright") {
        throw "The SSGI reference validator did not reject an excessively bright image."
    }
    Write-Output "SSGI reference visual evidence validator tests passed."
}
finally {
    if (Test-Path -LiteralPath $fixtureRoot) {
        Remove-Item -LiteralPath $fixtureRoot -Recurse -Force -ErrorAction SilentlyContinue
    }
}
