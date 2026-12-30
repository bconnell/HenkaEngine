Set-StrictMode -Version Latest

if (-not ("HenkaUiAutomationNative" -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class HenkaUiAutomationNative
{
    public const int GWL_STYLE = -16;
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
    [StructLayout(LayoutKind.Sequential)]
    public struct POINT { public int X; public int Y; }
    public delegate bool EnumWindowsProc(IntPtr handle, IntPtr parameter);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool ShowWindowAsync(IntPtr hWnd, int nCmdShow);

    [DllImport("user32.dll")]
    public static extern IntPtr GetForegroundWindow();

    [DllImport("user32.dll")]
    public static extern uint GetWindowThreadProcessId(
        IntPtr hWnd,
        out uint processId);

    [DllImport("kernel32.dll")]
    public static extern uint GetCurrentThreadId();

    [DllImport("user32.dll")]
    public static extern bool EnumWindows(EnumWindowsProc callback, IntPtr parameter);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool GetWindowRect(IntPtr handle, out RECT rect);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool GetClientRect(IntPtr handle, out RECT rect);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool ClientToScreen(IntPtr handle, ref POINT point);

    [DllImport("user32.dll")]
    public static extern int GetWindowText(IntPtr handle, StringBuilder text, int capacity);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool IsWindowVisible(IntPtr handle);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool IsIconic(IntPtr handle);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool PrintWindow(IntPtr handle, IntPtr hdcBlt, uint flags);

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool SetWindowPos(IntPtr handle, IntPtr insertAfter,
        int x, int y, int width, int height, uint flags);

    [DllImport("user32.dll", EntryPoint = "GetWindowLongPtrW", SetLastError = true)]
    private static extern IntPtr GetWindowLongPtr64(IntPtr handle, int index);

    [DllImport("user32.dll", EntryPoint = "GetWindowLongW", SetLastError = true)]
    private static extern int GetWindowLong32(IntPtr handle, int index);

    [DllImport("user32.dll", EntryPoint = "SetWindowLongPtrW", SetLastError = true)]
    private static extern IntPtr SetWindowLongPtr64(IntPtr handle, int index, IntPtr value);

    [DllImport("user32.dll", EntryPoint = "SetWindowLongW", SetLastError = true)]
    private static extern int SetWindowLong32(IntPtr handle, int index, int value);

    [DllImport("user32.dll")]
    public static extern int GetSystemMetrics(int index);

    private static IntPtr GetWindowStyle(IntPtr handle)
    {
        return IntPtr.Size == 8
            ? GetWindowLongPtr64(handle, GWL_STYLE)
            : new IntPtr(GetWindowLong32(handle, GWL_STYLE));
    }

    private static IntPtr SetWindowStyle(IntPtr handle, IntPtr value)
    {
        return IntPtr.Size == 8
            ? SetWindowLongPtr64(handle, GWL_STYLE, value)
            : new IntPtr(SetWindowLong32(handle, GWL_STYLE, value.ToInt32()));
    }

    public static bool SetBorderlessDesktopViewportNoActivate(
        IntPtr handle, int width, int height)
    {
        const long WS_OVERLAPPEDWINDOW = 0x00CF0000L;
        const long WS_POPUP = 0x80000000L;
        const uint SWP_NOACTIVATE = 0x0010;
        const uint SWP_NOZORDER = 0x0004;
        const uint SWP_FRAMECHANGED = 0x0020;
        IntPtr previousStyle;
        long style;
        long candidateStyle;
        IntPtr candidateStylePointer;
        int screenWidth;
        int screenHeight;

        if (handle == IntPtr.Zero || width <= 0 || height <= 0)
            return false;
        screenWidth = GetSystemMetrics(0);
        screenHeight = GetSystemMetrics(1);
        if (screenWidth != width || screenHeight != height)
            return false;

        previousStyle = GetWindowStyle(handle);
        if (previousStyle == IntPtr.Zero)
            return false;
        style = previousStyle.ToInt64();
        candidateStyle = (style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP;
        candidateStylePointer = IntPtr.Size == 8
            ? new IntPtr(candidateStyle)
            : new IntPtr(unchecked((int)candidateStyle));
        if (SetWindowStyle(handle, candidateStylePointer) == IntPtr.Zero)
            return false;
        if (GetWindowStyle(handle).ToInt64() != candidateStyle)
            return false;
        return SetWindowPos(
            handle, IntPtr.Zero, 0, 0, width, height,
            SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }

    public static IntPtr FindWindowForProcess(uint targetProcessId, string titlePart)
    {
        return FindWindowForProcess(targetProcessId, titlePart, false);
    }

    public static IntPtr FindWindowForProcess(
        uint targetProcessId, string titlePart, bool includeHidden)
    {
        IntPtr result = IntPtr.Zero;
        EnumWindows(delegate(IntPtr handle, IntPtr parameter) {
            uint owner;
            GetWindowThreadProcessId(handle, out owner);
            if (owner == targetProcessId &&
                (includeHidden || IsWindowVisible(handle))) {
                StringBuilder title = new StringBuilder(512);
                GetWindowText(handle, title, title.Capacity);
                if (title.ToString().IndexOf(titlePart,
                    StringComparison.OrdinalIgnoreCase) >= 0) {
                    result = handle;
                    return false;
                }
            }
            return true;
        }, IntPtr.Zero);
        return result;
    }

}
"@
}

function Send-HenkaAutomationEvent {
    param(
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][string]$EventLine,
        [int]$SettleMilliseconds = 120
    )

    if ([string]::IsNullOrWhiteSpace($EventPath) -or
        [string]::IsNullOrWhiteSpace($EventLine) -or
        $EventLine.Contains("`r") -or
        $EventLine.Contains("`n") -or
        $EventLine.Length -gt 220) {
        throw "The bounded Henka automation event was invalid."
    }
    if ($SettleMilliseconds -lt 0 -or $SettleMilliseconds -gt 5000) {
        throw "The Henka automation settle interval was outside its bounded range."
    }

    $encoding = New-Object System.Text.UTF8Encoding($false)
    $bytes = $encoding.GetBytes($EventLine + [Environment]::NewLine)
    $stream = $null
    try {
        $stream = [System.IO.File]::Open(
            $EventPath,
            [System.IO.FileMode]::OpenOrCreate,
            [System.IO.FileAccess]::Write,
            [System.IO.FileShare]::ReadWrite)
        $stream.Seek(0, [System.IO.SeekOrigin]::End) | Out-Null
        $stream.Write($bytes, 0, $bytes.Length)
        $stream.Flush($true)
    }
    finally {
        if ($null -ne $stream) {
            $stream.Dispose()
        }
    }
    if ($SettleMilliseconds -gt 0) {
        Start-Sleep -Milliseconds $SettleMilliseconds
    }
}

function Format-HenkaAutomationFloat {
    param([Parameter(Mandatory = $true)][double]$Value)

    if ([double]::IsNaN($Value) -or [double]::IsInfinity($Value)) {
        throw "The Henka automation value was non-finite."
    }
    return $Value.ToString("R", [System.Globalization.CultureInfo]::InvariantCulture)
}

function Convert-HenkaFramebufferPointToWindowPoint {
    param(
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight,
        [Parameter(Mandatory = $true)][int]$WindowWidth,
        [Parameter(Mandatory = $true)][int]$WindowHeight,
        [Parameter(Mandatory = $true)][double]$FramebufferX,
        [Parameter(Mandatory = $true)][double]$FramebufferY
    )

    if ($FramebufferWidth -le 0 -or $FramebufferHeight -le 0 -or
        $WindowWidth -le 0 -or $WindowHeight -le 0 -or
        [double]::IsNaN($FramebufferX) -or
        [double]::IsInfinity($FramebufferX) -or
        [double]::IsNaN($FramebufferY) -or
        [double]::IsInfinity($FramebufferY) -or
        $FramebufferX -lt 0.0 -or
        $FramebufferY -lt 0.0 -or
        $FramebufferX -ge [double]$FramebufferWidth -or
        $FramebufferY -ge [double]$FramebufferHeight) {
        throw "The Henka framebuffer automation point was outside its bounded client area."
    }

    $windowX = $FramebufferX * $WindowWidth / [double]$FramebufferWidth
    $windowY = $FramebufferY * $WindowHeight / [double]$FramebufferHeight
    if ([double]::IsNaN($windowX) -or [double]::IsInfinity($windowX) -or
        [double]::IsNaN($windowY) -or [double]::IsInfinity($windowY) -or
        $windowX -lt 0.0 -or $windowY -lt 0.0 -or
        $windowX -ge [double]$WindowWidth -or
        $windowY -ge [double]$WindowHeight) {
        throw "The Henka framebuffer automation point could not be converted to a bounded client point."
    }

    return [pscustomobject]@{
        X = $windowX
        Y = $windowY
    }
}

function Assert-HenkaAutomationFramebufferRect {
    param(
        [Parameter(Mandatory = $true)][string]$Name,
        [Parameter(Mandatory = $true)][int]$FramebufferWidth,
        [Parameter(Mandatory = $true)][int]$FramebufferHeight,
        [Parameter(Mandatory = $true)][double]$X,
        [Parameter(Mandatory = $true)][double]$Y,
        [Parameter(Mandatory = $true)][double]$Width,
        [Parameter(Mandatory = $true)][double]$Height
    )

    foreach ($value in @($X, $Y, $Width, $Height)) {
        if ([double]::IsNaN($value) -or [double]::IsInfinity($value)) {
            throw "$Name reported a non-finite framebuffer rectangle."
        }
    }
    if ($FramebufferWidth -le 0 -or $FramebufferHeight -le 0) {
        throw "Framebuffer dimensions must be positive for geometry validation."
    }
    if ($Width -le 0.0 -or $Height -le 0.0) {
        throw "$Name reported a non-positive framebuffer rectangle."
    }
    if ($X -lt 0.0 -or $Y -lt 0.0 -or
        $X + $Width -gt [double]$FramebufferWidth -or
        $Y + $Height -gt [double]$FramebufferHeight) {
        throw (
            "$Name is outside the reported framebuffer: " +
            "rect=($X,$Y,$Width,$Height), " +
            "framebuffer=$($FramebufferWidth)x$($FramebufferHeight).")
    }
}

function Send-HenkaAutomationKey {
    param(
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][string]$KeyName
    )

    if ($KeyName -notmatch '^[A-Za-z0-9_]+$') {
        throw "The Henka automation key name was invalid."
    }
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine ("key {0} down" -f $KeyName)
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine ("key {0} up" -f $KeyName)
}

function Send-HenkaAutomationText {
    param(
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][string]$Text
    )

    if ([string]::IsNullOrEmpty($Text) -or
        $Text.Contains("`r") -or
        $Text.Contains("`n")) {
        throw "The Henka automation text was empty or contained a line break."
    }
    foreach ($character in $Text.ToCharArray()) {
        $codePoint = [int][char]$character
        if ($codePoint -lt 0x20 -or $codePoint -eq 0x7F) {
            throw "The Henka automation text contained a control character."
        }
    }
    $eventLine = "text " + $Text
    if (([System.Text.Encoding]::UTF8.GetByteCount($eventLine)) -gt 220) {
        throw "The bounded Henka automation text was too long."
    }
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine $eventLine
}

function Send-HenkaAutomationClick {
    param(
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][double]$X,
        [Parameter(Mandatory = $true)][double]$Y,
        [ValidateSet("left", "right", "middle")][string]$Button = "left"
    )

    if ([double]::IsNaN($X) -or [double]::IsInfinity($X) -or
        [double]::IsNaN($Y) -or [double]::IsInfinity($Y) -or
        $X -lt 0.0 -or $Y -lt 0.0 -or $X -gt 65536.0 -or $Y -gt 65536.0) {
        throw "The Henka automation pointer coordinate was invalid."
    }
    $xText = Format-HenkaAutomationFloat -Value $X
    $yText = Format-HenkaAutomationFloat -Value $Y
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine ("move {0} {1}" -f $xText, $yText)
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine ("button {0} down {1} {2}" -f $Button, $xText, $yText)
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine ("button {0} up {1} {2}" -f $Button, $xText, $yText)
}

