param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug",

    [string]$OutputDirectory = "",

    [string]$ExecutablePath = "",

    [ValidateSet("FULL_SHOWCASE", "GIRAFFE_INSPECTION", "GEOMETRY_SOLID", "REALISM_REFERENCE", "PBR_NORMAL_MAP_REFERENCE", "PBR_COLOR_SPACE_REFERENCE", "PBR_ENERGY_REFERENCE", "PBR_IBL_REFERENCE", "PBR_IBL_DIAGNOSTICS", "PBR_IBL_ISOLATION", "PBR_IBL_FRACTIONAL", "LIGHTING_REFERENCE", "HDR_RANGE_REFERENCE", "SUBSURFACE_REFERENCE", "SCENE_PROBE_REFERENCE", "SSGI_REFERENCE", "SSGI_MOTION_REFERENCE", "SSGI_PERFORMANCE_REFERENCE")]
    [string]$EvidenceProfile = "FULL_SHOWCASE",

    [ValidateSet("wide", "close")]
    [string]$ReferenceView = "wide",

    [switch]$IncludeStartupShowcase,

    [switch]$IncludeGiraffeInspection,

    [switch]$IncludeTerrain,

    # Default capture is background-safe and must not take the user's
    # foreground window.  Use this only for a test of Windows foreground
    # integration itself.
    [switch]$AllowForegroundIntegration
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")

$repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$executable = if ([string]::IsNullOrWhiteSpace($ExecutablePath)) {
    Join-Path (Get-HenkaBuildRoot -RepositoryRoot $repoRoot) ("examples\sandbox3d\{0}\henka_sandbox3d.exe" -f $Configuration)
}
else {
    [System.IO.Path]::GetFullPath($ExecutablePath)
}
if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Get-HenkaEvidenceRoot -RepositoryRoot $repoRoot
}
else {
    $OutputDirectory = Resolve-HenkaLocalPath -RepositoryRoot $repoRoot -Path $OutputDirectory
}

if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) {
    throw "Sandbox executable was not found: $executable"
}
$captureRuntimeDirectory = New-HenkaTemporaryDirectory -RepositoryRoot $repoRoot -Purpose "visual-evidence-runtime"
$captureExecutable = Join-Path $captureRuntimeDirectory "henka_sandbox3d.exe"
$captureAssets = Join-Path (Split-Path -Parent $executable) "assets"
if (-not (Test-Path -LiteralPath $captureAssets -PathType Container)) {
    throw "Sandbox runtime assets were not found beside the executable: $captureAssets"
}
New-Item -ItemType Directory -Path $captureRuntimeDirectory -Force | Out-Null
try {
    Copy-Item -LiteralPath $executable -Destination $captureExecutable -Force
    Copy-Item -LiteralPath $captureAssets -Destination (Join-Path $captureRuntimeDirectory "assets") -Recurse -Force
if ($env:GITHUB_ACTIONS -eq "true" -and $env:HENKA_CI_SOFTWARE_OPENGL_ROOT) {
    & (Join-Path $PSScriptRoot "install_windows_software_opengl.ps1") -SourceDirectory $env:HENKA_CI_SOFTWARE_OPENGL_ROOT -TargetDirectory $captureRuntimeDirectory
}
if ($EvidenceProfile -eq "FULL_SHOWCASE" -and -not $IncludeStartupShowcase) {
    throw "FULL_SHOWCASE evidence requires -IncludeStartupShowcase. Use GIRAFFE_INSPECTION for inspection-only captures."
}
if ($EvidenceProfile -eq "GEOMETRY_SOLID" -and -not $IncludeStartupShowcase) {
    throw "GEOMETRY_SOLID evidence requires -IncludeStartupShowcase so ordinary startup readiness is verified."
}
if ($EvidenceProfile -eq "GEOMETRY_SOLID") {
    $IncludeGiraffeInspection = $true
}
if (($EvidenceProfile -eq "REALISM_REFERENCE" -or $EvidenceProfile -eq "PBR_NORMAL_MAP_REFERENCE" -or $EvidenceProfile -eq "PBR_COLOR_SPACE_REFERENCE" -or $EvidenceProfile -eq "PBR_ENERGY_REFERENCE" -or $EvidenceProfile -eq "PBR_IBL_REFERENCE" -or $EvidenceProfile -eq "PBR_IBL_DIAGNOSTICS" -or $EvidenceProfile -eq "PBR_IBL_ISOLATION" -or $EvidenceProfile -eq "PBR_IBL_FRACTIONAL" -or $EvidenceProfile -eq "LIGHTING_REFERENCE" -or $EvidenceProfile -eq "HDR_RANGE_REFERENCE" -or $EvidenceProfile -eq "SUBSURFACE_REFERENCE" -or $EvidenceProfile -eq "SCENE_PROBE_REFERENCE" -or $EvidenceProfile -eq "SSGI_REFERENCE" -or $EvidenceProfile -eq "SSGI_MOTION_REFERENCE" -or $EvidenceProfile -eq "SSGI_PERFORMANCE_REFERENCE") -and
    ($IncludeStartupShowcase -or $IncludeGiraffeInspection -or $IncludeTerrain)) {
    throw "REALISM_REFERENCE evidence is a dedicated reference-scene capture and cannot include showcase or terrain extras."
}

$nativeIbl = $EvidenceProfile -eq "PBR_IBL_REFERENCE"
$script:allowForegroundIntegration = $AllowForegroundIntegration.IsPresent -and !$nativeIbl
$backgroundLaunch = !$script:allowForegroundIntegration
if (-not $script:allowForegroundIntegration) {
    Write-Output "[safe] Visual evidence capture will not acquire foreground focus."
}

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class HenkaVisualCaptureNativeMethods
{
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
    public delegate bool EnumWindowsProc(IntPtr handle, IntPtr parameter);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc callback, IntPtr parameter);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr handle, out uint processId);
    [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr handle, System.Text.StringBuilder text, int capacity);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int command);
    [DllImport("user32.dll")] public static extern bool ShowWindowAsync(IntPtr hWnd, int command);
    [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern void SwitchToThisWindow(IntPtr hWnd, bool altTab);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr insertAfter, int x, int y, int width, int height, uint flags);
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint flags);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hWnd, uint message, IntPtr wParam, IntPtr lParam);
    [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr handle, int attribute, out RECT rect, int size);
    public static IntPtr FindSandboxWindow(uint processId) {
        IntPtr result = IntPtr.Zero;
        EnumWindows(delegate(IntPtr handle, IntPtr parameter) {
            uint owner;
            GetWindowThreadProcessId(handle, out owner);
            if (owner == processId) {
                System.Text.StringBuilder text = new System.Text.StringBuilder(256);
                GetWindowText(handle, text, text.Capacity);
                if (text.ToString().Contains("Henka Engine Sandbox 3D")) { result = handle; return false; }
            }
            return true;
        }, IntPtr.Zero);
        return result;
    }
    public static void ActivateSandboxWindow(IntPtr handle) {
        IntPtr topmost = new IntPtr(-1);
        IntPtr notTopmost = new IntPtr(-2);
        const uint SWP_NOSIZE = 0x0001;
        const uint SWP_NOMOVE = 0x0002;
        const uint SWP_SHOWWINDOW = 0x0040;
        ShowWindowAsync(handle, 9);
        SetWindowPos(handle, topmost, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetWindowPos(handle, notTopmost, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        BringWindowToTop(handle);
        SwitchToThisWindow(handle, true);
        SetForegroundWindow(handle);
    }
}
"@

function Wait-HenkaCaptureReady {
    param(
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][System.Diagnostics.Process]$Process,
        [Parameter(Mandatory = $true)][string]$Label
    )

    for ($attempt = 0; $attempt -lt 600; ++$attempt) {
        if (Test-Path -LiteralPath $StdoutPath -PathType Leaf) {
            $line = Select-String -LiteralPath $StdoutPath -Pattern '^CAPTURE_READY(_STARTUP|_REFERENCE|_LIGHTING_REFERENCE|_HDR_REFERENCE|_SSS_REFERENCE|_SSGI_REFERENCE|_SSGI_MOTION_REFERENCE|_SSGI_PERFORMANCE_REFERENCE|_NORMAL_MAP_REFERENCE|_COLOR_SPACE_REFERENCE|_ENERGY_REFERENCE|_IBL_REFERENCE|_SCENE_PROBE_REFERENCE)? ' |
                Select-Object -Last 1
            if ($null -ne $line) {
                return $line.Line
            }
        }
        if ($Process.HasExited) {
            throw "Sandbox exited before bounded capture readiness for $Label."
        }
        Start-Sleep -Milliseconds 100
    }
    throw "Sandbox did not report bounded capture readiness for $Label within 60 seconds."
}

function Wait-HenkaSsgiMotionCaptureReady {
    param(
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][System.Diagnostics.Process]$Process,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][ValidateSet("before", "after")][string]$Phase
    )

    for ($attempt = 0; $attempt -lt 600; ++$attempt) {
        if (Test-Path -LiteralPath $StdoutPath -PathType Leaf) {
            $line = Select-String -LiteralPath $StdoutPath -Pattern ("^CAPTURE_READY_SSGI_MOTION_REFERENCE phase=" + $Phase + " ") |
                Select-Object -Last 1
            if ($null -ne $line) {
                return $line.Line
            }
        }
        if ($Process.HasExited) {
            throw "Sandbox exited before SSGI motion readiness for $Label phase=$Phase."
        }
        Start-Sleep -Milliseconds 100
    }
    throw "Sandbox did not report SSGI motion readiness for $Label phase=$Phase within 60 seconds."
}

function Assert-HenkaSandboxCaptureReady {
    param(
        [Parameter(Mandatory = $true)][IntPtr]$Handle,
        [Parameter(Mandatory = $true)][string]$Label
    )

    # The capture process owns this window. Restore its visibility without
    # assigning foreground focus so PrintWindow can render it in background-
    # safe mode, even when the process was created with a hidden/minimized
    # initial presentation state.
    for ($attempt = 0; $attempt -lt 20; ++$attempt) {
        [HenkaVisualCaptureNativeMethods]::ShowWindow($Handle, 9)
        if ([HenkaVisualCaptureNativeMethods]::IsWindowVisible($Handle) -and
            -not [HenkaVisualCaptureNativeMethods]::IsIconic($Handle)) {
            break
        }
        Start-Sleep -Milliseconds 25
    }

    if (-not [HenkaVisualCaptureNativeMethods]::IsWindowVisible($Handle) -or
        [HenkaVisualCaptureNativeMethods]::IsIconic($Handle)) {
        throw (
            "Background-safe visual capture is unavailable for ${Label}: " +
            "the Sandbox window is hidden or minimized. No focus change was attempted.")
    }

    if (-not $script:allowForegroundIntegration) {
        return
    }

    for ($attempt = 0; $attempt -lt 20; ++$attempt) {
        [HenkaVisualCaptureNativeMethods]::ActivateSandboxWindow($Handle)
        if ([HenkaVisualCaptureNativeMethods]::GetForegroundWindow() -eq $Handle) {
            return
        }
        Start-Sleep -Milliseconds 50
    }
    throw "Sandbox window did not become the foreground capture owner for $Label."
}

function Capture-HenkaWindowBitmap {
    param(
        [Parameter(Mandatory = $true)][IntPtr]$Handle,
        [Parameter(Mandatory = $true)][HenkaVisualCaptureNativeMethods+RECT]$Rect,
        [Parameter(Mandatory = $true)][string]$Label
    )

    $width = $Rect.Right - $Rect.Left
    $height = $Rect.Bottom - $Rect.Top
    if ($width -le 0 -or $height -le 0) {
        throw "Window bounds were invalid for $Label."
    }

    $bitmap = New-Object System.Drawing.Bitmap($width, $height)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $windowAlreadyForeground =
            [HenkaVisualCaptureNativeMethods]::GetForegroundWindow() -eq $Handle
        if ($script:allowForegroundIntegration -or $windowAlreadyForeground) {
            $graphics.CopyFromScreen($Rect.Left, $Rect.Top, 0, 0, $bitmap.Size)
        }
        else {
            $deviceContext = $graphics.GetHdc()
            try {
                if (-not [HenkaVisualCaptureNativeMethods]::PrintWindow(
                        $Handle,
                        $deviceContext,
                        2)) {
                    throw (
                        "Background-safe visual capture is unavailable for ${Label}: " +
                        "the window did not render through PrintWindow. " +
                        "No desktop or foreground capture was attempted.")
                }
            }
            finally {
                $graphics.ReleaseHdc($deviceContext) | Out-Null
            }
        }
    }
    catch {
        $bitmap.Dispose()
        throw
    }
    finally {
        $graphics.Dispose()
    }
    return $bitmap
}