function Send-HenkaAutomationScroll {
    param(
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][double]$X,
        [Parameter(Mandatory = $true)][double]$Y,
        [Parameter(Mandatory = $true)][double]$WheelDelta
    )

    # WheelDelta is passed through to the application as SDL-style wheel-notch
    # units (for example, -1.0), not Win32 WHEEL_DELTA units (for example, -120).
    if ([double]::IsNaN($X) -or [double]::IsInfinity($X) -or
        [double]::IsNaN($Y) -or [double]::IsInfinity($Y) -or
        $X -lt 0.0 -or $Y -lt 0.0 -or $X -gt 65536.0 -or $Y -gt 65536.0 -or
        [double]::IsNaN($WheelDelta) -or [double]::IsInfinity($WheelDelta) -or
        $WheelDelta -eq 0.0 -or $WheelDelta -lt -1024.0 -or $WheelDelta -gt 1024.0) {
        throw "The Henka automation wheel delta was invalid."
    }
    $xText = Format-HenkaAutomationFloat -Value $X
    $yText = Format-HenkaAutomationFloat -Value $Y
    $wheelText = Format-HenkaAutomationFloat -Value $WheelDelta
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine ("move {0} {1}" -f $xText, $yText)
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine ("wheel 0 {0}" -f $wheelText)
}

function Convert-HenkaUiLogicalPointToWindowPoint {
    param(
        [Parameter(Mandatory = $true)][double]$X,
        [Parameter(Mandatory = $true)][double]$Y,
        [Parameter(Mandatory = $true)]
        [ValidateSet(100, 125, 150, 200)]
        [int]$EditorScalePercent
    )

    if ([double]::IsNaN($X) -or [double]::IsInfinity($X) -or
        [double]::IsNaN($Y) -or [double]::IsInfinity($Y) -or
        $X -lt 0.0 -or $Y -lt 0.0 -or $X -gt 65536.0 -or $Y -gt 65536.0) {
        throw "The Henka logical UI point was invalid."
    }

    # Product-reported control rectangles are in editor logical units. Convert
    # those points to window coordinates using only the persisted Editor UI
    # Scale. The normal application path performs the independent window-to-
    # framebuffer and OS display-scale conversion after this input is consumed.
    $scale = [double]$EditorScalePercent / 100.0
    return [pscustomobject]@{
        X = $X * $scale
        Y = $Y * $scale
    }
}

function Send-HenkaAutomationUiClick {
    param(
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][double]$X,
        [Parameter(Mandatory = $true)][double]$Y,
        [Parameter(Mandatory = $true)]
        [ValidateSet(100, 125, 150, 200)]
        [int]$EditorScalePercent,
        [ValidateSet("left", "right", "middle")][string]$Button = "left"
    )

    $windowPoint = Convert-HenkaUiLogicalPointToWindowPoint `
        -X $X -Y $Y -EditorScalePercent $EditorScalePercent
    Send-HenkaAutomationClick `
        -EventPath $EventPath `
        -X $windowPoint.X `
        -Y $windowPoint.Y `
        -Button $Button
}

function Send-HenkaAutomationUiDrag {
    param(
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][double]$StartX,
        [Parameter(Mandatory = $true)][double]$StartY,
        [Parameter(Mandatory = $true)][double]$EndX,
        [Parameter(Mandatory = $true)][double]$EndY,
        [Parameter(Mandatory = $true)]
        [ValidateSet(100, 125, 150, 200)]
        [int]$EditorScalePercent,
        [ValidateSet("left", "right", "middle")][string]$Button = "left"
    )

    $startPoint = Convert-HenkaUiLogicalPointToWindowPoint `
        -X $StartX -Y $StartY -EditorScalePercent $EditorScalePercent
    $endPoint = Convert-HenkaUiLogicalPointToWindowPoint `
        -X $EndX -Y $EndY -EditorScalePercent $EditorScalePercent
    foreach ($point in @($startPoint, $endPoint)) {
        if ($point.X -lt 0.0 -or $point.Y -lt 0.0 -or
            $point.X -gt 65536.0 -or $point.Y -gt 65536.0) {
            throw "The scaled Henka UI drag point was outside the bounded input range."
        }
    }
    if ($startPoint.X -eq $endPoint.X -and $startPoint.Y -eq $endPoint.Y) {
        throw "The Henka UI drag must move to a distinct endpoint."
    }

    $startXText = Format-HenkaAutomationFloat -Value $startPoint.X
    $startYText = Format-HenkaAutomationFloat -Value $startPoint.Y
    $endXText = Format-HenkaAutomationFloat -Value $endPoint.X
    $endYText = Format-HenkaAutomationFloat -Value $endPoint.Y
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine ("move {0} {1}" -f $startXText, $startYText)
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine ("button {0} down {1} {2}" -f $Button, $startXText, $startYText)
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine ("move {0} {1}" -f $endXText, $endYText)
    Send-HenkaAutomationEvent -EventPath $EventPath -EventLine ("button {0} up {1} {2}" -f $Button, $endXText, $endYText)
}

function Send-HenkaAutomationUiScroll {
    param(
        [Parameter(Mandatory = $true)][string]$EventPath,
        [Parameter(Mandatory = $true)][double]$X,
        [Parameter(Mandatory = $true)][double]$Y,
        [Parameter(Mandatory = $true)][double]$WheelDelta,
        [Parameter(Mandatory = $true)]
        [ValidateSet(100, 125, 150, 200)]
        [int]$EditorScalePercent
    )

    $windowPoint = Convert-HenkaUiLogicalPointToWindowPoint `
        -X $X -Y $Y -EditorScalePercent $EditorScalePercent
    Send-HenkaAutomationScroll `
        -EventPath $EventPath `
        -X $windowPoint.X `
        -Y $windowPoint.Y `
        -WheelDelta $WheelDelta
}

function Find-HenkaAutomationWindow {
    param(
        [Parameter(Mandatory = $true)][int]$ProcessId,
        [Parameter(Mandatory = $true)][string]$TitleContains,
        [switch]$IncludeHidden
    )

    if ($ProcessId -le 0 -or [string]::IsNullOrWhiteSpace($TitleContains)) {
        throw "The bounded Henka window lookup arguments were invalid."
    }
    return [HenkaUiAutomationNative]::FindWindowForProcess(
        [uint32]$ProcessId,
        $TitleContains,
        [bool]$IncludeHidden)
}

function Get-HenkaAutomationWindowGeometry {
    param([Parameter(Mandatory = $true)][System.IntPtr]$Handle)

    $window = New-Object HenkaUiAutomationNative+RECT
    $client = New-Object HenkaUiAutomationNative+RECT
    $clientOrigin = New-Object HenkaUiAutomationNative+POINT
    if ($Handle -eq [IntPtr]::Zero -or
        -not [HenkaUiAutomationNative]::GetWindowRect($Handle, [ref]$window) -or
        -not [HenkaUiAutomationNative]::GetClientRect($Handle, [ref]$client) -or
        -not [HenkaUiAutomationNative]::ClientToScreen($Handle, [ref]$clientOrigin)) {
        throw "The Henka automation window geometry could not be read."
    }
    return [pscustomobject]@{
        X = $window.Left
        Y = $window.Top
        Width = $window.Right - $window.Left
        Height = $window.Bottom - $window.Top
        ClientWidth = $client.Right - $client.Left
        ClientHeight = $client.Bottom - $client.Top
        ClientOffsetX = $clientOrigin.X - $window.Left
        ClientOffsetY = $clientOrigin.Y - $window.Top
    }
}

function Test-HenkaAutomationRectOutsideVirtualScreen {
    param(
        [Parameter(Mandatory = $true)][int]$X,
        [Parameter(Mandatory = $true)][int]$Y,
        [Parameter(Mandatory = $true)][int]$Width,
        [Parameter(Mandatory = $true)][int]$Height
    )

    if ($Width -le 0 -or $Height -le 0) {
        return $false
    }

    [long]$screenLeft = [HenkaUiAutomationNative]::GetSystemMetrics(76)
    [long]$screenTop = [HenkaUiAutomationNative]::GetSystemMetrics(77)
    [long]$screenRight = $screenLeft +
        [HenkaUiAutomationNative]::GetSystemMetrics(78)
    [long]$screenBottom = $screenTop +
        [HenkaUiAutomationNative]::GetSystemMetrics(79)
    [long]$windowRight = [long]$X + [long]$Width
    [long]$windowBottom = [long]$Y + [long]$Height

    return ($windowRight -le $screenLeft -or
        [long]$X -ge $screenRight -or
        $windowBottom -le $screenTop -or
        [long]$Y -ge $screenBottom)
}

function Show-HenkaAutomationWindowOffscreen {
    param([Parameter(Mandatory = $true)][System.IntPtr]$Handle)

    if ($Handle -eq [IntPtr]::Zero) {
        throw "The Henka automation window handle is invalid."
    }

    $bounds = New-Object HenkaUiAutomationNative+RECT
    if (-not [HenkaUiAutomationNative]::GetWindowRect($Handle, [ref]$bounds)) {
        throw "The Henka automation window bounds could not be read before off-screen placement."
    }
    $width = $bounds.Right - $bounds.Left
    $height = $bounds.Bottom - $bounds.Top
    if ($width -le 0 -or $height -le 0) {
        throw "The Henka automation window has invalid bounds before off-screen placement."
    }

    [long]$virtualLeft = [HenkaUiAutomationNative]::GetSystemMetrics(76)
    [long]$virtualTop = [HenkaUiAutomationNative]::GetSystemMetrics(77)
    [long]$virtualWidth = [HenkaUiAutomationNative]::GetSystemMetrics(78)
    [long]$virtualHeight = [HenkaUiAutomationNative]::GetSystemMetrics(79)
    if ($virtualWidth -le 0 -or $virtualHeight -le 0) {
        throw "Windows did not report valid virtual-desktop bounds for background capture."
    }
    [long]$targetX = $virtualLeft + $virtualWidth + 64
    [long]$targetY = $virtualTop + 64
    if ($targetX -gt [int]::MaxValue -or $targetX -lt [int]::MinValue -or
        $targetY -gt [int]::MaxValue -or $targetY -lt [int]::MinValue) {
        throw "The off-screen capture position exceeded the supported native coordinate range."
    }

    $positionFlags = [uint32](0x0010 -bor 0x0004 -bor 0x0200) # NOACTIVATE | NOZORDER | NOOWNERZORDER
    if (-not [HenkaUiAutomationNative]::SetWindowPos(
            $Handle,
            [IntPtr]::Zero,
            [int]$targetX,
            [int]$targetY,
            $width,
            $height,
            $positionFlags)) {
        throw "The native capture window could not be moved outside the virtual desktop without activation."
    }

    # Show only after its complete frame has been moved beyond every monitor.
    [void][HenkaUiAutomationNative]::ShowWindowAsync($Handle, 4) # SW_SHOWNOACTIVATE
    $deadline = (Get-Date).AddSeconds(2)
    do {
        $bounds = New-Object HenkaUiAutomationNative+RECT
        if (-not [HenkaUiAutomationNative]::GetWindowRect($Handle, [ref]$bounds)) {
            throw "The native capture window bounds could not be read after off-screen placement."
        }
        $outside = Test-HenkaAutomationRectOutsideVirtualScreen `
            -X $bounds.Left `
            -Y $bounds.Top `
            -Width ($bounds.Right - $bounds.Left) `
            -Height ($bounds.Bottom - $bounds.Top)
        if ($outside -and
            [HenkaUiAutomationNative]::IsWindowVisible($Handle) -and
            -not [HenkaUiAutomationNative]::IsIconic($Handle)) {
            break
        }
        Start-Sleep -Milliseconds 25
    } while ((Get-Date) -lt $deadline)

    if (-not $outside -or
        -not [HenkaUiAutomationNative]::IsWindowVisible($Handle) -or
        [HenkaUiAutomationNative]::IsIconic($Handle)) {
        throw "The capture window did not become visible entirely outside the virtual desktop."
    }
    if ([HenkaUiAutomationNative]::GetForegroundWindow() -eq $Handle) {
        throw "The off-screen capture window unexpectedly acquired foreground focus."
    }

    return [pscustomobject]@{
        X = $bounds.Left
        Y = $bounds.Top
        Width = $bounds.Right - $bounds.Left
        Height = $bounds.Bottom - $bounds.Top
        VirtualDesktopLeft = $virtualLeft
        VirtualDesktopTop = $virtualTop
        VirtualDesktopWidth = $virtualWidth
        VirtualDesktopHeight = $virtualHeight
    }
}

function Set-HenkaAutomationWindowClientSize {
    param(
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][int]$Width,
        [Parameter(Mandatory = $true)][int]$Height,
        [switch]$BorderlessViewport
    )

    if ($Width -lt 640 -or $Height -lt 480 -or $Width -gt 4096 -or $Height -gt 2160) {
        throw "The requested Henka client size is outside the supported evidence bounds."
    }
    if ($BorderlessViewport) {
        if ($Width -ne [HenkaUiAutomationNative]::GetSystemMetrics(0) -or
            $Height -ne [HenkaUiAutomationNative]::GetSystemMetrics(1)) {
            throw "A borderless typography viewport must exactly match the current desktop dimensions."
        }
        if (-not [HenkaUiAutomationNative]::SetBorderlessDesktopViewportNoActivate(
                $Handle, $Width, $Height)) {
            throw "The Henka validation window could not enter a borderless desktop viewport without activation."
        }
        $borderlessGeometry = Get-HenkaAutomationWindowGeometry -Handle $Handle
        if ($borderlessGeometry.ClientWidth -ne $Width -or
            $borderlessGeometry.ClientHeight -ne $Height) {
            throw "The borderless Henka viewport reached client size $($borderlessGeometry.ClientWidth)x$($borderlessGeometry.ClientHeight), expected ${Width}x${Height}."
        }
        return $borderlessGeometry
    }

    $before = Get-HenkaAutomationWindowGeometry -Handle $Handle
    $outerWidth = $Width + ($before.Width - $before.ClientWidth)
    $outerHeight = $Height + ($before.Height - $before.ClientHeight)
    $flags = [uint32](0x0010 -bor 0x0004) # SWP_NOACTIVATE | SWP_NOZORDER
    if (-not [HenkaUiAutomationNative]::SetWindowPos(
            $Handle, [IntPtr]::Zero, $before.X, $before.Y,
            $outerWidth, $outerHeight, $flags)) {
        throw "The Henka window could not be resized without activation."
    }
    $deadline = (Get-Date).AddSeconds(5)
    do {
        $after = Get-HenkaAutomationWindowGeometry -Handle $Handle
        if ($after.ClientWidth -eq $Width -and $after.ClientHeight -eq $Height) {
            return $after
        }
        Start-Sleep -Milliseconds 50
    } while ((Get-Date) -lt $deadline)
    throw "The Henka client size did not reach the requested ${Width}x${Height}; actual client size is $($after.ClientWidth)x$($after.ClientHeight), desktop is $([HenkaUiAutomationNative]::GetSystemMetrics(0))x$([HenkaUiAutomationNative]::GetSystemMetrics(1))."
}

function Get-HenkaNativeAuthoringSourceRowGeometry {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [string]$Name,
        [string]$NamePrefix,
        [switch]$Latest
    )

    if ([string]::IsNullOrWhiteSpace($Name) -eq [string]::IsNullOrWhiteSpace($NamePrefix)) {
        throw 'Specify exactly one native authoring row name or name prefix.'
    }
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return $null
    }

    $nameExpression = if (-not [string]::IsNullOrWhiteSpace($Name)) {
        '(?<name>' + [Regex]::Escape($Name) + ')'
    }
    else {
        '(?<name>' + [Regex]::Escape($NamePrefix) + '[^\r\n]+?)'
    }
    $number = '-?(?:[0-9]+(?:\.[0-9]+)?|\.[0-9]+)'
    $pattern = '(?m)^Native authoring source row: name=' + $nameExpression +
        ' x=(?<x>' + $number + ') y=(?<y>' + $number +
        ') width=(?<width>' + $number + ') height=(?<height>' + $number + ')\.\r?$'
    $text = Read-HenkaSharedText -Path $Path
    $matches = [Regex]::Matches($text, $pattern)
    if ($matches.Count -eq 0) {
        return $null
    }
    $match = if ($Latest) { $matches[$matches.Count - 1] } else { $matches[0] }
    $culture = [Globalization.CultureInfo]::InvariantCulture
    return [pscustomobject]@{
        Name = $match.Groups['name'].Value
        X = [double]::Parse($match.Groups['x'].Value, $culture)
        Y = [double]::Parse($match.Groups['y'].Value, $culture)
        Width = [double]::Parse($match.Groups['width'].Value, $culture)
        Height = [double]::Parse($match.Groups['height'].Value, $culture)
    }
}