function Wait-HenkaNativeFrameCapture {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][System.Diagnostics.Process]$Process,
        [Parameter(Mandatory = $true)][string]$Label
    )

    for ($attempt = 0; $attempt -lt 600; ++$attempt) {
        if (Test-Path -LiteralPath $Path -PathType Leaf) {
            $length = (Get-Item -LiteralPath $Path).Length
            if ($length -gt 54) {
                return
            }
        }
        if ($Process.HasExited) {
            throw "Sandbox exited before its application-owned framebuffer capture was written for $Label."
        }
        Start-Sleep -Milliseconds 100
    }
    throw "Sandbox did not write its application-owned framebuffer capture for $Label within 60 seconds."
}

function Convert-HenkaNativeFrameCaptureToPng {
    param(
        [Parameter(Mandatory = $true)][string]$BitmapPath,
        [Parameter(Mandatory = $true)][string]$PngPath
    )

    $bitmap = [System.Drawing.Bitmap]::new($BitmapPath)
    try {
        $bitmap.Save($PngPath, [System.Drawing.Imaging.ImageFormat]::Png)
    }
    finally {
        $bitmap.Dispose()
    }
}

function Assert-HenkaCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [ValidateSet("pair", "giraffe", "rocket")]
        [string]$ExpectedSubject = "pair"
    )

    $pattern = '^\s*CAPTURE_READY mode=(?<mode>[a-z_]+) viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>\d+) aspect=(?<aspect>[-0-9.]+) camera_position=(?<px>[-0-9.]+),(?<py>[-0-9.]+),(?<pz>[-0-9.]+) yaw=(?<yaw>[-0-9.]+) pitch=(?<pitch>[-0-9.]+) roll=(?<roll>[-0-9.]+) fov=(?<fov>[-0-9.]+) .* giraffe_screen=(?<gminx>[-0-9.]+),(?<gminy>[-0-9.]+),(?<gmaxx>[-0-9.]+),(?<gmaxy>[-0-9.]+) rocket_screen=(?<rminx>[-0-9.]+),(?<rminy>[-0-9.]+),(?<rmaxx>[-0-9.]+),(?<rmaxy>[-0-9.]+) combined_midpoint=(?<mx>[-0-9.]+),(?<my>[-0-9.]+) giraffe_parts=(?<gp>\d+) rocket_parts=(?<rp>\d+) giraffe_sss_regions=(?<sss>\d+) giraffe_normal_texture_regions=(?<normal>\d+) giraffe_normal_texture_loaded=(?<loaded>\d+) giraffe_normal_texture_fallbacks=(?<fallback>\d+) giraffe_thickness_texture_regions=(?<thickness>\d+) giraffe_thickness_texture_loaded=(?<thicknessLoaded>\d+) giraffe_thickness_texture_fallbacks=(?<thicknessFallback>\d+) settled_frames=(?<sf>\d+) giraffe_provenance=(?<giraffeProvenance>[A-Z_]+) rocket_provenance=(?<rocketProvenance>[A-Z_]+) preset_applied=(?<presetApplied>[01]) capture_subject=(?<captureSubject>pair|giraffe|rocket) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success) {
        throw "Capture readiness metadata was malformed for $Label."
    }
    if ($match.Groups["captureSubject"].Value -ne $ExpectedSubject) {
        throw "Capture readiness metadata targeted $($match.Groups['captureSubject'].Value) but $Label requires $ExpectedSubject."
    }
    if ([int]$match.Groups["sss"].Value -lt 1 -or
        [int]$match.Groups["gp"].Value -lt 13 -or
        [int]$match.Groups["rp"].Value -lt 13 -or
        [int]$match.Groups["normal"].Value -ne [int]$match.Groups["sss"].Value -or
        [int]$match.Groups["loaded"].Value -ne [int]$match.Groups["normal"].Value -or
        [int]$match.Groups["fallback"].Value -ne 0 -or
        [int]$match.Groups["thickness"].Value -ne [int]$match.Groups["sss"].Value -or
        [int]$match.Groups["thicknessLoaded"].Value -ne [int]$match.Groups["thickness"].Value -or
        [int]$match.Groups["thicknessFallback"].Value -ne 0) {
        throw "Capture readiness metadata did not prove the showcase material dependencies for $Label."
    }
    if ($match.Groups["giraffeProvenance"].Value -notin @("GENERATED_TEST_FIXTURE", "IMPORT_COMPATIBILITY_ASSET", "HENKA_NATIVE_GENERATED_FIXTURE", "HENKA_NATIVE_EDITED_FIXTURE", "HENKA_NATIVE_AUTHORED") -or
        $match.Groups["rocketProvenance"].Value -notin @("GENERATED_TEST_FIXTURE", "IMPORT_COMPATIBILITY_ASSET", "HENKA_NATIVE_GENERATED_FIXTURE", "HENKA_NATIVE_EDITED_FIXTURE", "HENKA_NATIVE_AUTHORED") -or
        $match.Groups["presetApplied"].Value -ne "0") {
        throw "Capture readiness metadata reported an unknown or preset-determined geometry provenance for $Label."
    }

    $width = [int]$match.Groups["vw"].Value
    $height = [int]$match.Groups["vh"].Value
    $pitch = [double]::Parse($match.Groups["pitch"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $roll = [double]::Parse($match.Groups["roll"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $midpointX = [double]::Parse($match.Groups["mx"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $midpointY = [double]::Parse($match.Groups["my"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $marginX = $width * 0.04
    $marginY = $height * 0.04
    $rectangles = if ($ExpectedSubject -eq "pair") {
        @(
            [pscustomobject]@{ Name = "giraffe"; MinX = "gminx"; MinY = "gminy"; MaxX = "gmaxx"; MaxY = "gmaxy" },
            [pscustomobject]@{ Name = "rocket"; MinX = "rminx"; MinY = "rminy"; MaxX = "rmaxx"; MaxY = "rmaxy" }
        )
    }
    elseif ($ExpectedSubject -eq "rocket") {
        @([pscustomobject]@{ Name = "rocket"; MinX = "rminx"; MinY = "rminy"; MaxX = "rmaxx"; MaxY = "rmaxy" })
    }
    else {
        @([pscustomobject]@{ Name = "giraffe"; MinX = "gminx"; MinY = "gminy"; MaxX = "gmaxx"; MaxY = "gmaxy" })
    }

    if ([Math]::Abs($pitch) -gt 0.001 -or [Math]::Abs($roll) -gt 0.001) {
        throw "Capture camera is not level for $Label (pitch=$pitch roll=$roll)."
    }
    if ($ExpectedSubject -eq "pair" -and
        ([Math]::Abs($midpointX - ($width / 2.0)) -gt ($width * 0.02) -or
         [Math]::Abs($midpointY - ($height / 2.0)) -gt ($height * 0.02))) {
        throw "Showcase midpoint is not centered for $Label (midpoint=$midpointX,$midpointY viewport=$($width)x$($height))."
    }
    if ($ExpectedSubject -ne "pair") {
        $subjectMinimumX = if ($ExpectedSubject -eq "rocket") {
            [double]::Parse($match.Groups["rminx"].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
        else {
            [double]::Parse($match.Groups["gminx"].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
        $subjectMinimumY = if ($ExpectedSubject -eq "rocket") {
            [double]::Parse($match.Groups["rminy"].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
        else {
            [double]::Parse($match.Groups["gminy"].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
        $subjectMaximumX = if ($ExpectedSubject -eq "rocket") {
            [double]::Parse($match.Groups["rmaxx"].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
        else {
            [double]::Parse($match.Groups["gmaxx"].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
        $subjectMaximumY = if ($ExpectedSubject -eq "rocket") {
            [double]::Parse($match.Groups["rmaxy"].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
        else {
            [double]::Parse($match.Groups["gmaxy"].Value, [Globalization.CultureInfo]::InvariantCulture)
        }
        $subjectMidpointX = ($subjectMinimumX + $subjectMaximumX) / 2.0
        $subjectMidpointY = ($subjectMinimumY + $subjectMaximumY) / 2.0
        if ([Math]::Abs($subjectMidpointX - ($width / 2.0)) -gt ($width * 0.02) -or
            [Math]::Abs($subjectMidpointY - ($height / 2.0)) -gt ($height * 0.02)) {
            throw "$ExpectedSubject subject is not centered for $Label (midpoint=$subjectMidpointX,$subjectMidpointY viewport=$($width)x$($height))."
        }
    }
    foreach ($rectangle in $rectangles) {
        $name = $rectangle.Name
        $minX = [double]::Parse($match.Groups[$rectangle.MinX].Value, [Globalization.CultureInfo]::InvariantCulture)
        $minY = [double]::Parse($match.Groups[$rectangle.MinY].Value, [Globalization.CultureInfo]::InvariantCulture)
        $maxX = [double]::Parse($match.Groups[$rectangle.MaxX].Value, [Globalization.CultureInfo]::InvariantCulture)
        $maxY = [double]::Parse($match.Groups[$rectangle.MaxY].Value, [Globalization.CultureInfo]::InvariantCulture)
        if ($minX -lt $marginX -or $minY -lt $marginY -or
            $maxX -gt ($width - $marginX) -or $maxY -gt ($height - $marginY) -or
            $maxX -le $minX -or $maxY -le $minY) {
            throw "$name projected bounds are outside the bounded capture frame for $Label."
        }
    }
    if ([int]$match.Groups["gp"].Value -lt 1 -or
        [int]$match.Groups["rp"].Value -lt 1 -or
        [int]$match.Groups["sf"].Value -lt 3) {
        throw "Capture readiness did not prove the subject meshes and settled frames for $Label."
    }

    return [pscustomobject]@{
        Canonical = ($Line -replace 'mode=[^ ]+', 'mode=shared')
        Mode = $match.Groups["mode"].Value
    }
}

function Assert-HenkaStartupCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label
    )

    $pattern = '^\s*CAPTURE_READY_STARTUP mode=startup viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>\d+) aspect=(?<aspect>[-0-9.]+) camera_position=(?<px>[-0-9.]+),(?<py>[-0-9.]+),(?<pz>[-0-9.]+) yaw=(?<yaw>[-0-9.]+) pitch=(?<pitch>[-0-9.]+) roll=(?<roll>[-0-9.]+) fov=(?<fov>[-0-9.]+) ground_bounds=(?<cx>[-0-9.]+),(?<cy>[-0-9.]+),(?<cz>[-0-9.]+),(?<ex>[-0-9.]+),(?<ey>[-0-9.]+),(?<ez>[-0-9.]+) ground_screen=(?<sx>[-0-9.]+),(?<sy>[-0-9.]+) starter_ground=1 scene_camera=1 environment_owner=scene user_scene_objects=(?<users>\d+) editor_helpers=(?<helpers>\d+) runtime_entities=(?<runtime>\d+) showcase_assets=0 diagnostic_entities=0 terrain_content=(?<terrain>\d+) hidden_cleanup=0 ground_authoring=canonical settled_frames=(?<sf>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success) {
        throw "Startup capture readiness metadata was malformed for $Label."
    }
    $width = [int]$match.Groups["vw"].Value
    $height = [int]$match.Groups["vh"].Value
    $pitch = [double]::Parse($match.Groups["pitch"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $screenX = [double]::Parse($match.Groups["sx"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $screenY = [double]::Parse($match.Groups["sy"].Value, [Globalization.CultureInfo]::InvariantCulture)
    # The medium editor layout deliberately allocates a 520px scene viewport
    # at the 1280px desktop acceptance size. Keep this tied to that layout
    # contract instead of rejecting the supported medium breakpoint.
    if ($width -lt 520 -or $height -lt 360 -or
        [int]$match.Groups["users"].Value -ne 1 -or
        [int]$match.Groups["helpers"].Value -lt 1 -or
        [int]$match.Groups["runtime"].Value -ne 0 -or
        [int]$match.Groups["terrain"].Value -ne 0 -or
        [int]$match.Groups["sf"].Value -lt 3 -or
        [double]::IsNaN($pitch) -or
        [double]::IsInfinity($pitch) -or
        $pitch -gt -0.35 -or
        [double]::IsNaN($screenX) -or
        [double]::IsInfinity($screenX) -or
        [double]::IsNaN($screenY) -or
        [double]::IsInfinity($screenY)) {
        throw "Startup capture readiness did not prove a clean editable default scene and downward ground-focused framing for $Label."
    }
    return [pscustomobject]@{
        Canonical = ($Line -replace 'camera_position=[^ ]+', 'camera_position=shared')
        Mode = "startup"
    }
}

function Assert-HenkaReferenceCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView
    )

    $pattern = '^\s*CAPTURE_READY_REFERENCE mode=(?<mode>[a-z_]+) view=(?<view>wide|close) reference_layout=(?<layout>[a-z_]+) reference_texture_edge=(?<texture_edge>\d+) reference_exposure_stops=(?<exposure>[-0-9.]+) viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>\d+) aspect=(?<aspect>[-0-9.]+) camera_position=(?<px>[-0-9.]+),(?<py>[-0-9.]+),(?<pz>[-0-9.]+) yaw=(?<yaw>[-0-9.]+) pitch=(?<pitch>[-0-9.]+) roll=(?<roll>[-0-9.]+) fov=(?<fov>[-0-9.]+) reference_bounds=(?<cx>[-0-9.]+),(?<cy>[-0-9.]+),(?<cz>[-0-9.]+),(?<ex>[-0-9.]+),(?<ey>[-0-9.]+),(?<ez>[-0-9.]+) reference_midpoint=(?<mx>[-0-9.]+),(?<my>[-0-9.]+) reference_count=(?<count>\d+) settled_frames=(?<sf>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success) {
        throw "Reference capture readiness metadata was malformed for $Label."
    }
    $expectedLayout = if ($ExpectedView -eq "close") { "close_grid" } else { "wide_row" }
    if ($match.Groups["view"].Value -ne $ExpectedView -or
        $match.Groups["layout"].Value -ne $expectedLayout -or
        [int]$match.Groups["texture_edge"].Value -lt 32 -or
        [int]$match.Groups["count"].Value -ne 9 -or
        [int]$match.Groups["sf"].Value -lt 3) {
        throw "Reference capture readiness metadata is incomplete for $Label."
    }
    return [pscustomobject]@{
        Canonical = ($Line -replace 'mode=[^ ]+', 'mode=shared')
        Mode = $match.Groups["mode"].Value
        View = $match.Groups["view"].Value
        Layout = $match.Groups["layout"].Value
        Exposure = [double]::Parse($match.Groups["exposure"].Value, [Globalization.CultureInfo]::InvariantCulture)
    }
}

function Assert-HenkaLightingReferenceCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView
    )

    $pattern = '^\s*CAPTURE_READY_LIGHTING_REFERENCE mode=(?<mode>[a-z_]+) view=(?<view>wide|close) reference_layout=(?<layout>[a-z_]+) reference_texture_edge=(?<texture_edge>\d+) reference_exposure_stops=(?<exposure>[-0-9.]+)(?<shadow> shadow_reference=1 shadow_maps_ready=1)? viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>-?\d+) aspect=(?<aspect>[-0-9.]+) camera_position=(?<px>[-0-9.]+),(?<py>[-0-9.]+),(?<pz>[-0-9.]+) yaw=(?<yaw>[-0-9.]+) pitch=(?<pitch>[-0-9.]+) roll=(?<roll>[-0-9.]+) fov=(?<fov>[-0-9.]+) reference_bounds=(?<cx>[-0-9.]+),(?<cy>[-0-9.]+),(?<cz>[-0-9.]+),(?<ex>[-0-9.]+),(?<ey>[-0-9.]+),(?<ez>[-0-9.]+) reference_midpoint=(?<mx>[-0-9.]+),(?<my>[-0-9.]+) reference_count=(?<count>\d+) settled_frames=(?<sf>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success) {
        throw "Lighting reference capture readiness metadata was malformed for $Label."
    }
    $expectedLayout = if ($ExpectedView -eq "close") { "close_grid" } else { "wide_row" }
    if ($match.Groups["view"].Value -ne $ExpectedView -or
        $match.Groups["layout"].Value -ne $expectedLayout -or
        [int]$match.Groups["count"].Value -ne 9 -or
        [int]$match.Groups["sf"].Value -lt 3) {
        throw "Lighting reference capture readiness metadata is incomplete for $Label."
    }
    if ($match.Groups["mode"].Value -eq "rendered" -and
        -not $match.Groups["shadow"].Success) {
        throw "Lighting Rendered capture did not prove that directional, cascade, and point shadow targets were ready for $Label."
    }
    return [pscustomobject]@{
        Canonical = (($Line -replace 'mode=[^ ]+', 'mode=shared') -replace ' shadow_reference=1 shadow_maps_ready=1', '')
        Mode = $match.Groups["mode"].Value
        View = $match.Groups["view"].Value
        Layout = $match.Groups["layout"].Value
        Exposure = [double]::Parse($match.Groups["exposure"].Value, [Globalization.CultureInfo]::InvariantCulture)
    }
}

function Assert-HenkaHdrReferenceCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView,
        [Parameter(Mandatory = $true)][double]$ExpectedExposure
    )

    $pattern = '^\s*CAPTURE_READY_HDR_REFERENCE mode=(?<mode>[a-z_]+) view=(?<view>wide|close) reference_layout=(?<layout>[a-z_]+) reference_texture_edge=(?<texture_edge>\d+) reference_exposure_stops=(?<exposure>[-0-9.]+) viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>-?\d+) aspect=(?<aspect>[-0-9.]+) camera_position=(?<px>[-0-9.]+),(?<py>[-0-9.]+),(?<pz>[-0-9.]+) yaw=(?<yaw>[-0-9.]+) pitch=(?<pitch>[-0-9.]+) roll=(?<roll>[-0-9.]+) fov=(?<fov>[-0-9.]+) reference_bounds=(?<cx>[-0-9.]+),(?<cy>[-0-9.]+),(?<cz>[-0-9.]+),(?<ex>[-0-9.]+),(?<ey>[-0-9.]+),(?<ez>[-0-9.]+) reference_midpoint=(?<mx>[-0-9.]+),(?<my>[-0-9.]+) reference_count=(?<count>\d+) settled_frames=(?<sf>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success) {
        throw "HDR reference capture readiness metadata was malformed for $Label."
    }
    $expectedLayout = if ($ExpectedView -eq "close") { "close_grid" } else { "wide_row" }
    $exposure = [double]::Parse($match.Groups["exposure"].Value, [Globalization.CultureInfo]::InvariantCulture)
    if ($match.Groups["view"].Value -ne $ExpectedView -or
        $match.Groups["layout"].Value -ne $expectedLayout -or
        [Math]::Abs($exposure - $ExpectedExposure) -gt 0.001 -or
        [int]$match.Groups["texture_edge"].Value -lt 32 -or
        [int]$match.Groups["count"].Value -ne 9 -or
        [int]$match.Groups["sf"].Value -lt 3) {
        throw "HDR reference capture readiness metadata is incomplete for $Label."
    }
    return [pscustomobject]@{
        Canonical = ($Line -replace 'mode=[^ ]+', 'mode=shared' -replace 'reference_exposure_stops=[^ ]+', 'reference_exposure_stops=varied')
        Mode = $match.Groups["mode"].Value
        View = $match.Groups["view"].Value
        Layout = $match.Groups["layout"].Value
        Exposure = $exposure
    }
}

function Assert-HenkaSubsurfaceReferenceCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView,
        [Parameter(Mandatory = $true)][string]$ExpectedVariant
    )

    $pattern = '^\s*CAPTURE_READY_SSS_REFERENCE mode=(?<mode>[a-z_]+) view=(?<view>wide|close) reference_layout=(?<layout>[a-z_]+) reference_texture_edge=(?<texture_edge>\d+) reference_exposure_stops=(?<exposure>[-0-9.]+) reference_sss_variant=(?<variant>opaque|thin|thick) viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>-?\d+) aspect=(?<aspect>[-0-9.]+) camera_position=(?<px>[-0-9.]+),(?<py>[-0-9.]+),(?<pz>[-0-9.]+) yaw=(?<yaw>[-0-9.]+) pitch=(?<pitch>[-0-9.]+) roll=(?<roll>[-0-9.]+) fov=(?<fov>[-0-9.]+) reference_bounds=(?<cx>[-0-9.]+),(?<cy>[-0-9.]+),(?<cz>[-0-9.]+),(?<ex>[-0-9.]+),(?<ey>[-0-9.]+),(?<ez>[-0-9.]+) reference_midpoint=(?<mx>[-0-9.]+),(?<my>[-0-9.]+) reference_count=(?<count>\d+) settled_frames=(?<sf>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success) {
        throw "Subsurface reference capture readiness metadata was malformed for $Label."
    }
    $expectedLayout = if ($ExpectedView -eq "close") { "close_grid" } else { "wide_row" }
    if ($match.Groups["view"].Value -ne $ExpectedView -or
        $match.Groups["variant"].Value -ne $ExpectedVariant -or
        $match.Groups["layout"].Value -ne $expectedLayout -or
        [int]$match.Groups["texture_edge"].Value -lt 32 -or
        [int]$match.Groups["count"].Value -ne 9 -or
        [int]$match.Groups["sf"].Value -lt 3) {
        throw "Subsurface reference capture readiness metadata is incomplete for $Label."
    }
    return [pscustomobject]@{
        Canonical = ($Line -replace 'mode=[^ ]+', 'mode=shared' -replace 'reference_sss_variant=[^ ]+', 'reference_sss_variant=varied')
        Mode = $match.Groups["mode"].Value
        View = $match.Groups["view"].Value
        Layout = $match.Groups["layout"].Value
        Variant = $match.Groups["variant"].Value
        Exposure = [double]::Parse($match.Groups["exposure"].Value, [Globalization.CultureInfo]::InvariantCulture)
    }
}

function Assert-HenkaSsgiReferenceCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView
    )

    $pattern = '^\s*CAPTURE_READY_SSGI_REFERENCE mode=rendered view=(?<view>wide|close) reference_layout=(?<layout>[a-z_]+) reference_texture_edge=(?<texture_edge>\d+) reference_exposure_stops=(?<exposure>[-0-9.]+) reference_ssgi_active=1 reference_probe_diffuse_active=1 reference_probe_prefilter_active=1 reference_probe_blend_active=1 reference_probe_enabled_count=(?<enabled>\d+) reference_probe_captured_count=(?<captured>\d+) reference_probe_capture_generation=(?<generation>\d+) reference_probe_capture_failures=(?<failures>\d+) viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>-?\d+) aspect=(?<aspect>[-0-9.]+) camera_position=(?<px>[-0-9.]+),(?<py>[-0-9.]+),(?<pz>[-0-9.]+) yaw=(?<yaw>[-0-9.]+) pitch=(?<pitch>[-0-9.]+) roll=(?<roll>[-0-9.]+) fov=(?<fov>[-0-9.]+) reference_bounds=(?<cx>[-0-9.]+),(?<cy>[-0-9.]+),(?<cz>[-0-9.]+),(?<ex>[-0-9.]+),(?<ey>[-0-9.]+),(?<ez>[-0-9.]+) reference_midpoint=(?<mx>[-0-9.]+),(?<my>[-0-9.]+) reference_count=(?<count>\d+) settled_frames=(?<sf>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success) {
        throw "SSGI reference capture readiness metadata was malformed for $Label."
    }
    $expectedLayout = if ($ExpectedView -eq "close") { "close_grid" } else { "wide_row" }
    if ($match.Groups["view"].Value -ne $ExpectedView -or
        $match.Groups["layout"].Value -ne $expectedLayout -or
        [int]$match.Groups["texture_edge"].Value -lt 32 -or
        [int]$match.Groups["count"].Value -ne 9 -or
        [int]$match.Groups["sf"].Value -lt 3) {
        throw "SSGI reference capture metadata is incomplete for $Label."
    }
    return [pscustomobject]@{
        Canonical = $Line
        Mode = "rendered"
        View = $match.Groups["view"].Value
    }
}

function Assert-HenkaSsgiMotionCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView,
        [Parameter(Mandatory = $true)][ValidateSet("before", "after")][string]$ExpectedPhase
    )

    $temporalPattern = ' temporal_history_ready=(?<history_ready>[01]) temporal_history_valid=(?<history_valid>[01]) temporal_fallback_active=(?<fallback_active>[01]) temporal_resolve_count=(?<resolve_count>\d+) temporal_invalidation_count=(?<invalidation_count>\d+) temporal_fallback_frame_count=(?<fallback_frame_count>\d+) temporal_history_allocation_failures=(?<allocation_failures>\d+) motion_vectors_ready=(?<motion_vectors_ready>[01]) temporal_jitter_enabled=(?<jitter_enabled>[01])'
    $temporalMatch = [regex]::Match($Line, $temporalPattern)
    $Line = [regex]::Replace($Line, $temporalPattern, '')

    $pattern = '^\s*CAPTURE_READY_SSGI_MOTION_REFERENCE phase=(?<phase>before|after) mode=rendered view=(?<view>wide|close) reference_layout=(?<layout>[a-z_]+) reference_texture_edge=(?<texture_edge>\d+) reference_exposure_stops=(?<exposure>[-0-9.]+) reference_ssgi_active=1 reference_probe_diffuse_active=1 reference_probe_prefilter_active=1 reference_probe_blend_active=1 reference_probe_enabled_count=(?<enabled>\d+) reference_probe_captured_count=(?<captured>\d+) reference_probe_capture_generation=(?<generation>\d+) reference_probe_capture_failures=(?<failures>\d+) viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>-?\d+) aspect=(?<aspect>[-0-9.]+) camera_position=(?<px>[-0-9.]+),(?<py>[-0-9.]+),(?<pz>[-0-9.]+) yaw=(?<yaw>[-0-9.]+) pitch=(?<pitch>[-0-9.]+) roll=(?<roll>[-0-9.]+) fov=(?<fov>[-0-9.]+) reference_bounds=(?<cx>[-0-9.]+),(?<cy>[-0-9.]+),(?<cz>[-0-9.]+),(?<ex>[-0-9.]+),(?<ey>[-0-9.]+),(?<ez>[-0-9.]+) reference_midpoint=(?<mx>[-0-9.]+),(?<my>[-0-9.]+) reference_count=(?<count>\d+) settled_frames=(?<sf>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success) {
        throw "SSGI motion reference capture readiness metadata was malformed for $Label."
    }
    $expectedLayout = if ($ExpectedView -eq "close") { "close_grid" } else { "wide_row" }
    $requiredSettledFrames = if ($ExpectedPhase -eq "after") { 1 } else { 3 }
    if ($match.Groups["phase"].Value -ne $ExpectedPhase -or
        $match.Groups["view"].Value -ne $ExpectedView -or
        $match.Groups["layout"].Value -ne $expectedLayout -or
        [int]$match.Groups["texture_edge"].Value -lt 32 -or
        [int]$match.Groups["enabled"].Value -lt 2 -or
        [int]$match.Groups["captured"].Value -lt 2 -or
        [uint64]$match.Groups["generation"].Value -eq 0 -or
        [int]$match.Groups["failures"].Value -ne 0 -or
        [int]$match.Groups["count"].Value -ne 9 -or
        [int]$match.Groups["sf"].Value -lt $requiredSettledFrames) {
        throw "SSGI motion reference capture metadata is incomplete for $Label phase=$ExpectedPhase."
    }
    if (-not $temporalMatch.Success -or
        [int]$temporalMatch.Groups["history_ready"].Value -ne 1 -or
        [int]$temporalMatch.Groups["allocation_failures"].Value -ne 0 -or
        ($ExpectedPhase -eq "after" -and
            ([int]$temporalMatch.Groups["history_valid"].Value -ne 1 -or
             [int]$temporalMatch.Groups["fallback_active"].Value -ne 0 -or
             [uint64]$temporalMatch.Groups["resolve_count"].Value -eq 0 -or
             [int]$temporalMatch.Groups["motion_vectors_ready"].Value -ne 1 -or
             [int]$temporalMatch.Groups["jitter_enabled"].Value -ne 1))) {
        throw "SSGI motion temporal readiness metadata is incomplete for $Label phase=$ExpectedPhase."
    }
    return $match
}

function Assert-HenkaSsgiPerformanceCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView
    )

    $pattern = '^\s*CAPTURE_READY_SSGI_PERFORMANCE_REFERENCE mode=rendered view=(?<view>wide|close) .*reference_ssgi_active=1 reference_probe_diffuse_active=1 reference_probe_prefilter_active=1 reference_probe_blend_active=1 reference_probe_enabled_count=(?<enabled>\d+) reference_probe_captured_count=(?<captured>\d+) reference_probe_capture_generation=(?<generation>\d+) reference_probe_capture_failures=(?<failures>\d+) '
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success -or $match.Groups["view"].Value -ne $ExpectedView -or
        [int]$match.Groups["enabled"].Value -lt 2 -or
        [int]$match.Groups["captured"].Value -lt 2 -or
        [uint64]$match.Groups["generation"].Value -eq 0 -or
        [int]$match.Groups["failures"].Value -ne 0) {
        throw "SSGI performance reference capture readiness metadata was malformed for $Label."
    }
}

function Assert-HenkaNormalMapReferenceCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView
    )

    $pattern = '^\s*CAPTURE_READY_NORMAL_MAP_REFERENCE mode=(?<mode>solid|material_preview|rendered) view=(?<view>wide|close) reference_layout=(?<layout>[a-z_]+) reference_texture_edge=(?<texture_edge>\d+) .*normal_map_reference=1 normal_map_flat_count=4 normal_map_mapped_count=5 viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>-?\d+) .*reference_count=(?<count>\d+) settled_frames=(?<settled>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success -or
        $match.Groups["view"].Value -ne $ExpectedView -or
        $match.Groups["layout"].Value -ne $(if ($ExpectedView -eq "close") { "close_grid" } else { "wide_row" }) -or
        [int]$match.Groups["texture_edge"].Value -lt 32 -or
        [int]$match.Groups["count"].Value -ne 9 -or
        [int]$match.Groups["settled"].Value -lt 3) {
        throw "PBR normal-map reference capture readiness metadata was malformed for $Label."
    }
    return [pscustomobject]@{
        Canonical = ($Line -replace 'mode=[^ ]+', 'mode=shared')
        Mode = $match.Groups["mode"].Value
        View = $match.Groups["view"].Value
        Layout = $match.Groups["layout"].Value
    }
}

function Assert-HenkaColorSpaceReferenceCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView
    )

    $pattern = '^\s*CAPTURE_READY_COLOR_SPACE_REFERENCE mode=(?<mode>solid|material_preview|rendered) view=(?<view>wide|close) reference_layout=(?<layout>[a-z_]+) reference_texture_edge=(?<texture_edge>\d+) .*color_space_reference=1 color_space_srgb=1 color_space_linear=1 color_space_shared_source=1 color_space_srgb_count=4 color_space_linear_count=5 viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>-?\d+) .*reference_count=(?<count>\d+) settled_frames=(?<settled>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success -or
        $match.Groups["view"].Value -ne $ExpectedView -or
        $match.Groups["layout"].Value -ne $(if ($ExpectedView -eq "close") { "close_grid" } else { "wide_row" }) -or
        [int]$match.Groups["texture_edge"].Value -lt 32 -or
        [int]$match.Groups["count"].Value -ne 9 -or
        [int]$match.Groups["settled"].Value -lt 3) {
        throw "PBR color-space reference capture readiness metadata was malformed for $Label."
    }
    return [pscustomobject]@{
        Canonical = ($Line -replace 'mode=[^ ]+', 'mode=shared')
        Mode = $match.Groups["mode"].Value
        View = $match.Groups["view"].Value
        Layout = $match.Groups["layout"].Value
    }
}

function Assert-HenkaEnergyReferenceCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView
    )

    $pattern = '^\s*CAPTURE_READY_ENERGY_REFERENCE mode=(?<mode>solid|material_preview|rendered) view=(?<view>wide|close) reference_layout=(?<layout>[a-z_]+) reference_texture_edge=(?<texture_edge>\d+) .*energy_reference=1 energy_dielectric_count=3 energy_metallic_count=3 energy_transmission_count=3 energy_clipped_channel_limit=254 viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>-?\d+) .*reference_count=(?<count>\d+) settled_frames=(?<settled>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success -or
        $match.Groups["view"].Value -ne $ExpectedView -or
        $match.Groups["layout"].Value -ne $(if ($ExpectedView -eq "close") { "close_grid" } else { "wide_row" }) -or
        [int]$match.Groups["texture_edge"].Value -lt 32 -or
        [int]$match.Groups["count"].Value -ne 9 -or
        [int]$match.Groups["settled"].Value -lt 3) {
        throw "PBR energy reference capture readiness metadata was malformed for $Label."
    }
    return [pscustomobject]@{
        Canonical = ($Line -replace 'mode=[^ ]+', 'mode=shared')
        Mode = $match.Groups["mode"].Value
        View = $match.Groups["view"].Value
        Layout = $match.Groups["layout"].Value
    }
}

function Assert-HenkaIblReferenceCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView,
        [string]$ExpectedDiagnostic = "none"
    )

    $pattern = '^\s*CAPTURE_READY_IBL_REFERENCE mode=rendered view=(?<view>wide|close) reference_layout=(?<layout>[a-z_]+) reference_texture_edge=(?<texture_edge>\d+) .*ibl_reference=1 (?:ibl_diagnostic=(?<diagnostic>[a-z_]+) )?(?:ibl_control=(?<control>[a-z_]+) ibl_rotation_degrees=(?<rotation>-?[0-9.]+) ibl_prefilter_lod_override=(?<override>-?[0-9.]+) )?ibl_direct_lighting=0 ibl_moon_lighting=0 ibl_roughness_ladder=1 ibl_roughness_samples=9 ibl_irradiance_resolution=32 ibl_prefilter_resolution=256 ibl_prefilter_levels=7 ibl_brdf_resolution=128 .*viewport=(?<vx>-?\d+),(?<vy>-?\d+),(?<vw>\d+),(?<vh>-?\d+) .*reference_count=(?<count>\d+) settled_frames=(?<settled>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success -or
        $match.Groups["view"].Value -ne $ExpectedView -or
        $match.Groups["layout"].Value -ne $(if ($ExpectedView -eq "close") { "close_grid" } else { "wide_row" }) -or
        ($null -ne $ExpectedDiagnostic -and $match.Groups["diagnostic"].Value -ne $ExpectedDiagnostic) -or
        [int]$match.Groups["texture_edge"].Value -lt 32 -or
        [int]$match.Groups["count"].Value -ne 9 -or
        [int]$match.Groups["settled"].Value -lt 3) {
        throw "PBR IBL reference capture readiness metadata was malformed for $Label."
    }
    $canonical = (($Line -replace 'mode=[^ ]+', 'mode=shared') -replace 'ibl_diagnostic=[^ ]+ ', 'ibl_diagnostic=shared ' -replace 'ibl_control=[^ ]+ ', 'ibl_control=shared ' -replace 'ibl_rotation_degrees=[^ ]+ ', 'ibl_rotation_degrees=shared ' -replace 'ibl_prefilter_lod_override=[^ ]+ ', 'ibl_prefilter_lod_override=shared ')
    # Ordinary-path LOD diagnostics intentionally differ between controls;
    # retain them in the evidence record but exclude them from composition
    # identity so the fractional-LOD profile compares the same scene/camera.
    $canonical = $canonical -replace ' ibl_ordinary_path=[^ ]+(?: ibl_ordinary_[^= ]+=[^ ]+)+', ''
    return [pscustomobject]@{
        Canonical = $canonical
        Mode = "rendered"
        View = $match.Groups["view"].Value
        Layout = $match.Groups["layout"].Value
    }
}

function Assert-HenkaIblIsolationCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView,
        [Parameter(Mandatory = $true)][string]$ExpectedControl,
        [Parameter(Mandatory = $true)][string]$ExpectedDiagnostic,
        [Parameter(Mandatory = $true)][double]$ExpectedRotation,
        [Parameter(Mandatory = $true)][double]$ExpectedOverride
    )

    $metadata = Assert-HenkaIblReferenceCaptureMetadata `
        -Line $Line `
        -Label $Label `
        -ExpectedView $ExpectedView `
        -ExpectedDiagnostic $ExpectedDiagnostic
    $pattern = 'ibl_control=(?<control>[a-z_]+) ibl_rotation_degrees=(?<rotation>-?[0-9.]+) ibl_prefilter_lod_override=(?<override>-?[0-9.]+)'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success -or $match.Groups["control"].Value -ne $ExpectedControl) {
        throw "IBL isolation control metadata was malformed for $Label."
    }
    $rotation = [double]::Parse($match.Groups["rotation"].Value, [Globalization.CultureInfo]::InvariantCulture)
    $override = [double]::Parse($match.Groups["override"].Value, [Globalization.CultureInfo]::InvariantCulture)
    if ([Math]::Abs($rotation - $ExpectedRotation) -gt 0.01 -or
        [Math]::Abs($override - $ExpectedOverride) -gt 0.01) {
        throw "IBL isolation control values were malformed for $Label."
    }
    $metadata.Canonical = $metadata.Canonical
    return $metadata
}