function New-HenkaDetachedBitmapFromFile {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [ValidateRange(1, 8192)][int]$MaxDimension = 8192,
        [ValidateRange(1, 16777216)][long]$MaxPixels = 16777216
    )

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "The captured image does not exist: $Path"
    }
    Add-Type -AssemblyName System.Drawing
    $source = $null
    $copy = $null
    $graphics = $null
    $published = $false
    try {
        $source = New-Object System.Drawing.Bitmap -ArgumentList $Path
        if ($source.Width -le 0 -or $source.Height -le 0 -or
            $source.Width -gt $MaxDimension -or $source.Height -gt $MaxDimension -or
            ([long]$source.Width * [long]$source.Height) -gt $MaxPixels) {
            throw "The captured image dimensions exceed the bounded bitmap contract."
        }

        # Bitmap.Clone can retain the source file handle even after disposing
        # the file-backed Bitmap. Draw into a newly allocated image so callers
        # can retire the temporary capture while keeping the returned pixels.
        $copy = New-Object System.Drawing.Bitmap -ArgumentList `
            $source.Width, `
            $source.Height, `
            ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $graphics = [System.Drawing.Graphics]::FromImage($copy)
        $graphics.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceCopy
        $graphics.DrawImageUnscaled($source, 0, 0)
        $graphics.Dispose()
        $graphics = $null
        $source.Dispose()
        $source = $null
        $published = $true
        return $copy
    }
    finally {
        if ($null -ne $graphics) {
            $graphics.Dispose()
        }
        if ($null -ne $source) {
            $source.Dispose()
        }
        if (-not $published -and $null -ne $copy) {
            $copy.Dispose()
        }
    }
}

function New-HenkaAutomationProductFramebufferBitmap {
    param(
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][System.Diagnostics.Process]$Process,
        [Parameter(Mandatory = $true)][string]$StdoutPath,
        [Parameter(Mandatory = $true)][string]$OutputDirectory,
        [Parameter(Mandatory = $true)][string]$RequestFile,
        [Parameter(Mandatory = $true)][string]$Description,
        [ValidateRange(1000, 60000)][int]$TimeoutMilliseconds = 10000
    )

    if ($Handle -eq [IntPtr]::Zero -or
        [HenkaUiAutomationNative]::GetForegroundWindow() -eq $Handle) {
        throw "$Description refused to capture an invalid or foreground Henka window."
    }
    if (-not (Test-Path -LiteralPath $StdoutPath -PathType Leaf) -or
        -not (Test-Path -LiteralPath $OutputDirectory -PathType Container)) {
        throw "$Description has no existing product capture log or output directory."
    }

    $outputFullPath = [System.IO.Path]::GetFullPath($OutputDirectory).TrimEnd([char[]]@([char]'\', [char]'/'))
    $requestFullPath = [System.IO.Path]::GetFullPath($RequestFile)
    $requestParent = [System.IO.Path]::GetDirectoryName($requestFullPath).TrimEnd([char[]]@([char]'\', [char]'/'))
    $outputParent = [System.IO.Path]::GetDirectoryName($outputFullPath).TrimEnd([char[]]@([char]'\', [char]'/'))
    $outputItem = Get-Item -LiteralPath $outputFullPath -Force -ErrorAction Stop
    if (($outputItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0 -or
        $requestParent -ine $outputParent -or
        (Test-Path -LiteralPath $requestFullPath)) {
        throw "$Description requires an ordinary capture directory and a fresh sibling request path."
    }

    $label = "ui" + [Guid]::NewGuid().ToString("N").Substring(0, 16)
    $requestTemporaryPath = $requestFullPath + "." + $label + ".tmp"
    try {
        [System.IO.File]::WriteAllText(
            $requestTemporaryPath,
            ($label + "`n"),
            (New-Object System.Text.UTF8Encoding($false)))
        [System.IO.File]::Move($requestTemporaryPath, $requestFullPath)
    }
    finally {
        if (Test-Path -LiteralPath $requestTemporaryPath -PathType Leaf) {
            Remove-Item -LiteralPath $requestTemporaryPath -Force -ErrorAction SilentlyContinue
        }
    }

    $requestPattern = 'HENKA_AUTOMATION_DIAGNOSTIC app_frame_capture status=requested sequence=(?<sequence>[1-9][0-9]*) label=' +
        [Regex]::Escape($label) + '(?:\r?$)'
    if (-not (Wait-FileContains `
            -Path $StdoutPath `
            -Pattern $requestPattern `
            -TimeoutMilliseconds $TimeoutMilliseconds)) {
        if ($Process.HasExited) {
            throw "$Description process exited before acknowledging its product framebuffer request."
        }
        throw "$Description was not acknowledged by the product framebuffer capture path."
    }
    $captureMatch = Get-LastLogRegexMatch -Path $StdoutPath -Pattern $requestPattern
    if ($null -eq $captureMatch) {
        throw "$Description has no matching product framebuffer sequence."
    }
    $sequence = [uint32]::Parse(
        $captureMatch.Groups['sequence'].Value,
        [Globalization.CultureInfo]::InvariantCulture)
    $framePath = Join-Path $outputFullPath ("frame-{0:D4}-{1}.bmp" -f $sequence, $label)
    $deadline = (Get-Date).AddMilliseconds($TimeoutMilliseconds)
    $previousLength = -1L
    $stableSamples = 0
    while ((Get-Date) -lt $deadline) {
        if ($Process.HasExited) {
            throw "$Description process exited before its product framebuffer was complete."
        }
        if (Test-Path -LiteralPath $framePath -PathType Leaf) {
            $currentLength = (Get-Item -LiteralPath $framePath -ErrorAction Stop).Length
            if ($currentLength -gt 54 -and $currentLength -eq $previousLength) {
                $stableSamples++
                if ($stableSamples -ge 2) {
                    break
                }
            }
            else {
                $stableSamples = 0
            }
            $previousLength = $currentLength
        }
        Start-Sleep -Milliseconds 75
    }
    if ($stableSamples -lt 2) {
        throw "$Description did not produce a complete product framebuffer image."
    }

    $bitmap = New-HenkaDetachedBitmapFromFile `
        -Path $framePath `
        -MaxDimension 8192 `
        -MaxPixels 16777216
    try {
        Remove-Item -LiteralPath $framePath -Force -ErrorAction Stop
    }
    catch {
        $bitmap.Dispose()
        throw
    }
    return $bitmap
}

function Get-HenkaAutomationScreenshotContentSummary {
    param(
        [Parameter(Mandatory = $true)][System.Drawing.Bitmap]$Bitmap,
        [int]$RegionX = 0,
        [int]$RegionY = 0,
        [int]$RegionWidth = 0,
        [int]$RegionHeight = 0,
        [ValidateRange(8, 512)][int]$MaximumSamplesPerAxis = 128
    )

    if ($Bitmap.Width -le 0 -or $Bitmap.Height -le 0) {
        throw 'A Henka automation screenshot must have positive dimensions.'
    }
    if ($RegionWidth -eq 0) { $RegionWidth = $Bitmap.Width - $RegionX }
    if ($RegionHeight -eq 0) { $RegionHeight = $Bitmap.Height - $RegionY }
    if ($RegionX -lt 0 -or $RegionY -lt 0 -or $RegionWidth -le 0 -or $RegionHeight -le 0 -or
        $RegionX -gt ($Bitmap.Width - $RegionWidth) -or
        $RegionY -gt ($Bitmap.Height - $RegionHeight)) {
        throw 'The Henka screenshot content region was outside the captured image.'
    }

    $stepX = [Math]::Max(1, [int][Math]::Ceiling($RegionWidth / $MaximumSamplesPerAxis))
    $stepY = [Math]::Max(1, [int][Math]::Ceiling($RegionHeight / $MaximumSamplesPerAxis))
    $colorCounts = [System.Collections.Generic.Dictionary[int, int]]::new()
    $sampleCount = 0
    for ($y = $RegionY; $y -lt ($RegionY + $RegionHeight); $y += $stepY) {
        for ($x = $RegionX; $x -lt ($RegionX + $RegionWidth); $x += $stepX) {
            $color = $Bitmap.GetPixel($x, $y).ToArgb()
            if ($colorCounts.ContainsKey($color)) {
                $colorCounts[$color] += 1
            }
            else {
                $colorCounts[$color] = 1
            }
            $sampleCount += 1
        }
    }

    $dominantCount = 0
    foreach ($count in $colorCounts.Values) {
        if ($count -gt $dominantCount) {
            $dominantCount = $count
        }
    }
    $nonDominantSamples = $sampleCount - $dominantCount
    $minimumNonDominantSamples = [Math]::Max(32, [int][Math]::Ceiling($sampleCount * 0.002))
    return [pscustomobject]@{
        SampleCount = $sampleCount
        RegionX = $RegionX
        RegionY = $RegionY
        RegionWidth = $RegionWidth
        RegionHeight = $RegionHeight
        DistinctColorCount = $colorCounts.Count
        NonDominantSamples = $nonDominantSamples
        MinimumNonDominantSamples = $minimumNonDominantSamples
        HasVisibleContent = ($colorCounts.Count -ge 4 -and
            $nonDominantSamples -ge $minimumNonDominantSamples)
    }
}

function Save-HenkaAutomationWindowScreenshot {
    param(
        [Parameter(Mandatory = $true)][System.IntPtr]$Handle,
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Description,
        [switch]$AllowHidden,
        [switch]$RequireVisibleContent
    )

    $isVisible = $Handle -ne [IntPtr]::Zero -and
        [HenkaUiAutomationNative]::IsWindowVisible($Handle)
    if ($Handle -eq [IntPtr]::Zero -or
        (-not $isVisible -and -not $AllowHidden) -or
        ($isVisible -and [HenkaUiAutomationNative]::IsIconic($Handle))) {
        throw "$Description requires a valid non-minimized Henka window in an allowed visibility state; no focus change was attempted."
    }
    Add-Type -AssemblyName System.Drawing
    $geometry = Get-HenkaAutomationWindowGeometry -Handle $Handle
    if ($geometry.Width -le 0 -or $geometry.Height -le 0) {
        throw "$Description has invalid window dimensions."
    }
    $parent = Split-Path -Parent $Path
    [System.IO.Directory]::CreateDirectory($parent) | Out-Null
    $bitmap = New-Object System.Drawing.Bitmap($geometry.Width, $geometry.Height)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $dc = $graphics.GetHdc()
        try {
            if (-not [HenkaUiAutomationNative]::PrintWindow($Handle, $dc, 2)) {
                throw "$Description could not be captured by background-safe PrintWindow."
            }
        }
        finally {
            $graphics.ReleaseHdc($dc) | Out-Null
        }
        if ($RequireVisibleContent) {
            $content = Get-HenkaAutomationScreenshotContentSummary `
                -Bitmap $bitmap `
                -RegionX $geometry.ClientOffsetX `
                -RegionY $geometry.ClientOffsetY `
                -RegionWidth $geometry.ClientWidth `
                -RegionHeight $geometry.ClientHeight
            if (-not $content.HasVisibleContent) {
                $contentMessage = ("{0} returned a blank or uniform capture; sampled={1}, distinct_colors={2}, " +
                    "non_dominant_samples={3}, minimum={4}.")
                throw ($contentMessage -f
                    $Description,
                    $content.SampleCount,
                    $content.DistinctColorCount,
                    $content.NonDominantSamples,
                    $content.MinimumNonDominantSamples)
            }
        }
        $bitmap.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
    }
    finally {
        $graphics.Dispose()
        $bitmap.Dispose()
    }
    $file = Get-Item -LiteralPath $Path -ErrorAction Stop
    if ($file.Length -le 0) {
        throw "$Description produced an empty screenshot: $Path"
    }
    return [pscustomobject]@{
        Path = $file.FullName
        Length = $file.Length
        Width = $geometry.Width
        Height = $geometry.Height
        ClientWidth = $geometry.ClientWidth
        ClientHeight = $geometry.ClientHeight
        ContentSummary = if ($RequireVisibleContent) { $content } else { $null }
    }
}

function Wait-FileContains {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Pattern,
        [int]$TimeoutMilliseconds = 5000
    )

    $deadline = (Get-Date).AddMilliseconds($TimeoutMilliseconds)
    while ((Get-Date) -lt $deadline) {
        if ((Test-Path -LiteralPath $Path) -and
            (Select-String -LiteralPath $Path -Pattern $Pattern -Quiet)) {
            return $true
        }
        Start-Sleep -Milliseconds 150
    }
    return $false
}

function Get-LastLogRegexMatch {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Pattern
    )

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return $null
    }

    $deadline = (Get-Date).AddSeconds(5)
    $lastReadError = $null
    do {
        $stream = $null
        $reader = $null
        try {
            $shareMode = [System.IO.FileShare](
                [int][System.IO.FileShare]::ReadWrite -bor
                [int][System.IO.FileShare]::Delete)
            $stream = [System.IO.FileStream]::new(
                $Path,
                [System.IO.FileMode]::Open,
                [System.IO.FileAccess]::Read,
                $shareMode)
            $reader = [System.IO.StreamReader]::new(
                $stream,
                [System.Text.Encoding]::UTF8,
                $true,
                4096,
                $false)
            $text = Normalize-HenkaLogLineEndings -Text $reader.ReadToEnd()
            $reader.Dispose()
            $reader = $null
            $stream = $null
            $lastReadError = $null

            $matches = [Regex]::Matches(
                $text,
                $Pattern,
                [System.Text.RegularExpressions.RegexOptions]::Multiline)
            if ($matches.Count -gt 0) {
                return $matches[$matches.Count - 1]
            }
        }
        catch [System.IO.IOException] {
            $lastReadError = $_.Exception
        }
        catch [System.UnauthorizedAccessException] {
            $lastReadError = $_.Exception
        }
        finally {
            if ($null -ne $reader) {
                $reader.Dispose()
            }
            elseif ($null -ne $stream) {
                $stream.Dispose()
            }
        }

        if ((Get-Date) -lt $deadline) {
            Start-Sleep -Milliseconds 100
        }
    } while ((Get-Date) -lt $deadline)

    if ($null -ne $lastReadError) {
        throw (
            "The live editor log could not be read with shared read access " +
            "within five seconds: " +
            $lastReadError.Message)
    }

    return $null
}


function Get-FileLengthSafe {
    param([Parameter(Mandatory = $true)][string]$Path)

    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        return 0L
    }

    return [System.IO.FileInfo]::new($Path).Length
}

function Normalize-HenkaLogLineEndings {
    param([Parameter(Mandatory = $true)][string]$Text)

    return $Text.Replace("`r`n", "`n").Replace("`r", "`n")
}

function Wait-FileContainsAfterOffset {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Pattern,
        [Parameter(Mandatory = $true)][long]$StartingOffset,
        [int]$TimeoutMilliseconds = 5000
    )

    $deadline = (Get-Date).AddMilliseconds($TimeoutMilliseconds)
    while ((Get-Date) -lt $deadline) {
        if (Test-Path -LiteralPath $Path -PathType Leaf) {
            $stream = $null
            $reader = $null
            try {
                $shareMode = [System.IO.FileShare](
                    [int][System.IO.FileShare]::ReadWrite -bor
                    [int][System.IO.FileShare]::Delete)
                $stream = [System.IO.FileStream]::new(
                    $Path,
                    [System.IO.FileMode]::Open,
                    [System.IO.FileAccess]::Read,
                    $shareMode)
                if ($stream.Length -gt $StartingOffset) {
                    $stream.Seek($StartingOffset, [System.IO.SeekOrigin]::Begin) | Out-Null
                    $reader = [System.IO.StreamReader]::new(
                        $stream,
                        [System.Text.Encoding]::UTF8,
                        $true,
                        4096,
                        $false)
                    $text = Normalize-HenkaLogLineEndings -Text $reader.ReadToEnd()
                    if ([Regex]::IsMatch(
                            $text,
                            $Pattern,
                            [System.Text.RegularExpressions.RegexOptions]::Multiline)) {
                        return $true
                    }
                }
            }
            catch [System.IO.IOException] {
                # The producer may be between writes; retry until the bounded deadline.
            }
            catch [System.UnauthorizedAccessException] {
                # The producer may be between writes; retry until the bounded deadline.
            }
            finally {
                if ($null -ne $reader) {
                    $reader.Dispose()
                }
                elseif ($null -ne $stream) {
                    $stream.Dispose()
                }
            }
        }

        Start-Sleep -Milliseconds 150
    }

    return $false
}

# Measured Details flow scroll receipts, emitted only by the actual product.
# Bounds may grow/shrink as native groups reflow. Do not infer progress from
# consumed input alone, or impose a fixed count of wheel events.
function Get-HenkaMeasuredDetailsScrollState {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][ValidateSet(-1, 1)][int]$Direction,
        [PSCustomObject]$Previous
    )
    $number = '[-0-9.]+'
    $pattern = '^HENKA_AUTOMATION_DIAGNOSTIC details-scroll frame=[0-9]+ point=\(' + $number + ',' + $number + '\) ' +
        'content=(?<content>' + $number + ') viewport=(?<viewport>' + $number + ') delta=(?<delta>' + $number + ') ' +
        'offset=(?<before>' + $number + ')->(?<after>' + $number + ') handled=(?<handled>[01]) authored=[01] document=[0-9]+$'
    $match = [Regex]::Match($Line.Trim(), $pattern)
    if (-not $match.Success -or $match.Groups['handled'].Value -ne '1') {
        throw 'Details scroll did not provide a handled native receipt.'
    }
    $culture = [Globalization.CultureInfo]::InvariantCulture
    $content = [double]::Parse($match.Groups['content'].Value, $culture)
    $viewport = [double]::Parse($match.Groups['viewport'].Value, $culture)
    $delta = [double]::Parse($match.Groups['delta'].Value, $culture)
    $before = [double]::Parse($match.Groups['before'].Value, $culture)
    $after = [double]::Parse($match.Groups['after'].Value, $culture)
    foreach ($value in @($content, $viewport, $delta, $before, $after)) {
        if ([double]::IsNaN($value) -or [double]::IsInfinity($value)) { throw 'Nonfinite Details scroll receipt.' }
    }
    $tolerance = 0.2 # product logs tenths of a pixel
    $maximum = [Math]::Max(0.0, $content - $viewport)
    if ($content -lt 0.0 -or $viewport -le 0.0 -or $before -lt 0.0 -or
        $after -lt 0.0 -or $after -gt $maximum + $tolerance -or
        $delta * $Direction -le 0.0) {
        throw 'Invalid Details scroll extent or direction.'
    }
    # A scroll-only seek must not reflow semantic rows or move its offset
    # outside consumed input. New selections/disclosures begin a new seek.
    if ($null -ne $Previous -and
        ([Math]::Abs($content - $Previous.Content) -gt $tolerance -or
         [Math]::Abs($viewport - $Previous.Viewport) -gt $tolerance -or
         [Math]::Abs($before - $Previous.After) -gt $tolerance)) {
        throw "Details scroll geometry changed without a semantic edit: previous content=$($Previous.Content) viewport=$($Previous.Viewport) after=$($Previous.After); current content=$content viewport=$viewport before=$before."
    }
    $advanced = ($after - $before) * $Direction -gt $tolerance
    $atBoundary = if ($Direction -gt 0) { $after -ge $maximum - $tolerance } else { $after -le $tolerance }
    if (-not $advanced -and -not $atBoundary) {
        throw 'Details scroll was consumed without advancing toward the measured boundary.'
    }
    return [PSCustomObject]@{ Content = $content; Viewport = $viewport; Maximum = $maximum;
        Before = $before; After = $after; Advanced = $advanced; AtBoundary = $atBoundary }
}

function ConvertFrom-HenkaAutomationDiagnosticFields {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string]$EventName,
        [Parameter(Mandatory = $true)][string[]]$FieldNames,
        [Parameter(Mandatory = $true)][string[]]$RequiredFieldNames
    )

    $prefix = 'HENKA_AUTOMATION_DIAGNOSTIC ' + $EventName + ' '
    if (-not $Line.StartsWith($prefix, [System.StringComparison]::Ordinal)) {
        return $null
    }

    $payload = $Line.Substring($prefix.Length).Trim()
    if ($payload.EndsWith('.')) {
        $payload = $payload.Substring(0, $payload.Length - 1).TrimEnd()
    }

    # Parse every key boundary, including fields this caller does not consume.
    # This lets producers add/reorder diagnostic fields without contaminating
    # the preceding free-form value (for example, an active scene name).
    $fieldMatches = [Regex]::Matches($payload, '(?<!\S)(?<name>[A-Za-z][A-Za-z0-9_]*)=')
    $values = @{}
    for ($fieldIndex = 0; $fieldIndex -lt $fieldMatches.Count; $fieldIndex++) {
        $fieldMatch = $fieldMatches[$fieldIndex]
        $fieldName = $fieldMatch.Groups['name'].Value
        if ($values.ContainsKey($fieldName)) {
            return $null
        }

        $valueStart = $fieldMatch.Index + $fieldMatch.Length
        $valueEnd = if ($fieldIndex + 1 -lt $fieldMatches.Count) {
            $fieldMatches[$fieldIndex + 1].Index
        }
        else {
            $payload.Length
        }
        $values[$fieldName] = $payload.Substring($valueStart, $valueEnd - $valueStart).Trim()
    }

    $recognizedValues = @{}
    foreach ($fieldName in $FieldNames) {
        if ($values.ContainsKey($fieldName)) {
            $recognizedValues[$fieldName] = $values[$fieldName]
        }
    }

    foreach ($fieldName in $RequiredFieldNames) {
        if ($FieldNames -notcontains $fieldName) {
            return $null
        }
        if (-not $recognizedValues.ContainsKey($fieldName) -or [string]::IsNullOrWhiteSpace([string]$recognizedValues[$fieldName])) {
            return $null
        }
    }
    return [pscustomobject]$recognizedValues
}

function ConvertFrom-HenkaAutomationInputRecordLine {
    param([Parameter(Mandatory = $true)][string]$Line)

    $fieldNames = @('record', 'type', 'button', 'release_consumed')
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'input' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or
        $fields.record -notmatch '^\d+$' -or
        $fields.release_consumed -notmatch '^[01]$' -or
        $fields.type -notmatch '^(move|button-down|button-up|wheel|key-down|key-up|text)$' -or
        $fields.button -notmatch '^(none|left|right|middle)$') {
        return $null
    }
    return $fields
}

# The receipt is confined to a single queued input and its next completed
# modeling layout. Neither earlier frames nor a later input can acknowledge it.
function Get-HenkaModelInputFrameReceipt {
    param(
        [Parameter(Mandatory = $true)][AllowEmptyString()][string]$Log,
        [Parameter(Mandatory = $true)][long]$Record,
        [Parameter(Mandatory = $true)][ValidateSet('move','button-down','button-up')][string]$Type,
        [Parameter(Mandatory = $true)][ValidateSet('none','left')][string]$Button,
        [Parameter(Mandatory = $true)][ValidateSet('0','1')][string]$ReleaseConsumed,
        [Parameter(Mandatory = $true)][long]$AfterFrame,
        [Parameter(Mandatory = $true)][string]$ModelFramePattern
    )
    $inputPattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC input record={0} type={1} button={2} release_consumed={3}\r?$' -f $Record,$Type,$Button,$ReleaseConsumed
    $inputAck = [regex]::Match($Log,$inputPattern)
    if (!$inputAck.Success) { return $null }
    $following = $Log.Substring($inputAck.Index + $inputAck.Length)
    $model = [regex]::Match($following,$ModelFramePattern)
    if (!$model.Success -or [long]$model.Groups[1].Value -le $AfterFrame) { return $null }
    if ($following.Substring(0,$model.Index) -match '(?m)^HENKA_AUTOMATION_DIAGNOSTIC input record=') {
        return $null
    }
    return [pscustomobject]@{Record=$Record;Frame=[long]$model.Groups[1].Value;Line=$model.Value}
}

function ConvertFrom-HenkaGameAuthoringPlayControlsLine {
    param([Parameter(Mandatory = $true)][string]$Line)

    $fieldNames = @(
        'available', 'entity_id', 'play_state', 'trigger_rect', 'play_rect')
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'game_authoring_play_controls' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or $fields.available -ne '1' -or
        $fields.entity_id -notmatch '^\d+$' -or
        $fields.play_state -notmatch '^\d+$') {
        return $null
    }
    return $fields
}

function ConvertFrom-HenkaGameAuthoringPhysicsDisclosureLine {
    param([Parameter(Mandatory = $true)][string]$Line)

    $fieldNames = @('available', 'entity_id', 'expanded', 'rect')
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'game_authoring_physics_disclosure' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or
        $fields.available -ne '1' -or
        $fields.entity_id -notmatch '^\d+$' -or
        $fields.expanded -notmatch '^[01]$') {
        return $null
    }
    return $fields
}

function ConvertFrom-HenkaScriptEditorPlayStateLine {
    param([Parameter(Mandatory = $true)][string]$Line)

    $fieldNames = @(
        'visible', 'entity', 'authoring_play_locked', 'editor_play_active',
        'dirty', 'asset_path')
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'script_editor_play_state' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or
        $fields.visible -ne '1' -or
        $fields.entity -notmatch '^\d+$' -or
        $fields.authoring_play_locked -notmatch '^[01]$' -or
        $fields.editor_play_active -notmatch '^[01]$' -or
        $fields.dirty -notmatch '^[01]$' -or
        $fields.asset_path.Length -lt 3 -or
        -not $fields.asset_path.StartsWith('"', [StringComparison]::Ordinal) -or
        -not $fields.asset_path.EndsWith('"', [StringComparison]::Ordinal)) {
        return $null
    }
    return [pscustomobject]@{
        Visible = [int]$fields.visible
        Entity = [UInt64]$fields.entity
        AuthoringPlayLocked = [int]$fields.authoring_play_locked
        EditorPlayActive = [int]$fields.editor_play_active
        Dirty = [int]$fields.dirty
        AssetPath = $fields.asset_path.Substring(1, $fields.asset_path.Length - 2)
    }
}

function ConvertFrom-HenkaClosePlaySaveLine {
    param([Parameter(Mandatory = $true)][string]$Line)

    $fieldNames = @(
        'result', 'play_stop_result', 'scene_dirty_query_result',
        'scene_dirty_state', 'play_locked_before', 'play_locked_after',
        'editor_play_active_before', 'editor_play_active_after')
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'scene_close_play_save' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or
        $fields.result -notmatch '^-?\d+$' -or
        $fields.play_stop_result -notmatch '^-?\d+$' -or
        $fields.scene_dirty_query_result -notmatch '^-?\d+$' -or
        $fields.scene_dirty_state -notmatch '^[012]$' -or
        $fields.play_locked_before -notmatch '^[01]$' -or
        $fields.play_locked_after -notmatch '^[01]$' -or
        $fields.editor_play_active_before -notmatch '^[01]$' -or
        $fields.editor_play_active_after -notmatch '^[01]$') {
        return $null
    }
    return $fields
}

function Get-HenkaAutomationClickConsumptionResult {
    param([Parameter(Mandatory = $true)][AllowEmptyCollection()][string[]]$Lines)

    $records = New-Object 'System.Collections.Generic.List[object]'
    foreach ($line in $Lines) {
        $record = ConvertFrom-HenkaAutomationInputRecordLine -Line $line
        if ($null -ne $record) {
            $records.Add($record)
            if ($records.Count -gt 128) {
                $records.RemoveAt(0)
            }
        }
    }

    for ($upIndex = $records.Count - 1; $upIndex -ge 2; --$upIndex) {
        $up = $records[$upIndex]
        if ($up.type -ne 'button-up' -or $up.button -ne 'left' -or
            $up.release_consumed -ne '1') {
            continue
        }
        $down = $records[$upIndex - 1]
        $move = $records[$upIndex - 2]
        if ($down.type -ne 'button-down' -or $down.button -ne 'left' -or
            $down.release_consumed -ne '0' -or $move.type -ne 'move' -or
            $move.button -ne 'none' -or $move.release_consumed -ne '0') {
            continue
        }
        $moveSequence = [uint64]$move.record
        $downSequence = [uint64]$down.record
        $upSequence = [uint64]$up.record
        if ($downSequence -ne ($moveSequence + 1) -or
            $upSequence -ne ($downSequence + 1)) {
            continue
        }
        return [pscustomobject]@{
            Consumed = $true
            MoveRecord = [string]$move.record
            DownRecord = [string]$down.record
            UpRecord = [string]$up.record
            Reason = 'contiguous move/down/up with consumed left-button release'
        }
    }

    $reason = if ($records.Count -eq 0) {
        'no valid input records were observed'
    } elseif (@($records | Where-Object {
                $_.type -eq 'button-up' -and $_.button -eq 'left' -and
                $_.release_consumed -eq '0'
            }).Count -gt 0) {
        'the left-button release was not consumed'
    } elseif (@($records | Where-Object {
                $_.type -eq 'button-up' -and $_.button -eq 'left'
            }).Count -eq 0) {
        'no left-button release record was observed'
    } else {
        'no contiguous monotonic move/down/up sequence was observed'
    }
    return [pscustomobject]@{
        Consumed = $false
        MoveRecord = ''
        DownRecord = ''
        UpRecord = ''
        Reason = $reason
    }
}

function Wait-HenkaAutomationClickConsumedAfterOffset {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][long]$StartingOffset,
        [ValidateRange(1, 30000)][int]$TimeoutMilliseconds = 5000
    )

    $deadline = [DateTime]::UtcNow.AddMilliseconds($TimeoutMilliseconds)
    $lastResult = Get-HenkaAutomationClickConsumptionResult -Lines @()
    do {
        $stream = $null
        $reader = $null
        try {
            $stream = [System.IO.File]::Open(
                $Path,
                [System.IO.FileMode]::Open,
                [System.IO.FileAccess]::Read,
                [System.IO.FileShare]::ReadWrite)
            if ($stream.Length -lt $StartingOffset) {
                return [pscustomobject]@{
                    Consumed = $false
                    MoveRecord = ''
                    DownRecord = ''
                    UpRecord = ''
                    Reason = 'the captured log was truncated after the interaction boundary'
                }
            }
            $stream.Seek($StartingOffset, [System.IO.SeekOrigin]::Begin) | Out-Null
            $reader = [System.IO.StreamReader]::new(
                $stream, [System.Text.Encoding]::UTF8, $true, 4096, $true)
            $text = $reader.ReadToEnd()
            $lines = @($text -split '\r?\n' | Where-Object { $_.Length -gt 0 })
            $lastResult = Get-HenkaAutomationClickConsumptionResult -Lines $lines
        }
        finally {
            if ($null -ne $reader) { $reader.Dispose() }
            if ($null -ne $stream) { $stream.Dispose() }
        }
        if ($lastResult.Consumed -or [DateTime]::UtcNow -ge $deadline) {
            return $lastResult
        }
        Start-Sleep -Milliseconds 25
    } while ($true)
}

function ConvertTo-HenkaAutomationRegexResult {
    param(
        [Parameter(Mandatory = $true)][pscustomobject]$Fields,
        [Parameter(Mandatory = $true)][string]$Line
    )

    $groups = @{
        '0' = [pscustomobject]@{ Value = $Line }
    }
    foreach ($property in $Fields.PSObject.Properties) {
        $groups[$property.Name] = [pscustomobject]@{
            Value = [string]$property.Value
        }
    }
    # Keep structured fields as well as the legacy Groups adapter so callers
    # compare authoritative state by name rather than parsing diagnostic order.
    return [pscustomobject]@{
        Fields = $Fields
        Groups = $groups
        Value = $Line
        Success = $true
    }
}