function Assert-HenkaSceneProbeReferenceCaptureMetadata {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$Label,
        [Parameter(Mandatory = $true)][string]$ExpectedView
    )

    $pattern = '^\s*CAPTURE_READY_SCENE_PROBE_REFERENCE mode=rendered view=(?<view>wide|close) reference_layout=(?<layout>[a-z_]+) reference_texture_edge=(?<texture_edge>\d+) .*probe_reference=1 probe_diffuse_active=1 probe_prefilter_active=1 probe_blend_active=1 screen_space_reflections_active=1 probe_enabled_count=(?<enabled>\d+) probe_captured_count=(?<captured>\d+) probe_capture_generation=(?<generation>\d+) probe_capture_failures=(?<failures>\d+) .*reference_count=(?<count>\d+) settled_frames=(?<settled>\d+) draw_expected=1\s*$'
    $match = [regex]::Match($Line, $pattern)
    if (-not $match.Success -or
        $match.Groups["view"].Value -ne $ExpectedView -or
        $match.Groups["layout"].Value -ne $(if ($ExpectedView -eq "close") { "close_grid" } else { "wide_row" }) -or
        [int]$match.Groups["texture_edge"].Value -lt 32 -or
        [int]$match.Groups["enabled"].Value -lt 2 -or
        [int]$match.Groups["captured"].Value -lt 2 -or
        [uint64]$match.Groups["generation"].Value -eq 0 -or
        [int]$match.Groups["failures"].Value -ne 0 -or
        [int]$match.Groups["count"].Value -ne 9 -or
        [int]$match.Groups["settled"].Value -lt 3) {
        throw "Scene-probe reference capture readiness metadata was malformed for $Label."
    }
    return [pscustomobject]@{
        Canonical = ($Line -replace 'mode=[^ ]+', 'mode=shared')
        Mode = "rendered"
        View = $match.Groups["view"].Value
        Layout = $match.Groups["layout"].Value
    }
}

[System.IO.Directory]::CreateDirectory($OutputDirectory) | Out-Null
Add-Type -AssemblyName System.Drawing
$modes = @(
    @{ Label = "solid"; Arguments = @("--capture-mode", "solid"); File = "same-camera-solid.png" },
    @{ Label = "material_preview"; Arguments = @("--capture-mode", "material_preview"); File = "same-camera-material-preview.png" },
    @{ Label = "rendered"; Arguments = @("--capture-mode", "rendered"); File = "same-camera-rendered.png" }
)
if ($EvidenceProfile -eq "REALISM_REFERENCE") {
    $modes = @(
        @{ Label = "realism_reference_solid"; Arguments = @("--capture-realism-reference", $ReferenceView, "solid"); File = "realism-reference-$ReferenceView-solid.png" },
        @{ Label = "realism_reference_material_preview"; Arguments = @("--capture-realism-reference", $ReferenceView, "material_preview"); File = "realism-reference-$ReferenceView-material-preview.png" },
        @{ Label = "realism_reference_rendered"; Arguments = @("--capture-realism-reference", $ReferenceView, "rendered"); File = "realism-reference-$ReferenceView-rendered.png" }
    )
}
if ($EvidenceProfile -eq "PBR_NORMAL_MAP_REFERENCE") {
    $modes = @(
        @{ Label = "normal_map_reference_solid"; Arguments = @("--capture-realism-reference", "normal_map", $ReferenceView, "solid"); File = "normal-map-reference-$ReferenceView-solid.png" },
        @{ Label = "normal_map_reference_material_preview"; Arguments = @("--capture-realism-reference", "normal_map", $ReferenceView, "material_preview"); File = "normal-map-reference-$ReferenceView-material-preview.png" },
        @{ Label = "normal_map_reference_rendered"; Arguments = @("--capture-realism-reference", "normal_map", $ReferenceView, "rendered"); File = "normal-map-reference-$ReferenceView-rendered.png" }
    )
}
if ($EvidenceProfile -eq "PBR_COLOR_SPACE_REFERENCE") {
    $modes = @(
        @{ Label = "color_space_reference_solid"; Arguments = @("--capture-realism-reference", "color_space", $ReferenceView, "solid"); File = "color-space-reference-$ReferenceView-solid.png" },
        @{ Label = "color_space_reference_material_preview"; Arguments = @("--capture-realism-reference", "color_space", $ReferenceView, "material_preview"); File = "color-space-reference-$ReferenceView-material-preview.png" },
        @{ Label = "color_space_reference_rendered"; Arguments = @("--capture-realism-reference", "color_space", $ReferenceView, "rendered"); File = "color-space-reference-$ReferenceView-rendered.png" }
    )
}
if ($EvidenceProfile -eq "PBR_ENERGY_REFERENCE") {
    $modes = @(
        @{ Label = "energy_reference_solid"; Arguments = @("--capture-realism-reference", "energy", $ReferenceView, "solid"); File = "energy-reference-$ReferenceView-solid.png" },
        @{ Label = "energy_reference_material_preview"; Arguments = @("--capture-realism-reference", "energy", $ReferenceView, "material_preview"); File = "energy-reference-$ReferenceView-material-preview.png" },
        @{ Label = "energy_reference_rendered"; Arguments = @("--capture-realism-reference", "energy", $ReferenceView, "rendered"); File = "energy-reference-$ReferenceView-rendered.png" }
    )
}
if ($EvidenceProfile -eq "PBR_IBL_REFERENCE") {
    $modes = @(
        @{ Label = "ibl_reference_rendered"; Arguments = @("--capture-realism-reference", "ibl", $ReferenceView, "rendered", $captureRuntimeDirectory); File = "ibl-reference-$ReferenceView-rendered.png"; Native = $true }
    )
}
if ($EvidenceProfile -eq "PBR_IBL_DIAGNOSTICS") {
    $modes = @(
        @{ Label = "ibl_normal_color"; Diagnostic = "normal_color"; Arguments = @("--capture-realism-reference", "ibl_normal", $ReferenceView, "rendered"); File = "ibl-normal-color-$ReferenceView-rendered.png" },
        @{ Label = "ibl_diffuse_only"; Diagnostic = "diffuse_only"; Arguments = @("--capture-realism-reference", "ibl_diffuse", $ReferenceView, "rendered"); File = "ibl-diffuse-only-$ReferenceView-rendered.png" },
        @{ Label = "ibl_specular_only"; Diagnostic = "specular_only"; Arguments = @("--capture-realism-reference", "ibl_specular", $ReferenceView, "rendered"); File = "ibl-specular-only-$ReferenceView-rendered.png" },
        @{ Label = "ibl_simple_environment"; Diagnostic = "simple_environment"; Arguments = @("--capture-realism-reference", "ibl_simple", $ReferenceView, "rendered"); File = "ibl-simple-environment-$ReferenceView-rendered.png" }
    )
}
if ($EvidenceProfile -eq "PBR_IBL_ISOLATION") {
    $modes = @(
        @{ Label = "ibl_isolation_studio_candidate"; Control = "production_studio"; Diagnostic = "none"; Rotation = 0.0; Override = -1.0; Arguments = @("--capture-realism-reference", "ibl", $ReferenceView, "rendered"); File = "ibl-isolation-studio-candidate-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_empty_environment"; Control = "empty_procedural"; Diagnostic = "empty_environment"; Rotation = 0.0; Override = -1.0; Arguments = @("--capture-realism-reference", "ibl_empty", $ReferenceView, "rendered"); File = "ibl-isolation-empty-environment-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_rotation_0"; Control = "environment_rotation"; Diagnostic = "environment_rotation"; Rotation = 0.0; Override = -1.0; Arguments = @("--capture-realism-reference", "ibl_rotation", "0", $ReferenceView, "rendered"); File = "ibl-isolation-rotation-000-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_rotation_90"; Control = "environment_rotation"; Diagnostic = "environment_rotation"; Rotation = 90.0; Override = -1.0; Arguments = @("--capture-realism-reference", "ibl_rotation", "90", $ReferenceView, "rendered"); File = "ibl-isolation-rotation-090-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_rotation_180"; Control = "environment_rotation"; Diagnostic = "environment_rotation"; Rotation = 180.0; Override = -1.0; Arguments = @("--capture-realism-reference", "ibl_rotation", "180", $ReferenceView, "rendered"); File = "ibl-isolation-rotation-180-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_rotation_270"; Control = "environment_rotation"; Diagnostic = "environment_rotation"; Rotation = 270.0; Override = -1.0; Arguments = @("--capture-realism-reference", "ibl_rotation", "270", $ReferenceView, "rendered"); File = "ibl-isolation-rotation-270-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_mip_0"; Control = "forced_prefilter_mip"; Diagnostic = "forced_prefilter_mip"; Rotation = 0.0; Override = 0.0; Arguments = @("--capture-realism-reference", "ibl_mip", "0", $ReferenceView, "rendered"); File = "ibl-isolation-mip-0-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_mip_1"; Control = "forced_prefilter_mip"; Diagnostic = "forced_prefilter_mip"; Rotation = 0.0; Override = 1.0; Arguments = @("--capture-realism-reference", "ibl_mip", "1", $ReferenceView, "rendered"); File = "ibl-isolation-mip-1-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_mip_2"; Control = "forced_prefilter_mip"; Diagnostic = "forced_prefilter_mip"; Rotation = 0.0; Override = 2.0; Arguments = @("--capture-realism-reference", "ibl_mip", "2", $ReferenceView, "rendered"); File = "ibl-isolation-mip-2-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_mip_3"; Control = "forced_prefilter_mip"; Diagnostic = "forced_prefilter_mip"; Rotation = 0.0; Override = 3.0; Arguments = @("--capture-realism-reference", "ibl_mip", "3", $ReferenceView, "rendered"); File = "ibl-isolation-mip-3-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_mip_4"; Control = "forced_prefilter_mip"; Diagnostic = "forced_prefilter_mip"; Rotation = 0.0; Override = 4.0; Arguments = @("--capture-realism-reference", "ibl_mip", "4", $ReferenceView, "rendered"); File = "ibl-isolation-mip-4-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_mip_5"; Control = "forced_prefilter_mip"; Diagnostic = "forced_prefilter_mip"; Rotation = 0.0; Override = 5.0; Arguments = @("--capture-realism-reference", "ibl_mip", "5", $ReferenceView, "rendered"); File = "ibl-isolation-mip-5-$ReferenceView-rendered.png" },
        @{ Label = "ibl_isolation_mip_6"; Control = "forced_prefilter_mip"; Diagnostic = "forced_prefilter_mip"; Rotation = 0.0; Override = 6.0; Arguments = @("--capture-realism-reference", "ibl_mip", "6", $ReferenceView, "rendered"); File = "ibl-isolation-mip-6-$ReferenceView-rendered.png" }
    )
}
if ($EvidenceProfile -eq "PBR_IBL_FRACTIONAL") {
    $modes = @(
        @{ Label = "ibl_ordinary_lod_1_00"; Control = "ordinary_prefilter_lod"; Diagnostic = "none"; Rotation = 0.0; Override = 1.00; Arguments = @("--capture-realism-reference", "ibl_ordinary_mip", "1.00", $ReferenceView, "rendered"); File = "ibl-ordinary-lod-1.00-$ReferenceView-rendered.png" },
        @{ Label = "ibl_ordinary_lod_1_25"; Control = "ordinary_prefilter_lod"; Diagnostic = "none"; Rotation = 0.0; Override = 1.25; Arguments = @("--capture-realism-reference", "ibl_ordinary_mip", "1.25", $ReferenceView, "rendered"); File = "ibl-ordinary-lod-1.25-$ReferenceView-rendered.png" },
        @{ Label = "ibl_ordinary_lod_1_50"; Control = "ordinary_prefilter_lod"; Diagnostic = "none"; Rotation = 0.0; Override = 1.50; Arguments = @("--capture-realism-reference", "ibl_ordinary_mip", "1.50", $ReferenceView, "rendered"); File = "ibl-ordinary-lod-1.50-$ReferenceView-rendered.png" },
        @{ Label = "ibl_ordinary_lod_1_75"; Control = "ordinary_prefilter_lod"; Diagnostic = "none"; Rotation = 0.0; Override = 1.75; Arguments = @("--capture-realism-reference", "ibl_ordinary_mip", "1.75", $ReferenceView, "rendered"); File = "ibl-ordinary-lod-1.75-$ReferenceView-rendered.png" },
        @{ Label = "ibl_ordinary_lod_2_00"; Control = "ordinary_prefilter_lod"; Diagnostic = "none"; Rotation = 0.0; Override = 2.00; Arguments = @("--capture-realism-reference", "ibl_ordinary_mip", "2.00", $ReferenceView, "rendered"); File = "ibl-ordinary-lod-2.00-$ReferenceView-rendered.png" }
    )
}
if ($EvidenceProfile -eq "SCENE_PROBE_REFERENCE") {
    $modes = @(
        @{ Label = "scene_probe_reference_rendered"; Arguments = @("--capture-realism-reference", "scene_probe", $ReferenceView, "rendered"); File = "scene-probe-reference-$ReferenceView-rendered.png" }
    )
}
if ($EvidenceProfile -eq "LIGHTING_REFERENCE") {
    $modes = @(
        @{ Label = "lighting_reference_solid"; Arguments = @("--capture-realism-reference", "lighting", $ReferenceView, "solid"); File = "lighting-reference-$ReferenceView-solid.png" },
        @{ Label = "lighting_reference_material_preview"; Arguments = @("--capture-realism-reference", "lighting", $ReferenceView, "material_preview"); File = "lighting-reference-$ReferenceView-material-preview.png" },
        @{ Label = "lighting_reference_rendered"; Arguments = @("--capture-realism-reference", "lighting", $ReferenceView, "rendered"); File = "lighting-reference-$ReferenceView-rendered.png" },
        @{ Label = "lighting_reference_rendered_repeat"; Arguments = @("--capture-realism-reference", "lighting", $ReferenceView, "rendered"); File = "lighting-reference-$ReferenceView-rendered-repeat.png" }
    )
}
if ($EvidenceProfile -eq "HDR_RANGE_REFERENCE") {
    $modes = @(
        @{ Label = "hdr_reference_minus2"; Arguments = @("--capture-realism-reference", "hdr", $ReferenceView, "-2", "rendered"); File = "hdr-reference-$ReferenceView-minus2.png"; Exposure = -2.0 },
        @{ Label = "hdr_reference_base"; Arguments = @("--capture-realism-reference", "hdr", $ReferenceView, "0", "rendered"); File = "hdr-reference-$ReferenceView-base.png"; Exposure = 0.0 },
        @{ Label = "hdr_reference_plus2"; Arguments = @("--capture-realism-reference", "hdr", $ReferenceView, "2", "rendered"); File = "hdr-reference-$ReferenceView-plus2.png"; Exposure = 2.0 }
    )
}
if ($EvidenceProfile -eq "SUBSURFACE_REFERENCE") {
    $modes = @(
        @{ Label = "sss_reference_opaque"; Arguments = @("--capture-realism-reference", "sss", $ReferenceView, "opaque", "rendered"); File = "sss-reference-$ReferenceView-opaque.png"; Variant = "opaque" },
        @{ Label = "sss_reference_thin"; Arguments = @("--capture-realism-reference", "sss", $ReferenceView, "thin", "rendered"); File = "sss-reference-$ReferenceView-thin.png"; Variant = "thin" },
        @{ Label = "sss_reference_thick"; Arguments = @("--capture-realism-reference", "sss", $ReferenceView, "thick", "rendered"); File = "sss-reference-$ReferenceView-thick.png"; Variant = "thick" }
    )
}
if ($EvidenceProfile -eq "SSGI_REFERENCE") {
    $modes = @(
        @{ Label = "ssgi_reference"; Arguments = @("--capture-realism-reference", "ssgi", $ReferenceView, "rendered", $OutputDirectory); File = "ssgi-reference-$ReferenceView-rendered.png"; Native = $true }
    )
}
if ($EvidenceProfile -eq "SSGI_MOTION_REFERENCE") {
    $modes = @(
        @{ Label = "ssgi_motion_reference"; Arguments = @("--capture-realism-reference", "ssgi_motion", $ReferenceView, "rendered", $OutputDirectory); File = "ssgi-motion-reference-$ReferenceView-before.png"; Motion = $true; Native = $true }
    )
}
if ($EvidenceProfile -eq "SSGI_PERFORMANCE_REFERENCE") {
    $modes = @(
        @{ Label = "ssgi_performance_reference"; Arguments = @("--capture-realism-reference", "ssgi_performance", $ReferenceView, "rendered"); NoImage = $true }
    )
}
if ($EvidenceProfile -eq "GEOMETRY_SOLID") {
    $modes = @(
        @{ Label = "solid"; Arguments = @("--capture-mode", "solid"); File = "same-camera-solid.png" }
    )
}
if ($IncludeStartupShowcase) {
    $modes = @(
            @{ Label = "startup"; Arguments = @(); File = "startup-showcase.png" }
    ) + $modes
}
$records = New-Object System.Collections.Generic.List[string]
$records.Add("Same-camera viewport evidence")
$records.Add("Source: $executable")
$records.Add("Isolated runtime: $captureExecutable")
$records.Add("Evidence profile: $EvidenceProfile")
$records.Add("Camera policy: ordinary startup uses the product-native starter camera; explicit capture-mode runs use the deterministic reference camera and never save capture-mode settings")
if ($EvidenceProfile -eq "SSGI_REFERENCE") {
    $records.Add("Modes: Rendered only; SSGI is a fullscreen HDR post-process")
}
elseif ($EvidenceProfile -eq "SSGI_MOTION_REFERENCE") {
    $records.Add("Modes: Rendered only; SSGI is exercised across a deterministic in-process camera translation")
}
elseif ($EvidenceProfile -eq "SSGI_PERFORMANCE_REFERENCE") {
    $records.Add("Modes: Rendered only; SSGI timing is sampled across a bounded fixed-resolution reference")
}
else {
    $records.Add("Modes: Solid, Material Preview, Rendered")
}
$records.Add("Startup evidence: application-provided readiness for the ordinary startup scene")
$records.Add("Geometry authority: GEOMETRY_SOLID uses neutral Solid captures only; generated fixtures and asset-specific presets are not native-authored proof")
$records.Add("Giraffe inspection: optional close front, three-quarter, profile, and wide Rendered views plus front Material Preview")
$records.Add("Terrain evidence: deterministic wide, close-material, and four-region-corner cameras")
if ($EvidenceProfile -eq "REALISM_REFERENCE") {
    $records.Add("Realism reference: nine deterministic PBR material subjects; view=$ReferenceView")
}
if ($EvidenceProfile -eq "PBR_NORMAL_MAP_REFERENCE") {
    $records.Add("PBR normal-map reference: four matched flat controls and five matched normal-mapped subjects; view=$ReferenceView")
}
if ($EvidenceProfile -eq "PBR_COLOR_SPACE_REFERENCE") {
    $records.Add("PBR color-space reference: four sRGB and five linear matched subjects from one shared source; view=$ReferenceView")
}
if ($EvidenceProfile -eq "PBR_ENERGY_REFERENCE") {
    $records.Add("PBR energy reference: three dielectric, three metallic, and three secondary-response subjects with bounded clipping; view=$ReferenceView")
}
if ($EvidenceProfile -eq "PBR_IBL_REFERENCE") {
    $records.Add("PBR IBL reference: rendered-only nine-subject metallic roughness ladder with 32-sample irradiance, bounded 128-sample prefilter and split-sum integration, and seven prefilter levels; view=$ReferenceView")
}
if ($EvidenceProfile -eq "PBR_IBL_DIAGNOSTICS") {
    $records.Add("PBR IBL diagnostics: matched normal-color, irradiance-only, prefiltered-specular-only, and smooth-environment controls on the nine-subject roughness ladder; view=$ReferenceView")
}
if ($EvidenceProfile -eq "PBR_IBL_ISOLATION") {
    $records.Add("PBR IBL causal isolation: production candidate, empty environment, four environment rotations, and exact prefilter levels 0-6; view=$ReferenceView")
}
if ($EvidenceProfile -eq "PBR_IBL_FRACTIONAL") {
    $records.Add("PBR IBL ordinary-path LOD isolation: same production branch at exact and fractional prefilter LOD values 1.00-2.00; view=$ReferenceView")
}
if ($EvidenceProfile -eq "LIGHTING_REFERENCE") {
    $records.Add("Lighting reference: nine deterministic same-material subjects with scene-owned key, fill, and rim sources; view=$ReferenceView")
}
if ($EvidenceProfile -eq "HDR_RANGE_REFERENCE") {
    $records.Add("HDR range reference: deterministic rendered captures at -2, 0, and +2 exposure stops; same nine-subject camera and view=$ReferenceView")
}
if ($EvidenceProfile -eq "SUBSURFACE_REFERENCE") {
    $records.Add("Subsurface reference: deterministic rendered captures at opaque, thin, and thick bounded material variants; same nine-subject camera and view=$ReferenceView")
}
if ($EvidenceProfile -eq "SSGI_REFERENCE") {
    $records.Add("SSGI reference: deterministic rendered capture proving the bounded screen-space indirect-diffuse path is active; same nine-subject camera and view=$ReferenceView")
}
if ($EvidenceProfile -eq "SSGI_MOTION_REFERENCE") {
    $records.Add("SSGI motion reference: deterministic before/after rendered captures from one process with a bounded camera translation; view=$ReferenceView")
}
if ($EvidenceProfile -eq "SSGI_PERFORMANCE_REFERENCE") {
    $records.Add("SSGI performance reference: bounded 1280x720 Rendered timing sample set with SSGI active; view=$ReferenceView")
}
$capturePolicy = if ($script:allowForegroundIntegration) {
        "foreground desktop capture was explicitly enabled"
    }
    elseif ($nativeIbl -or $EvidenceProfile -eq "SSGI_MOTION_REFERENCE" -or $EvidenceProfile -eq "SSGI_REFERENCE") {
        "application-owned OpenGL framebuffer readback; no foreground or desktop ownership"
    }
    elseif ($EvidenceProfile -eq "SSGI_PERFORMANCE_REFERENCE") {
        "application-owned readiness/timing record; no foreground, desktop, or image capture"
    }
    else {
        "background-safe PrintWindow capture; no foreground or desktop ownership"
    }