function ConvertTo-HenkaAutomationGeometryResult {
    param(
        [Parameter(Mandatory = $true)][pscustomobject]$Fields,
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][string[]]$RectangleMappings
    )

    $result = ConvertTo-HenkaAutomationRegexResult -Fields $Fields -Line $Line
    foreach ($mapping in $RectangleMappings) {
        $parts = $mapping.Split('=')
        if ($parts.Count -ne 2 -or -not $Fields.PSObject.Properties[$parts[0]]) {
            return $null
        }
        $coordinates = ([string]$Fields.($parts[0])).Split(',')
        if ($coordinates.Count -ne 4) {
            return $null
        }
        foreach ($index in 0..3) {
            $suffix = @('x', 'y', 'width', 'height')[$index]
            $result.Groups[$parts[1] + '_' + $suffix] = [pscustomobject]@{
                Value = $coordinates[$index]
            }
        }
    }
    return $result
}

function ConvertFrom-HenkaAutomationGeometryRectangle {
    param(
        [Parameter(Mandatory = $true)][object]$Geometry,
        [Parameter(Mandatory = $true)][string]$Prefix
    )

    if ($null -eq $Geometry -or $null -eq $Geometry.Groups) {
        return $null
    }

    $values = @()
    foreach ($suffix in @('x', 'y', 'width', 'height')) {
        $group = $Geometry.Groups["${Prefix}_$suffix"]
        if ($null -eq $group -or $null -eq $group.Value) {
            return $null
        }
        try {
            $number = Convert-HenkaAutomationNumber -Value ([string]$group.Value)
        }
        catch {
            return $null
        }
        if ([double]::IsNaN($number) -or [double]::IsInfinity($number)) {
            return $null
        }
        $values += $number
    }

    return [pscustomobject]@{
        X = $values[0]
        Y = $values[1]
        Width = $values[2]
        Height = $values[3]
    }
}

function Convert-HenkaAutomationNumber {
    param([Parameter(Mandatory = $true)][string]$Value)

    return [double]::Parse(
        $Value,
        [System.Globalization.CultureInfo]::InvariantCulture)
}

function ConvertFrom-HenkaSceneNameControlsLine {
    param([Parameter(Mandatory = $true)][string]$Line)

    $fieldNames = @('available', 'label_rect', 'field_rect', 'rename_rect')
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'scene_name_controls' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or $fields.available -ne '1') {
        return $null
    }
    return $fields
}

function ConvertFrom-HenkaSceneDocumentActionControlsLine {
    param([Parameter(Mandatory = $true)][string]$Line)

    $fieldNames = @(
        'visible', 'document_object_count', 'selection_present',
        'relative_path_empty', 'selected_entity', 'save_rect', 'save_as_rect', 'reload_rect',
        'new_scene_rect', 'open_scene_rect', 'move_scene_rect',
        'duplicate_scene_rect', 'active_path')
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'scene_document_action_controls' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or $fields.visible -ne '1') {
        return $null
    }
    return $fields
}

function Test-HenkaSceneDeleteActiveTargetSeparation {
    param(
        [Parameter(Mandatory = $true)][AllowEmptyString()][string]$ActiveRelativePath,
        [Parameter(Mandatory = $true)][AllowEmptyString()][string]$TargetRelativePath,
        [Parameter(Mandatory = $true)][AllowEmptyCollection()][string[]]$KnownScenePaths
    )

    if ([string]::IsNullOrWhiteSpace($ActiveRelativePath) -or
        [string]::IsNullOrWhiteSpace($TargetRelativePath)) {
        return $false
    }

    $activePath = $ActiveRelativePath.Replace([char]92, [char]47)
    $targetPath = $TargetRelativePath.Replace([char]92, [char]47)
    $activeIsKnown = $false
    $targetIsKnown = $false
    foreach ($knownPath in $KnownScenePaths) {
        $normalizedKnownPath = ([string]$knownPath).Replace([char]92, [char]47)
        if ([string]::Equals(
                $normalizedKnownPath,
                $activePath,
                [System.StringComparison]::OrdinalIgnoreCase)) {
            $activeIsKnown = $true
        }
        if ([string]::Equals(
                $normalizedKnownPath,
                $targetPath,
                [System.StringComparison]::OrdinalIgnoreCase)) {
            $targetIsKnown = $true
        }
    }

    return $activeIsKnown -and $targetIsKnown -and
        -not [string]::Equals(
            $activePath,
            $targetPath,
            [System.StringComparison]::OrdinalIgnoreCase)
}

function ConvertFrom-HenkaScenePathEditorControlsLine {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][ValidateSet('open', 'save_as', 'move', 'duplicate')][string]$Mode
    )

    $fieldNames = @(
        'visible', 'mode', 'path_rect', 'confirm_rect', 'cancel_rect',
        'startup_rect', 'relative_path_empty', 'relative_path',
        'source_selected', 'source_path', 'catalog_count', 'catalog_page',
        'catalog_page_count', 'catalog_result', 'catalog_stale',
        'refresh_rect', 'delete_rect', 'row0_rect', 'row0_path', 'row1_rect', 'row1_path',
        'row2_rect', 'row2_path', 'previous_rect', 'page_rect', 'next_rect')
    $requiredFieldNames = @(
        'visible', 'mode', 'path_rect', 'confirm_rect', 'cancel_rect',
        'relative_path_empty')
    if ($Mode -eq 'open') {
        $requiredFieldNames += @('startup_rect', 'delete_rect')
    }
    if ($Mode -in @('move', 'duplicate')) {
        $requiredFieldNames += 'source_selected'
    }
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'scene_path_editor_controls' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $requiredFieldNames
    if ($null -eq $fields -or $fields.visible -ne '1' -or
        $fields.mode -ne $Mode) {
        return $null
    }
    if ($Mode -in @('move', 'duplicate') -and
        (($fields.source_selected -ne '0' -and
            $fields.source_selected -ne '1') -or
            $null -eq $fields.PSObject.Properties['source_path'] -or
            ($fields.source_selected -eq '1' -and
                [string]::IsNullOrWhiteSpace($fields.source_path)))) {
        return $null
    }
    return $fields
}

function ConvertFrom-HenkaSceneDeleteConfirmationLine {
    param([Parameter(Mandatory = $true)][string]$Line)

    $fieldNames = @(
        'active', 'target', 'confirm_available', 'path_lines',
        'panel', 'confirm', 'keep', 'viewport', 'selected_entity')
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'scene_delete_confirmation' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or $fields.active -ne '1' -or
        [string]::IsNullOrWhiteSpace([string]$fields.target) -or
        $fields.confirm_available -notin @('0', '1') -or
        $fields.path_lines -notmatch '^\d+$' -or
        $fields.selected_entity -notmatch '^\d+$') {
        return $null
    }

    $geometry = ConvertTo-HenkaAutomationGeometryResult `
        -Fields $fields `
        -Line $Line `
        -RectangleMappings @(
            'panel=panel', 'confirm=confirm', 'keep=keep', 'viewport=viewport')
    if ($null -eq $geometry) { return $null }
    $rectangles = @{}
    foreach ($name in @('panel', 'confirm', 'keep', 'viewport')) {
        $coordinates = @(
            (Convert-HenkaAutomationNumber $geometry.Groups["${name}_x"].Value),
            (Convert-HenkaAutomationNumber $geometry.Groups["${name}_y"].Value),
            (Convert-HenkaAutomationNumber $geometry.Groups["${name}_width"].Value),
            (Convert-HenkaAutomationNumber $geometry.Groups["${name}_height"].Value))
        foreach ($coordinate in $coordinates) {
            if ([double]::IsNaN($coordinate) -or [double]::IsInfinity($coordinate)) {
                return $null
            }
        }
        $rectangles[$name] = [pscustomobject]@{
            X = $coordinates[0]
            Y = $coordinates[1]
            Width = $coordinates[2]
            Height = $coordinates[3]
        }
    }

    $panel = $rectangles['panel']
    $keep = $rectangles['keep']
    $confirm = $rectangles['confirm']
    $viewport = $rectangles['viewport']
    if ($panel.Width -le 0.0 -or $panel.Height -le 0.0 -or
        $viewport.Width -le 0.0 -or $viewport.Height -le 0.0 -or
        $keep.Width -le 0.0 -or $keep.Height -le 0.0 -or
        $keep.X -lt $panel.X -or $keep.Y -lt $panel.Y -or
        ($keep.X + $keep.Width) -gt ($panel.X + $panel.Width) -or
        ($keep.Y + $keep.Height) -gt ($panel.Y + $panel.Height)) {
        return $null
    }
    if ($fields.confirm_available -eq '1' -and
        ($confirm.Width -le 0.0 -or $confirm.Height -le 0.0 -or
         $confirm.X -lt $panel.X -or $confirm.Y -lt $panel.Y -or
         ($confirm.X + $confirm.Width) -gt ($panel.X + $panel.Width) -or
         ($confirm.Y + $confirm.Height) -gt ($panel.Y + $panel.Height))) {
        return $null
    }

    return [pscustomobject]@{
        Target = [string]$fields.target
        ConfirmAvailable = [int]$fields.confirm_available
        PathLines = [int]$fields.path_lines
        SelectedEntity = [string]$fields.selected_entity
        Panel = $panel
        Confirm = $confirm
        Keep = $keep
        Viewport = $viewport
        Line = $Line
    }
}

function ConvertFrom-HenkaSceneDeleteModalInputLine {
    param([Parameter(Mandatory = $true)][string]$Line)

    $fieldNames = @(
        'frame', 'active_before', 'active_after',
        'left_pressed', 'left_released', 'selected_entity')
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'scene_delete_modal_input' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or
        $fields.frame -notmatch '^\d+$' -or
        $fields.active_before -ne '1' -or
        $fields.active_after -notin @('0', '1') -or
        $fields.left_pressed -notin @('0', '1') -or
        $fields.left_released -notin @('0', '1') -or
        ($fields.left_pressed -eq '0' -and $fields.left_released -eq '0') -or
        $fields.selected_entity -notmatch '^\d+$') {
        return $null
    }

    return [pscustomobject]@{
        Frame = [System.UInt64]::Parse($fields.frame)
        ActiveAfter = [int]$fields.active_after
        LeftPressed = [int]$fields.left_pressed
        LeftReleased = [int]$fields.left_released
        SelectedEntity = [string]$fields.selected_entity
        Line = $Line
    }
}

function New-HenkaScenePathEditorStatePattern {
    param(
        [Parameter(Mandatory = $true)]
        [ValidateSet('open', 'save_as', 'move', 'duplicate')]
        [string]$Mode,
        [Parameter(Mandatory = $true)]
        [AllowEmptyString()]
        [string]$RelativePath
    )

    $pathIsEmpty = [string]::IsNullOrEmpty($RelativePath)
    $pathState = if ($pathIsEmpty) {
        '<empty>'
    }
    else {
        [Regex]::Escape($RelativePath)
    }
    $emptyState = if ($pathIsEmpty) { '1' } else { '0' }
    return 'scene_path_editor_controls (?=[^\r\n]*\bvisible=1(?:\s|$))' +
        '(?=[^\r\n]*\bmode=' + [Regex]::Escape($Mode) + '(?:\s|$))' +
        '(?=[^\r\n]*\brelative_path_empty=' + $emptyState + '(?:\s|$))' +
        '(?=[^\r\n]*\brelative_path=' + $pathState + '(?:\s|$))' +
        '(?=[^\r\n]*\bcatalog_count=\d+(?:\s|$))[^\r\n]*'
}

function ConvertFrom-HenkaSceneTransitionControlsLine {
    param(
        [Parameter(Mandatory = $true)][string]$Line,
        [Parameter(Mandatory = $true)][ValidateSet('scene_transition_dialog', 'scene_transition_save_as', 'scene_transition_save_as_bounds')][string]$EventName,
        [Parameter(Mandatory = $true)][ValidateSet('new', 'reload', 'open', 'close')][string]$Action
    )

    $fieldNames = switch ($EventName) {
        'scene_transition_dialog' {
            @(
                'available', 'action', 'scene_dirty', 'script_dirty', 'transform_dirty', 'scene_dirty_query_result',
                'terrain_dirty_query_result', 'terrain_dirty_regions',
                'content_width', 'content_height', 'active_name', 'active_path',
                'object_count', 'selected_entity', 'save_x', 'save_y',
                'save_width', 'save_height', 'discard_x', 'discard_y',
                'discard_width', 'discard_height', 'cancel_x', 'cancel_y',
                'cancel_width', 'cancel_height')
        }
        'scene_transition_save_as' {
            @(
                'available', 'action', 'path_x', 'path_y', 'path_width',
                'path_height', 'save_x', 'save_y', 'save_width', 'save_height',
                'cancel_x', 'cancel_y', 'cancel_width', 'cancel_height')
        }
        'scene_transition_save_as_bounds' {
            @('available', 'action', 'content_width', 'content_height')
        }
    }
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName $EventName `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or $fields.available -ne '1' -or
        $fields.action -ne $Action) {
        return $null
    }
    return $fields
}

function ConvertFrom-HenkaTerrainEditStateLine {
    param([Parameter(Mandatory = $true)][string]$Line)

    $fieldNames = @(
        'result', 'content_hash_before_valid', 'content_hash_before',
        'content_hash_after_valid', 'content_hash_after', 'world_stats_valid',
        'dirty_regions')
    return ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'terrain_edit_state' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
}

function ConvertFrom-HenkaTerrainSceneReloadLine {
    param([Parameter(Mandatory = $true)][string]$Line)

    $fieldNames = @(
        'action', 'result', 'operation_result', 'failure_stage',
        'dirty_regions_before', 'restored_regions', 'dirty_regions_after',
        'rollback_attempted', 'rollback_succeeded',
        'content_hash_before_valid', 'content_hash_before',
        'content_hash_after_valid', 'content_hash_after')
    $fields = ConvertFrom-HenkaAutomationDiagnosticFields `
        -Line $Line `
        -EventName 'terrain_scene_reload' `
        -FieldNames $fieldNames `
        -RequiredFieldNames $fieldNames
    if ($null -eq $fields -or $fields.action -ne 'reload_discard') {
        return $null
    }
    return $fields
}

function ConvertFrom-HenkaSceneTransitionDecisionLine {
    param([Parameter(Mandatory = $true)][string]$Line)
    $fieldNames = @('action','choice','scene_retained','scene_dirty','script_dirty','transform_dirty','terrain_dirty_regions','active_name','active_path','object_count','selected_entity','terrain_active','script_entity','authoring_play_locked','editor_play_active','script_asset_path')
    $requiredFieldNames = @('action','choice','scene_retained','scene_dirty','script_dirty','transform_dirty','terrain_dirty_regions','active_name','active_path','object_count','selected_entity','terrain_active')
    $values = ConvertFrom-HenkaAutomationDiagnosticFields -Line $Line -EventName 'scene_transition_decision' -FieldNames $fieldNames -RequiredFieldNames $requiredFieldNames
    if ($null -eq $values) { return $null }
    $scriptEntity = $null
    $authoringPlayLocked = $null
    $editorPlayActive = $null
    $scriptAssetPath = $null
    if ($values.PSObject.Properties.Name -contains 'script_entity') {
        $scriptEntity = $values.script_entity
    }
    if ($values.PSObject.Properties.Name -contains 'authoring_play_locked') {
        $authoringPlayLocked = $values.authoring_play_locked
    }
    if ($values.PSObject.Properties.Name -contains 'editor_play_active') {
        $editorPlayActive = $values.editor_play_active
    }
    if ($values.PSObject.Properties.Name -contains 'script_asset_path') {
        $scriptAssetPath = ([string]$values.script_asset_path).Trim('"')
    }
    return [pscustomobject]@{
        Action = $values.action
        Choice = $values.choice
        SceneRetained = $values.scene_retained
        SceneDirty = $values.scene_dirty
        ScriptDirty = $values.script_dirty
        TransformDirty = $values.transform_dirty
        TerrainDirtyRegions = $values.terrain_dirty_regions
        ActiveName = $values.active_name
        ActivePath = $values.active_path
        ObjectCount = $values.object_count
        SelectedEntity = $values.selected_entity
        TerrainActive = $values.terrain_active
        ScriptEntity = $scriptEntity
        AuthoringPlayLocked = $authoringPlayLocked
        EditorPlayActive = $editorPlayActive
        ScriptAssetPath = $scriptAssetPath
    }
}

function ConvertFrom-HenkaSceneOpenAttemptLine {
    param([Parameter(Mandatory = $true)][string]$Line)
    $fieldNames = @('action','result','relative_path_empty','active_name','active_relative_path','active_document_object_count','selection_present','selected_entity')
    $values = ConvertFrom-HenkaAutomationDiagnosticFields -Line $Line -EventName 'scene_document_persistence' -FieldNames $fieldNames -RequiredFieldNames $fieldNames
    if ($null -eq $values -or $values.action -ne 'scene_open_attempt') { return $null }
    return [pscustomobject]@{
        Result = $values.result
        RelativePathEmpty = $values.relative_path_empty
        ActiveName = $values.active_name
        ActiveRelativePath = $values.active_relative_path
        ActiveDocumentObjectCount = $values.active_document_object_count
        SelectionPresent = $values.selection_present
        SelectedEntity = $values.selected_entity
    }
}

function ConvertFrom-HenkaSceneTransitionResultLine {
    param([Parameter(Mandatory = $true)][string]$Line)
    $fieldNames = @('action','result','active_name','active_path','object_count','selected_entity')
    $values = ConvertFrom-HenkaAutomationDiagnosticFields -Line $Line -EventName 'scene_transition_result' -FieldNames $fieldNames -RequiredFieldNames $fieldNames
    if ($null -eq $values) { return $null }
    return [pscustomobject]@{
        Action = $values.action
        Result = $values.result
        ActiveName = $values.active_name
        ActivePath = $values.active_path
        ObjectCount = $values.object_count
        SelectedEntity = $values.selected_entity
    }
}

function ConvertFrom-HenkaSceneTransitionTerrainSaveLine {
    param([Parameter(Mandatory = $true)][string]$Line)
    $fieldNames = @('result','dirty_before','saved','dirty_after')
    $values = ConvertFrom-HenkaAutomationDiagnosticFields -Line $Line -EventName 'scene_transition_terrain_save' -FieldNames $fieldNames -RequiredFieldNames $fieldNames
    if ($null -eq $values) { return $null }
    return [pscustomobject]@{
        Result = $values.result
        DirtyBefore = $values.dirty_before
        Saved = $values.saved
        DirtyAfter = $values.dirty_after
    }
}

function ConvertFrom-HenkaSceneTransitionScriptSaveLine {
    param([Parameter(Mandatory = $true)][string]$Line)
    $fieldNames = @('action','result','dirty_before','dirty_after','path_available')
    $values = ConvertFrom-HenkaAutomationDiagnosticFields -Line $Line -EventName 'scene_transition_script_save' -FieldNames $fieldNames -RequiredFieldNames $fieldNames
    if ($null -eq $values -or
        $values.action -notmatch '^(?:new|open|reload|close)$' -or
        $values.result -notmatch '^-?\d+$' -or
        $values.dirty_before -notmatch '^[01]$' -or
        $values.dirty_after -notmatch '^[01]$' -or
        $values.path_available -notmatch '^[01]$') { return $null }
    return [pscustomobject]@{
        Action = $values.action
        Result = $values.result
        DirtyBefore = $values.dirty_before
        DirtyAfter = $values.dirty_after
        PathAvailable = $values.path_available
    }
}

function ConvertFrom-HenkaSceneOpenedLine {
    param([Parameter(Mandatory = $true)][string]$Line)
    $fieldNames = @('action','name','relative_path','relative_path_empty','document_object_count')
    $values = ConvertFrom-HenkaAutomationDiagnosticFields -Line $Line -EventName 'scene_document_persistence' -FieldNames $fieldNames -RequiredFieldNames $fieldNames
    if ($null -eq $values -or $values.action -ne 'scene_opened') { return $null }
    return [pscustomobject]@{
        Action = $values.action
        Name = $values.name
        RelativePath = $values.relative_path
        RelativePathEmpty = $values.relative_path_empty
        DocumentObjectCount = $values.document_object_count
    }
}

function Assert-HenkaStructuredState {
    param(
        [Parameter(Mandatory = $true)][string]$Description,
        [Parameter()][AllowNull()][object]$Actual,
        [Parameter(Mandatory = $true)][System.Collections.IDictionary]$Expected,
        [ValidateSet('PRODUCT_STATE_MISMATCH','TEST_PRECONDITION_UNMET')][string]$MismatchClassification = 'PRODUCT_STATE_MISMATCH'
    )

    if ($Expected.Count -eq 0) {
        throw "[HENKA_VALIDATION_CLASS=HARNESS_CONTRACT_INVALID] $Description did not declare any expected state fields."
    }
    if ($null -eq $Actual) {
        throw "[HENKA_VALIDATION_CLASS=UNCLASSIFIED_OBSERVATION_GAP] $Description had no structured actual state to compare."
    }

    foreach ($fieldName in @($Expected.Keys | Sort-Object)) {
        $actualProperty = $Actual.PSObject.Properties[$fieldName]
        if ($null -eq $actualProperty) {
            throw "[HENKA_VALIDATION_CLASS=UNCLASSIFIED_OBSERVATION_GAP] $Description omitted required state field '$fieldName'; product reporting versus checker contract remains unresolved."
        }

        $expectedValue = if ($null -eq $Expected[$fieldName]) { '<null>' } else { [Convert]::ToString($Expected[$fieldName], [Globalization.CultureInfo]::InvariantCulture) }
        $actualValue = if ($null -eq $actualProperty.Value) { '<null>' } else { [Convert]::ToString($actualProperty.Value, [Globalization.CultureInfo]::InvariantCulture) }
        if (-not [string]::Equals($actualValue, $expectedValue, [System.StringComparison]::Ordinal)) {
            throw "[HENKA_VALIDATION_CLASS=$MismatchClassification] $Description field '$fieldName' expected '$expectedValue', product reported '$actualValue'."
        }
    }

    return $true
}

function Get-HenkaSceneTransitionDecisionAfterOffset {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][ValidateSet('new', 'reload', 'open', 'close')][string]$Action,
        [Parameter(Mandatory = $true)][ValidateSet('save', 'discard', 'cancel')][string]$Choice,
        [Parameter(Mandatory = $true)][long]$StartingOffset,
        [int]$TimeoutMilliseconds = 10000
    )

    $actionChoicePattern = '^HENKA_AUTOMATION_DIAGNOSTIC scene_transition_decision (?=.*(?<!\S)action=' +
        [Regex]::Escape($Action) + '(?=\s|$))(?=.*(?<!\S)choice=' +
        [Regex]::Escape($Choice) + '(?=\s|$))[^\r\n]*$'
    if (-not (Wait-FileContainsAfterOffset -Path $Path -Pattern $actionChoicePattern -StartingOffset $StartingOffset -TimeoutMilliseconds $TimeoutMilliseconds)) {
        return $null
    }

    $decisionMatch = Get-LastLogRegexMatch -Path $Path -Pattern $actionChoicePattern
    if ($null -eq $decisionMatch) {
        return $null
    }

    return ConvertFrom-HenkaSceneTransitionDecisionLine -Line $decisionMatch.Value
}

function Get-HenkaSceneOpenAttemptAfterOffset {
    param([Parameter(Mandatory = $true)][string]$Path, [Parameter(Mandatory = $true)][long]$StartingOffset, [int]$TimeoutMilliseconds = 10000)
    $attemptPattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_document_persistence (?=[^\r\n]*(?<!\S)action=scene_open_attempt(?=\s|\.))[^\r\n]*$'
    if (-not (Wait-FileContainsAfterOffset -Path $Path -Pattern $attemptPattern -StartingOffset $StartingOffset -TimeoutMilliseconds $TimeoutMilliseconds)) { return $null }
    $attemptMatch = Get-LastLogRegexMatch -Path $Path -Pattern $attemptPattern
    if ($null -eq $attemptMatch) { return $null }
    return ConvertFrom-HenkaSceneOpenAttemptLine -Line $attemptMatch.Value
}