$records.Add("Capture policy: $capturePolicy")
$captureMetadata = New-Object System.Collections.Generic.List[object]

foreach ($mode in $modes) {
    $capturedProcess = $null
    $isMotion = $mode.ContainsKey("Motion") -and $mode.Motion
    $isNative = $mode.ContainsKey("Native") -and $mode.Native
    $isNoImage = $mode.ContainsKey("NoImage") -and $mode.NoImage
    $stdoutPath = Join-Path $OutputDirectory "$($mode.Label).stdout.txt"
    $stderrPath = Join-Path $OutputDirectory "$($mode.Label).stderr.txt"
    if ($isNative) {
        $nativePaths = if ($nativeIbl) {
            Join-Path $captureRuntimeDirectory "ibl-reference-$ReferenceView.bmp"
        }
        elseif ($isMotion) {
            @(
                (Join-Path $OutputDirectory "ssgi-motion-reference-$ReferenceView-before.bmp"),
                (Join-Path $OutputDirectory "ssgi-motion-reference-$ReferenceView-after.bmp"))
        }
        else {
            @(Join-Path $OutputDirectory "ssgi-reference-$ReferenceView.bmp")
        }
        foreach ($nativePath in $nativePaths) {
            if (Test-Path -LiteralPath $nativePath -PathType Leaf) {
                Remove-Item -LiteralPath $nativePath -Force
            }
        }
    }
    $capturedProcess = Start-HenkaCapturedProcess -FilePath $captureExecutable -Arguments $mode.Arguments -WorkingDirectory $captureRuntimeDirectory -StdoutPath $stdoutPath -StderrPath $stderrPath -StartOffscreenWithoutActivation:$backgroundLaunch
    $process = $capturedProcess.Process
    $handle = [IntPtr]::Zero
    try {
        if (!$nativeIbl) {
            for ($attempt = 0; $attempt -lt 80 -and $handle -eq [IntPtr]::Zero; ++$attempt) {
                Start-Sleep -Milliseconds 250
                $process.Refresh()
                $handle = [HenkaVisualCaptureNativeMethods]::FindSandboxWindow([uint32]$process.Id)
            }
            if ($handle -eq [IntPtr]::Zero -or -not [HenkaVisualCaptureNativeMethods]::IsWindow($handle)) {
                throw "Sandbox window did not become available for $($mode.Label)."
            }
            Assert-HenkaSandboxCaptureReady -Handle $handle -Label $mode.Label
        }
        $metadataLine = if ($isMotion) {
            Wait-HenkaSsgiMotionCaptureReady -StdoutPath $stdoutPath -Process $process -Label $mode.Label -Phase "before"
        }
        else {
            Wait-HenkaCaptureReady -StdoutPath $stdoutPath -Process $process -Label $mode.Label
        }
        if ($mode.Label -eq "startup") {
            [void]$captureMetadata.Add(
                (Assert-HenkaStartupCaptureMetadata -Line $metadataLine -Label $mode.Label))
        }
        elseif ($EvidenceProfile -eq "REALISM_REFERENCE") {
            [void]$captureMetadata.Add(
                (Assert-HenkaReferenceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView))
        }
        elseif ($EvidenceProfile -eq "PBR_NORMAL_MAP_REFERENCE") {
            [void]$captureMetadata.Add(
                (Assert-HenkaNormalMapReferenceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView))
        }
        elseif ($EvidenceProfile -eq "PBR_COLOR_SPACE_REFERENCE") {
            [void]$captureMetadata.Add(
                (Assert-HenkaColorSpaceReferenceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView))
        }
        elseif ($EvidenceProfile -eq "PBR_ENERGY_REFERENCE") {
            [void]$captureMetadata.Add(
                (Assert-HenkaEnergyReferenceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView))
        }
        elseif ($EvidenceProfile -eq "PBR_IBL_REFERENCE") {
            [void]$captureMetadata.Add(
                (Assert-HenkaIblReferenceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView))
        }
        elseif ($EvidenceProfile -eq "PBR_IBL_DIAGNOSTICS") {
            [void]$captureMetadata.Add(
                (Assert-HenkaIblReferenceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView -ExpectedDiagnostic $mode.Diagnostic))
        }
        elseif ($EvidenceProfile -eq "PBR_IBL_ISOLATION") {
            [void]$captureMetadata.Add(
                (Assert-HenkaIblIsolationCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView -ExpectedControl $mode.Control -ExpectedDiagnostic $mode.Diagnostic -ExpectedRotation $mode.Rotation -ExpectedOverride $mode.Override))
        }
        elseif ($EvidenceProfile -eq "PBR_IBL_FRACTIONAL") {
            [void]$captureMetadata.Add(
                (Assert-HenkaIblIsolationCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView -ExpectedControl $mode.Control -ExpectedDiagnostic $mode.Diagnostic -ExpectedRotation $mode.Rotation -ExpectedOverride $mode.Override))
        }
        elseif ($EvidenceProfile -eq "SCENE_PROBE_REFERENCE") {
            [void]$captureMetadata.Add(
                (Assert-HenkaSceneProbeReferenceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView))
        }
        elseif ($EvidenceProfile -eq "LIGHTING_REFERENCE") {
            [void]$captureMetadata.Add(
                (Assert-HenkaLightingReferenceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView))
        }
        elseif ($EvidenceProfile -eq "HDR_RANGE_REFERENCE") {
            [void]$captureMetadata.Add(
                (Assert-HenkaHdrReferenceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView -ExpectedExposure $mode.Exposure))
        }
        elseif ($EvidenceProfile -eq "SUBSURFACE_REFERENCE") {
            [void]$captureMetadata.Add(
                (Assert-HenkaSubsurfaceReferenceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView -ExpectedVariant $mode.Variant))
        }
        elseif ($EvidenceProfile -eq "SSGI_REFERENCE") {
            [void]$captureMetadata.Add(
                (Assert-HenkaSsgiReferenceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView))
        }
        elseif ($EvidenceProfile -eq "SSGI_MOTION_REFERENCE") {
            Assert-HenkaSsgiMotionCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView -ExpectedPhase "before" | Out-Null
        }
        elseif ($EvidenceProfile -eq "SSGI_PERFORMANCE_REFERENCE") {
            Assert-HenkaSsgiPerformanceCaptureMetadata -Line $metadataLine -Label $mode.Label -ExpectedView $ReferenceView
        }
        else {
            [void]$captureMetadata.Add(
                (Assert-HenkaCaptureMetadata -Line $metadataLine -Label $mode.Label))
        }
        if ($isNoImage) {
            $records.Add("$($mode.Label) metadata: $metadataLine")
            continue
        }
        if ($isNative) {
            $nativeBeforePath = if ($nativeIbl) {
                $nativePaths
            }
            elseif ($isMotion) {
                Join-Path $OutputDirectory "ssgi-motion-reference-$ReferenceView-before.bmp"
            }
            else {
                Join-Path $OutputDirectory "ssgi-reference-$ReferenceView.bmp"
            }
            $path = Join-Path $OutputDirectory $mode.File
            Wait-HenkaNativeFrameCapture -Path $nativeBeforePath -Process $process -Label $mode.Label
            Convert-HenkaNativeFrameCaptureToPng -BitmapPath $nativeBeforePath -PngPath $path
            $nativeBitmap = [System.Drawing.Bitmap]::new($path)
            try {
                $width = $nativeBitmap.Width
                $height = $nativeBitmap.Height
            }
            finally {
                $nativeBitmap.Dispose()
            }
            $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
            $records.Add("$($mode.Label): $($mode.File) SHA-256=$hash bounds=$($width)x$($height) capture=application-owned-framebuffer")
            $records.Add("$($mode.Label) metadata: $metadataLine")
        }
        else {
            Start-Sleep -Milliseconds 150
            Assert-HenkaSandboxCaptureReady -Handle $handle -Label $mode.Label
            $rect = New-Object HenkaVisualCaptureNativeMethods+RECT
            $dwmResult = [HenkaVisualCaptureNativeMethods]::DwmGetWindowAttribute(
                $handle,
                9,
                [ref]$rect,
                [System.Runtime.InteropServices.Marshal]::SizeOf($rect))
            if ($dwmResult -ne 0) {
                throw "Window bounds could not be read for $($mode.Label): $dwmResult"
            }
            $width = $rect.Right - $rect.Left
            $height = $rect.Bottom - $rect.Top
            if ($width -le 0 -or $height -le 0) {
                throw "Window bounds were invalid for $($mode.Label)."
            }
            $bitmap = Capture-HenkaWindowBitmap `
                -Handle $handle `
                -Rect $rect `
                -Label $mode.Label
            try {
                $path = Join-Path $OutputDirectory $mode.File
                $bitmap.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
                $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
                $records.Add("$($mode.Label): $($mode.File) SHA-256=$hash bounds=$($width)x$($height)")
                $records.Add("$($mode.Label) metadata: $metadataLine")
            }
            finally {
                $bitmap.Dispose()
            }
        }
        if ($isMotion) {
            Start-Sleep -Milliseconds 150
            $afterMetadataLine = Wait-HenkaSsgiMotionCaptureReady `
                -StdoutPath $stdoutPath `
                -Process $process `
                -Label $mode.Label `
                -Phase "after"
            Assert-HenkaSsgiMotionCaptureMetadata `
                -Line $afterMetadataLine `
                -Label $mode.Label `
                -ExpectedView $ReferenceView `
                -ExpectedPhase "after" | Out-Null
            if ($isNative) {
                $nativeAfterPath = Join-Path $OutputDirectory "ssgi-motion-reference-$ReferenceView-after.bmp"
                $afterPath = Join-Path $OutputDirectory ("ssgi-motion-reference-$ReferenceView-after.png")
                Wait-HenkaNativeFrameCapture -Path $nativeAfterPath -Process $process -Label "$($mode.Label) after"
                Convert-HenkaNativeFrameCaptureToPng -BitmapPath $nativeAfterPath -PngPath $afterPath
                $afterBitmap = [System.Drawing.Bitmap]::new($afterPath)
                try {
                    $afterWidth = $afterBitmap.Width
                    $afterHeight = $afterBitmap.Height
                }
                finally {
                    $afterBitmap.Dispose()
                }
                $afterHash = (Get-FileHash -LiteralPath $afterPath -Algorithm SHA256).Hash.ToLowerInvariant()
                $records.Add("$($mode.Label) after: ssgi-motion-reference-$ReferenceView-after.png SHA-256=$afterHash bounds=$($afterWidth)x$($afterHeight) capture=application-owned-framebuffer")
                $records.Add("$($mode.Label) after metadata: $afterMetadataLine")
            }
            else {
                Assert-HenkaSandboxCaptureReady -Handle $handle -Label "$($mode.Label) after"
                $afterBitmap = Capture-HenkaWindowBitmap `
                    -Handle $handle `
                    -Rect $rect `
                    -Label "$($mode.Label) after"
                try {
                    $afterPath = Join-Path $OutputDirectory ("ssgi-motion-reference-$ReferenceView-after.png")
                    $afterBitmap.Save($afterPath, [System.Drawing.Imaging.ImageFormat]::Png)
                    $afterHash = (Get-FileHash -LiteralPath $afterPath -Algorithm SHA256).Hash.ToLowerInvariant()
                    $records.Add("$($mode.Label) after: ssgi-motion-reference-$ReferenceView-after.png SHA-256=$afterHash bounds=$($width)x$($height)")
                    $records.Add("$($mode.Label) after metadata: $afterMetadataLine")
                }
                finally {
                    $afterBitmap.Dispose()
                }
            }
        }
    }
    finally {
        if ($null -ne $process -and -not $process.HasExited) {
            if ($handle -ne [IntPtr]::Zero) {
                [HenkaVisualCaptureNativeMethods]::PostMessage($handle, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
            }
            if (-not $capturedProcess.WaitForExit(10000)) {
                Stop-HenkaProcessTree -ProcessId $process.Id
            }
        }
        if ($null -ne $capturedProcess) {
            Close-HenkaCapturedProcess $capturedProcess
        }
    }
}

if ($captureMetadata.Count -gt 1) {
    # Startup readiness describes the ordinary product scene. It is not a
    # shading-mode capture, so do not compare its record with Solid/Material/
    # Rendered metadata. The latter still share the same camera contract.
    $compositionMetadata = @($captureMetadata | Where-Object { $_.Mode -ne "startup" })
    $canonical = if ($compositionMetadata.Count -gt 0) {
        $compositionMetadata[0].Canonical
    }
    foreach ($metadata in $compositionMetadata) {
        if ($metadata.Canonical -ne $canonical) {
            throw "Same-camera capture metadata diverged between shading modes."
        }
    }
    if ($EvidenceProfile -eq "PBR_IBL_DIAGNOSTICS") {
        $records.Add("Composition metadata: identical across the four IBL diagnostic modes")
    }
    elseif ($EvidenceProfile -eq "PBR_IBL_ISOLATION") {
        $records.Add("Composition metadata: identical across the production, empty-environment, rotation, and exact-mip controls")
    }
    elseif ($EvidenceProfile -eq "PBR_IBL_FRACTIONAL") {
        $records.Add("Composition metadata: identical across ordinary production-path fractional prefilter LOD controls")
    }
    else {
        $records.Add("Composition metadata: identical across Solid, Material Preview, and Rendered")
    }
}