function Get-HenkaSceneOpenedAfterOffset {
    param([Parameter(Mandatory = $true)][string]$Path, [Parameter(Mandatory = $true)][long]$StartingOffset, [int]$TimeoutMilliseconds = 10000)
    $openedPattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_document_persistence (?=[^\r\n]*(?<!\S)action=scene_opened(?=\s|\.))[^\r\n]*$'
    if (-not (Wait-FileContainsAfterOffset -Path $Path -Pattern $openedPattern -StartingOffset $StartingOffset -TimeoutMilliseconds $TimeoutMilliseconds)) { return $null }
    $openedMatch = Get-LastLogRegexMatch -Path $Path -Pattern $openedPattern
    if ($null -eq $openedMatch) { return $null }
    return ConvertFrom-HenkaSceneOpenedLine -Line $openedMatch.Value
}

function Get-HenkaSceneTransitionResultAfterOffset {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][ValidateSet('new','reload','open','close')][string]$Action,
        [Parameter(Mandatory = $true)][long]$StartingOffset,
        [int]$TimeoutMilliseconds = 10000
    )
    $resultPattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_transition_result (?=[^\r\n]*(?<!\S)action=' + [Regex]::Escape($Action) + '(?=\s|\.))[^\r\n]*$'
    if (-not (Wait-FileContainsAfterOffset -Path $Path -Pattern $resultPattern -StartingOffset $StartingOffset -TimeoutMilliseconds $TimeoutMilliseconds)) { return $null }
    $resultMatch = Get-LastLogRegexMatch -Path $Path -Pattern $resultPattern
    if ($null -eq $resultMatch) { return $null }
    return ConvertFrom-HenkaSceneTransitionResultLine -Line $resultMatch.Value
}

function Get-HenkaSceneTransitionTerrainSaveAfterOffset {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][long]$StartingOffset,
        [int]$TimeoutMilliseconds = 10000
    )
    $savePattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC scene_transition_terrain_save [^\r\n]*$'
    if (-not (Wait-FileContainsAfterOffset -Path $Path -Pattern $savePattern -StartingOffset $StartingOffset -TimeoutMilliseconds $TimeoutMilliseconds)) { return $null }
    $saveMatch = Get-LastLogRegexMatch -Path $Path -Pattern $savePattern
    if ($null -eq $saveMatch) { return $null }
    return ConvertFrom-HenkaSceneTransitionTerrainSaveLine -Line $saveMatch.Value
}

function Get-HenkaFreshVisibleControlMatch {
    param(
        [Parameter(Mandatory = $true)][AllowEmptyString()][string]$LogText,
        [Parameter(Mandatory = $true)][string]$Pattern,
        [Parameter(Mandatory = $true)][double]$PanelX,
        [Parameter(Mandatory = $true)][double]$PanelY,
        [Parameter(Mandatory = $true)][double]$PanelWidth,
        [Parameter(Mandatory = $true)][double]$PanelHeight,
        [double]$ControlWidth = 0.0,
        [double]$ControlHeight = 0.0
    )

    if ([double]::IsNaN($ControlWidth) -or [double]::IsInfinity($ControlWidth) -or
        [double]::IsNaN($ControlHeight) -or [double]::IsInfinity($ControlHeight) -or
        $ControlWidth -lt 0.0 -or $ControlHeight -lt 0.0) {
        throw "The visible-control rectangle dimensions were invalid."
    }
    if ([double]::IsNaN($PanelX) -or [double]::IsInfinity($PanelX) -or
        [double]::IsNaN($PanelY) -or [double]::IsInfinity($PanelY) -or
        [double]::IsNaN($PanelWidth) -or [double]::IsInfinity($PanelWidth) -or
        [double]::IsNaN($PanelHeight) -or [double]::IsInfinity($PanelHeight) -or
        $PanelWidth -le 0.0 -or $PanelHeight -le 0.0) {
        throw "The visible-control panel bounds were invalid."
    }

    $controlMatches = [Regex]::Matches($LogText, $Pattern)
    if ($controlMatches.Count -eq 0) {
        return $null
    }
    $controlMatch = $controlMatches[$controlMatches.Count - 1]

    # A current product report that explicitly marks a control hidden
    # supersedes an older visible rectangle even when no user scroll occurred.
    $visibleGroup = $controlMatch.Groups['visible']
    if ($visibleGroup.Success -and $visibleGroup.Value -ne '1') {
        return $null
    }

    # Product geometry remains in stdout after scrolling. Reject a match when
    # a later consumed scroll changed the panel content offset; a no-op scroll
    # at a boundary does not invalidate current geometry.
    $scrollPattern = '(?m)^HENKA_AUTOMATION_DIAGNOSTIC details-scroll .* offset=(?<before>[-0-9.]+)->(?<after>[-0-9.]+) handled=1\b.*$'
    $scrollMatches = [Regex]::Matches($LogText, $scrollPattern)
    foreach ($scrollMatch in $scrollMatches) {
        if ($scrollMatch.Index -le $controlMatch.Index) {
            continue
        }
        $before = [double]::Parse(
            $scrollMatch.Groups['before'].Value,
            [Globalization.CultureInfo]::InvariantCulture)
        $after = [double]::Parse(
            $scrollMatch.Groups['after'].Value,
            [Globalization.CultureInfo]::InvariantCulture)
        if ([Math]::Abs($after - $before) -gt 0.001) {
            return $null
        }
    }

    foreach ($groupName in @('x', 'y')) {
        if (-not $controlMatch.Groups[$groupName].Success) {
            throw "The visible-control geometry pattern must expose named x and y groups."
        }
    }
    $x = [double]::Parse(
        $controlMatch.Groups['x'].Value,
        [Globalization.CultureInfo]::InvariantCulture)
    $y = [double]::Parse(
        $controlMatch.Groups['y'].Value,
        [Globalization.CultureInfo]::InvariantCulture)
    if ([double]::IsNaN($x) -or [double]::IsInfinity($x) -or
        [double]::IsNaN($y) -or [double]::IsInfinity($y) -or
        $x -lt $PanelX -or ($x + $ControlWidth) -gt ($PanelX + $PanelWidth) -or
        $y -lt $PanelY -or ($y + $ControlHeight) -gt ($PanelY + $PanelHeight)) {
        return $null
    }

    return $controlMatch
}

function Get-HenkaMaterialOwnershipLayoutPattern {
    param([Parameter(Mandatory = $true)][string]$ObjectName)
    return ('Native authoring material ownership layout: name=' +
        [Regex]::Escape($ObjectName) +
        ' entity=(?<entity>\d+) frame=(?<frame>\d+) visible=(?<visible>[01]) x=(?<x>[-0-9.]+) y=(?<y>[-0-9.]+) width=100\.0 height=24\.0\.')
}

function Find-HenkaMaterialOwnershipControl {
    param(
        [Parameter(Mandatory = $true)][string]$LogPath,
        [Parameter(Mandatory = $true)][string]$ObjectName,
        [Parameter(Mandatory = $true)][scriptblock]$ScrollAt,
        [int]$TimeoutMilliseconds = 90000
    )

    $pattern = Get-HenkaMaterialOwnershipLayoutPattern -ObjectName $ObjectName
    $panelPattern = 'Workspace UI geometry: .*details=(?<x>[-0-9.]+),(?<y>[-0-9.]+),(?<width>[-0-9.]+),(?<height>[-0-9.]+)\.'
    $scrollPattern = 'HENKA_AUTOMATION_DIAGNOSTIC details-scroll .* offset=(?<before>[-0-9.]+)->(?<after>[-0-9.]+) handled=1\b'
    $watch = [Diagnostics.Stopwatch]::StartNew()
    # Require a completed layout after the preceding editing operation.
    $layoutOffset = Get-FileLengthSafe -Path $LogPath
    foreach ($direction in @(1, -1)) {
        $atBoundary = $false
        while ($watch.ElapsedMilliseconds -lt $TimeoutMilliseconds) {
            if (-not (Wait-FileContainsAfterOffset -Path $LogPath -Pattern $pattern `
                    -StartingOffset $layoutOffset -TimeoutMilliseconds 5000)) {
                throw "No current completed material ownership layout was reported for '$ObjectName'."
            }
            $panel = Get-LastLogRegexMatch -Path $LogPath -Pattern $panelPattern
            $layout = Get-LastLogRegexMatch -Path $LogPath -Pattern $pattern
            if ($null -eq $panel -or $null -eq $layout) {
                throw "The current Object Details or material ownership layout could not be parsed."
            }
            $culture = [Globalization.CultureInfo]::InvariantCulture
            $panelX = [double]::Parse($panel.Groups['x'].Value, $culture)
            $panelY = [double]::Parse($panel.Groups['y'].Value, $culture)
            $panelWidth = [double]::Parse($panel.Groups['width'].Value, $culture)
            $panelHeight = [double]::Parse($panel.Groups['height'].Value, $culture)
            $target = Get-HenkaFreshVisibleControlMatch -LogText $layout.Value -Pattern $pattern `
                -PanelX $panelX -PanelY $panelY -PanelWidth $panelWidth -PanelHeight $panelHeight `
                -ControlWidth 100.0 -ControlHeight 24.0
            if ($null -ne $target) {
                return $target
            }
            if ($atBoundary) {
                break
            }

            $scrollOffset = Get-FileLengthSafe -Path $LogPath
            $null = & $ScrollAt ($panelX + $panelWidth * 0.5) ($panelY + $panelHeight * 0.5) $direction
            if (-not (Wait-FileContainsAfterOffset -Path $LogPath -Pattern $scrollPattern `
                    -StartingOffset $scrollOffset -TimeoutMilliseconds 5000)) {
                throw "Object Details did not acknowledge scrolling toward Own Material for '$ObjectName'."
            }
            $scroll = Get-LastLogRegexMatch -Path $LogPath -Pattern $scrollPattern
            $before = [double]::Parse($scroll.Groups['before'].Value, $culture)
            $after = [double]::Parse($scroll.Groups['after'].Value, $culture)
            $atBoundary = [Math]::Abs($after - $before) -le 0.001
            # Require another completed layout after the acknowledged input,
            # even at an unchanged scroll boundary.
            $layoutOffset = Get-FileLengthSafe -Path $LogPath
        }
    }
    throw "Own Material was not reachable within the current Object Details layout for '$ObjectName'."
}

function Assert-HenkaNativeAssetManifestText {
    param(
        [Parameter(Mandatory = $true)][AllowEmptyString()][string]$ManifestText,
        [Parameter(Mandatory = $true)][string]$Name,
        [Parameter(Mandatory = $true)][ValidateRange(1, 2147483647)][int]$PartCount,
        [string[]]$AdditionalRequiredFields = @()
    )

    # This is the independent acceptance contract for newly written assets,
    # not the range of versions that the compatibility reader accepts.
    $fields = [System.Collections.Generic.Dictionary[string,string]]::new(
        [StringComparer]::Ordinal)
    foreach ($line in ($ManifestText -split '\r?\n')) {
        if ($line.Length -eq 0) { continue }
        $separator = $line.IndexOf('=')
        if ($separator -le 0) {
            throw "Malformed native asset manifest line: $line"
        }
        $key = $line.Substring(0, $separator)
        if ($fields.ContainsKey($key)) {
            throw "Duplicate native asset manifest key: $key"
        }
        $fields.Add($key, $line.Substring($separator + 1))
    }

    $required = @(
        'asset.version=6',
        "asset.name=$Name",
        "asset.part_count=$PartCount",
        'asset.provenance=HENKA_PRODUCT_NATIVE_AUTHORED'
    ) + $AdditionalRequiredFields
    foreach ($field in $required) {
        $separator = $field.IndexOf('=')
        if ($separator -le 0) { throw "Invalid required manifest field: $field" }
        $key = $field.Substring(0, $separator)
        $value = $field.Substring($separator + 1)
        if (-not $fields.ContainsKey($key) -or $fields[$key] -cne $value) {
            throw "The persisted native asset manifest was missing exact field: $field"
        }
    }

    # Version 6 adds per-part modifier recipe metadata, even for an empty
    # recipe. Require its actual version and encoded count, not just a v6 tag.
    for ($index = 0; $index -lt $PartCount; ++$index) {
        $prefix = "part.$index.modifiers"
        if (-not $fields.ContainsKey("$prefix.version") -or
            $fields["$prefix.version"] -cne '1' -or
            -not $fields.ContainsKey("$prefix.count") -or
            $fields["$prefix.count"] -cnotmatch '\A[0-9a-fA-F]{8}\z') {
            throw "The version 6 native asset manifest was missing valid modifier recipe metadata for part $index."
        }
    }
}