if ($IncludeGiraffeInspection) {
    $inspectionModes = if ($EvidenceProfile -eq "GEOMETRY_SOLID") {
        @(
            @{ Label = "giraffe_front_solid"; Arguments = @("--capture-showcase-view", "front", "solid"); File = "giraffe-front-solid.png" },
            @{ Label = "giraffe_three_quarter_solid"; Arguments = @("--capture-showcase-view", "three-quarter", "solid"); File = "giraffe-three-quarter-solid.png" },
            @{ Label = "giraffe_profile_solid"; Arguments = @("--capture-showcase-view", "profile", "solid"); File = "giraffe-profile-solid.png" },
            @{ Label = "rocket_front_solid"; Arguments = @("--capture-rocket-view", "front", "solid"); File = "rocket-front-solid.png" },
            @{ Label = "rocket_three_quarter_solid"; Arguments = @("--capture-rocket-view", "three-quarter", "solid"); File = "rocket-three-quarter-solid.png" },
            @{ Label = "rocket_profile_solid"; Arguments = @("--capture-rocket-view", "profile", "solid"); File = "rocket-profile-solid.png" }
        )
    }
    else {
        @(
        @{ Label = "giraffe_front_rendered"; Arguments = @("--capture-showcase-view", "front", "rendered"); File = "giraffe-front-rendered.png" },
        @{ Label = "giraffe_three_quarter_rendered"; Arguments = @("--capture-showcase-view", "three-quarter", "rendered"); File = "giraffe-three-quarter-rendered.png" },
        @{ Label = "giraffe_profile_rendered"; Arguments = @("--capture-showcase-view", "profile", "rendered"); File = "giraffe-profile-rendered.png" },
        @{ Label = "giraffe_wide_rendered"; Arguments = @("--capture-showcase-view", "wide", "rendered"); File = "giraffe-wide-rendered.png" },
        @{ Label = "giraffe_front_material_preview"; Arguments = @("--capture-showcase-view", "front", "material_preview"); File = "giraffe-front-material-preview.png" },
        @{ Label = "rocket_front_rendered"; Arguments = @("--capture-rocket-view", "front", "rendered"); File = "rocket-front-rendered.png" },
        @{ Label = "rocket_three_quarter_rendered"; Arguments = @("--capture-rocket-view", "three-quarter", "rendered"); File = "rocket-three-quarter-rendered.png" },
        @{ Label = "rocket_profile_rendered"; Arguments = @("--capture-rocket-view", "profile", "rendered"); File = "rocket-profile-rendered.png" }
        )
    }
    foreach ($inspectionMode in $inspectionModes) {
        $capturedProcess = $null
        $stdoutPath = Join-Path $OutputDirectory "$($inspectionMode.Label).stdout.txt"
        $stderrPath = Join-Path $OutputDirectory "$($inspectionMode.Label).stderr.txt"
        $capturedProcess = Start-HenkaCapturedProcess -FilePath $captureExecutable -Arguments $inspectionMode.Arguments -WorkingDirectory $captureRuntimeDirectory -StdoutPath $stdoutPath -StderrPath $stderrPath -StartOffscreenWithoutActivation:$backgroundLaunch
        $process = $capturedProcess.Process
        $handle = [IntPtr]::Zero
        try {
            for ($attempt = 0; $attempt -lt 80 -and $handle -eq [IntPtr]::Zero; ++$attempt) {
                Start-Sleep -Milliseconds 250
                $process.Refresh()
                $handle = [HenkaVisualCaptureNativeMethods]::FindSandboxWindow([uint32]$process.Id)
            }
            if ($handle -eq [IntPtr]::Zero -or -not [HenkaVisualCaptureNativeMethods]::IsWindow($handle)) {
                throw "Sandbox window did not become available for $($inspectionMode.Label)."
            }
            Assert-HenkaSandboxCaptureReady -Handle $handle -Label $inspectionMode.Label
            $metadataLine = Wait-HenkaCaptureReady -StdoutPath $stdoutPath -Process $process -Label $inspectionMode.Label
            $inspectionSubject = if ($inspectionMode.Label -match "_wide_") {
                "pair"
            }
            elseif ($inspectionMode.Label -like "rocket_*") {
                "rocket"
            }
            else {
                "giraffe"
            }
            Assert-HenkaCaptureMetadata -Line $metadataLine -Label $inspectionMode.Label -ExpectedSubject $inspectionSubject | Out-Null
            Start-Sleep -Milliseconds 150
            Assert-HenkaSandboxCaptureReady -Handle $handle -Label $inspectionMode.Label
            $rect = New-Object HenkaVisualCaptureNativeMethods+RECT
            $dwmResult = [HenkaVisualCaptureNativeMethods]::DwmGetWindowAttribute(
                $handle,
                9,
                [ref]$rect,
                [System.Runtime.InteropServices.Marshal]::SizeOf($rect))
            if ($dwmResult -ne 0) {
                throw "Window bounds could not be read for $($inspectionMode.Label): $dwmResult"
            }
            $width = $rect.Right - $rect.Left
            $height = $rect.Bottom - $rect.Top
            if ($width -le 0 -or $height -le 0) {
                throw "Window bounds were invalid for $($inspectionMode.Label)."
            }
            $bitmap = Capture-HenkaWindowBitmap `
                -Handle $handle `
                -Rect $rect `
                -Label $inspectionMode.Label
            try {
                $path = Join-Path $OutputDirectory $inspectionMode.File
                $bitmap.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
                $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
                $records.Add("$($inspectionMode.Label): $($inspectionMode.File) SHA-256=$hash bounds=$($width)x$($height)")
                $records.Add("$($inspectionMode.Label) metadata: $metadataLine")
            }
            finally {
                $bitmap.Dispose()
            }
        }
        finally {
            if ($null -ne $process -and -not $process.HasExited) {
                if ($handle -ne [IntPtr]::Zero) {
                    [HenkaVisualCaptureNativeMethods]::PostMessage($handle, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
                }
                if (-not $capturedProcess.WaitForExit(10000)) {
                    Stop-HenkaProcessTree -ProcessId $process.Id
                }
            }
            if ($null -ne $capturedProcess) {
                Close-HenkaCapturedProcess $capturedProcess
            }
        }
    }
}

if ($IncludeTerrain) {
    $terrainModes = @(
        @{ Label = "terrain_solid"; Arguments = @("--capture-terrain-mode", "solid"); File = "terrain-same-camera-solid.png" },
        @{ Label = "terrain_material_preview"; Arguments = @("--capture-terrain-mode", "material_preview"); File = "terrain-same-camera-material-preview.png" },
        @{ Label = "terrain_rendered"; Arguments = @("--capture-terrain-mode", "rendered"); File = "terrain-same-camera-rendered.png" },
        @{ Label = "terrain_corner_solid"; Arguments = @("--capture-terrain-view", "corner", "solid"); File = "terrain-corner-solid.png" },
        @{ Label = "terrain_corner_material_preview"; Arguments = @("--capture-terrain-view", "corner", "material_preview"); File = "terrain-corner-material-preview.png" },
        @{ Label = "terrain_corner_rendered"; Arguments = @("--capture-terrain-view", "corner", "rendered"); File = "terrain-corner-rendered.png" },
        @{ Label = "terrain_close_solid"; Arguments = @("--capture-terrain-view", "close", "solid"); File = "terrain-close-solid.png" },
        @{ Label = "terrain_close_material_preview"; Arguments = @("--capture-terrain-view", "close", "material_preview"); File = "terrain-close-material-preview.png" },
        @{ Label = "terrain_close_rendered"; Arguments = @("--capture-terrain-view", "close", "rendered"); File = "terrain-close-rendered.png" }
    )
    foreach ($terrainMode in $terrainModes) {
        $process = Start-HenkaProcess `
            -FilePath $captureExecutable `
            -Arguments $terrainMode.Arguments `
            -StartOffscreenWithoutActivation:$backgroundLaunch `
            -WorkingDirectory $captureRuntimeDirectory
        $handle = [IntPtr]::Zero
        try {
            for ($attempt = 0; $attempt -lt 80 -and $handle -eq [IntPtr]::Zero; ++$attempt) {
                Start-Sleep -Milliseconds 250
                $process.Refresh()
                $handle = [HenkaVisualCaptureNativeMethods]::FindSandboxWindow([uint32]$process.Id)
            }
            if ($handle -eq [IntPtr]::Zero -or -not [HenkaVisualCaptureNativeMethods]::IsWindow($handle)) {
                throw "Sandbox window did not become available for $($terrainMode.Label)."
            }
            Assert-HenkaSandboxCaptureReady -Handle $handle -Label $terrainMode.Label
            Start-Sleep -Milliseconds 1500
            Assert-HenkaSandboxCaptureReady -Handle $handle -Label $terrainMode.Label
            $rect = New-Object HenkaVisualCaptureNativeMethods+RECT
            $dwmResult = [HenkaVisualCaptureNativeMethods]::DwmGetWindowAttribute(
                $handle,
                9,
                [ref]$rect,
                [System.Runtime.InteropServices.Marshal]::SizeOf($rect))
            if ($dwmResult -ne 0) {
                throw "Window bounds could not be read for $($terrainMode.Label): $dwmResult"
            }
            $width = $rect.Right - $rect.Left
            $height = $rect.Bottom - $rect.Top
            if ($width -le 0 -or $height -le 0) {
                throw "Window bounds were invalid for $($terrainMode.Label)."
            }
            $bitmap = Capture-HenkaWindowBitmap `
                -Handle $handle `
                -Rect $rect `
                -Label $terrainMode.Label
            try {
                $path = Join-Path $OutputDirectory $terrainMode.File
                $bitmap.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
                $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
                $records.Add("$($terrainMode.Label): $($terrainMode.File) SHA-256=$hash bounds=$width`x$height")
            }
            finally {
                $bitmap.Dispose()
            }
        }
        finally {
            if ($null -ne $process -and -not $process.HasExited) {
                if ($handle -ne [IntPtr]::Zero) {
                    [HenkaVisualCaptureNativeMethods]::PostMessage($handle, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
                }
                if (-not $process.WaitForExit(10000)) {
                    Stop-HenkaProcessTree -ProcessId $process.Id
                }
            }
            if ($null -ne $process) {
                $process.Dispose()
            }
        }
    }
}

if ($EvidenceProfile -eq "REALISM_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_realism_reference_visual_evidence_windows.ps1") `
        -InputDirectory $OutputDirectory
}
if ($EvidenceProfile -eq "PBR_NORMAL_MAP_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_pbr_normal_map_reference_windows.ps1") `
        -InputDirectory $OutputDirectory
}
if ($EvidenceProfile -eq "PBR_COLOR_SPACE_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_pbr_color_space_reference_windows.ps1") `
        -InputDirectory $OutputDirectory
}
if ($EvidenceProfile -eq "PBR_ENERGY_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_pbr_energy_reference_windows.ps1") `
        -InputDirectory $OutputDirectory
}
if ($EvidenceProfile -eq "PBR_IBL_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_pbr_ibl_reference_windows.ps1") `
        -InputDirectory $OutputDirectory
}
if ($EvidenceProfile -eq "PBR_IBL_ISOLATION") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
}
if ($EvidenceProfile -eq "PBR_IBL_FRACTIONAL") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
}
if ($EvidenceProfile -eq "SCENE_PROBE_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_scene_probe_reference_windows.ps1") `
        -InputDirectory $OutputDirectory
}
if ($EvidenceProfile -eq "LIGHTING_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_lighting_reference_visual_evidence_windows.ps1") `
        -InputDirectory $OutputDirectory
}
if ($EvidenceProfile -eq "HDR_RANGE_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_hdr_range_visual_evidence_windows.ps1") `
        -InputDirectory $OutputDirectory
}
if ($EvidenceProfile -eq "SUBSURFACE_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_subsurface_reference_visual_evidence_windows.ps1") `
        -InputDirectory $OutputDirectory
}
if ($EvidenceProfile -eq "SSGI_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_ssgi_reference_visual_evidence_windows.ps1") `
        -InputDirectory $OutputDirectory
}
if ($EvidenceProfile -eq "SSGI_MOTION_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_ssgi_motion_reference_visual_evidence_windows.ps1") `
        -InputDirectory $OutputDirectory
}
if ($EvidenceProfile -eq "SSGI_PERFORMANCE_REFERENCE") {
    $records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
    & (Join-Path $PSScriptRoot "check_ssgi_performance_reference_windows.ps1") `
        -InputDirectory $OutputDirectory
}

if ($IncludeTerrain) {
    & (Join-Path $PSScriptRoot "check_terrain_visual_evidence_windows.ps1") `
        -InputDirectory $OutputDirectory
    & (Join-Path $PSScriptRoot "check_terrain_corner_visual_evidence_windows.ps1") `
        -InputDirectory $OutputDirectory
    & (Join-Path $PSScriptRoot "check_terrain_close_visual_evidence_windows.ps1") `
        -InputDirectory $OutputDirectory
}

$records | Set-Content -LiteralPath (Join-Path $OutputDirectory "INDEX.txt")
$captureSummary = if ($EvidenceProfile -eq "SSGI_REFERENCE") {
    "Rendered SSGI reference evidence"
}
elseif ($EvidenceProfile -eq "SSGI_MOTION_REFERENCE") {
    "Application-owned SSGI camera-motion reference evidence"
}
elseif ($EvidenceProfile -eq "SSGI_PERFORMANCE_REFERENCE") {
    "Bounded SSGI performance reference evidence"
}
elseif ($EvidenceProfile -eq "PBR_NORMAL_MAP_REFERENCE") {
    "PBR normal-map reference evidence"
}
elseif ($EvidenceProfile -eq "PBR_COLOR_SPACE_REFERENCE") {
    "PBR color-space reference evidence"
}
elseif ($EvidenceProfile -eq "PBR_IBL_REFERENCE") {
    "PBR IBL reference evidence"
}
elseif ($EvidenceProfile -eq "PBR_IBL_ISOLATION") {
    "PBR IBL causal isolation evidence"
}
elseif ($EvidenceProfile -eq "PBR_IBL_FRACTIONAL") {
    "PBR IBL ordinary-path fractional LOD evidence"
}
elseif ($EvidenceProfile -eq "SCENE_PROBE_REFERENCE") {
    "Scene-probe diffuse and overlap reference evidence"
}
else {
    "Same-camera Solid, Material Preview, and Rendered evidence"
}
Write-Host "[pass] $captureSummary captured in $OutputDirectory"
}
finally {
    if (Test-Path -LiteralPath $captureRuntimeDirectory -PathType Container) {
        $runtimeItem = Get-Item -LiteralPath $captureRuntimeDirectory -Force -ErrorAction SilentlyContinue
        if ($null -ne $runtimeItem -and
            ($runtimeItem.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -eq 0) {
            try {
                Remove-Item -LiteralPath $captureRuntimeDirectory -Recurse -Force -ErrorAction Stop
            }
            catch {
                Write-Warning "Could not retire visual-capture runtime $captureRuntimeDirectory; preserving it as a protected remainder."
            }
        }
        elseif ($null -ne $runtimeItem) {
            Write-Warning "Refusing to recurse through reparse-point visual-capture runtime $captureRuntimeDirectory."
        }
    }
}
