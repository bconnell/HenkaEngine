[CmdletBinding()]
param()

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")
. (Join-Path $PSScriptRoot "henka_ci_software_opengl_policy.ps1")

$repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$installer = Join-Path $PSScriptRoot "install_windows_software_opengl.ps1"
$setup = Join-Path $PSScriptRoot "setup_windows_software_opengl.ps1"
$fixture = New-HenkaTemporaryDirectory -RepositoryRoot $repoRoot -Purpose "software-opengl-path-resolution"
$localRoot = Get-HenkaLocalRoot -RepositoryRoot $repoRoot
$fixtureRelative = $fixture.Substring($localRoot.Length).TrimStart("\", "/")
$sourceRelative = Join-Path $fixtureRelative "source"
$targetRelative = Join-Path $fixtureRelative "target"
$foreignDirectory = Join-Path $fixture "foreign-current-directory"
$source = Join-Path $fixture "source"
$target = Join-Path $fixture "target"

$previousLocation = (Get-Location).Path
$previousCurrentDirectory = [Environment]::CurrentDirectory

try {
    $null = New-HenkaLocalDirectory -RepositoryRoot $repoRoot -Path $source
    $null = New-HenkaLocalDirectory -RepositoryRoot $repoRoot -Path $foreignDirectory

    [System.IO.File]::WriteAllBytes(
        (Join-Path $source "opengl32.dll"),
        [byte[]](0x48, 0x58, 0x01))
    [System.IO.File]::WriteAllBytes(
        (Join-Path $source "libgallium_wgl.dll"),
        [byte[]](0x48, 0x58, 0x02))

    Set-Location -LiteralPath $foreignDirectory
    [Environment]::CurrentDirectory = $foreignDirectory

    $resolvedTarget = Resolve-HenkaLocalPath -RepositoryRoot $repoRoot -Path $targetRelative
    if (-not [System.StringComparer]::OrdinalIgnoreCase.Equals(
            [System.IO.Path]::GetFullPath($resolvedTarget),
            [System.IO.Path]::GetFullPath($target))) {
        throw "Canonical local-root path resolution followed the process working directory."
    }

    $global:LASTEXITCODE = 0
    & powershell.exe -NoProfile -File $installer `
        -SourceDirectory $sourceRelative `
        -TargetDirectory $targetRelative

    # This synthetic source is deliberately not the pinned runtime; it must
    # never be accepted after source ownership became a package gate.
    if ($LASTEXITCODE -eq 0 -or
        (Test-Path -LiteralPath (Join-Path $target 'opengl32.dll')) -or
        (Test-Path -LiteralPath (Join-Path $target '.henka-ci-opengl-target.json'))) {
        throw 'Unowned synthetic OpenGL source was installed or claimed.'
    }
    $authorizedRoot = [string]$env:HENKA_CI_SOFTWARE_OPENGL_ROOT
    $authorizedReceipt = [string]$env:HENKA_CI_SOFTWARE_OPENGL_RECEIPT_SHA256
    if ([string]::IsNullOrWhiteSpace($authorizedRoot) -and
        [string]::IsNullOrWhiteSpace($authorizedReceipt)) {
        if ($env:GITHUB_ACTIONS -eq 'true') {
            throw 'Hosted CI did not supply its required pinned OpenGL source receipt.'
        }
        Write-Host '[scope] No CI OpenGL source authorized; canonical path and unauthorized-source refusal tested, no real installation attempted.'
    } else {
        # Positive end-to-end installation must use the exact already
        # authorized runtime, not fixture bytes or a new download. Exercise
        # resolving both source and target from the foreign directory.
        $prefix = $localRoot.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
        $authorizedRoot = [IO.Path]::GetFullPath($authorizedRoot)
        if (-not $authorizedRoot.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) {
            throw 'Authorized CI OpenGL root must be under the canonical local root.'
        }
        $authorizedRelative = $authorizedRoot.Substring($prefix.Length)
        $resolvedSource = Resolve-HenkaLocalPath -RepositoryRoot $repoRoot -Path $authorizedRelative
        if (-not [string]::Equals($resolvedSource,$authorizedRoot,[StringComparison]::OrdinalIgnoreCase)) {
            throw 'Authorized relative OpenGL source followed the foreign working directory.'
        }
        $rows = @(Get-HenkaCiSoftwareOpenGLSource -SourceDirectory $authorizedRoot -ReceiptHash $authorizedReceipt)
        $global:LASTEXITCODE = 0
        & powershell.exe -NoProfile -File $installer `
            -SourceDirectory $authorizedRelative `
            -TargetDirectory $targetRelative
        if ($LASTEXITCODE -ne 0) {
            throw "Authorized app-local OpenGL installer failed with exit code $LASTEXITCODE."
        }
        $installed = @(Get-HenkaCiOpenGLTargetReceipt -TargetDirectory $target -SourceReceiptHash $authorizedReceipt -Rows $rows)
        if ($installed.Count -ne $rows.Count -or $installed -notcontains 'opengl32.dll') {
            throw 'Canonical target did not retain the exact authorized runtime inventory.'
        }
        Write-Host '[pass] Pinned source and exact target ownership receipt verified.'
    }

    $wrongTarget = [System.IO.Path]::GetFullPath(
        (Join-Path $foreignDirectory $targetRelative))
    if (Test-Path -LiteralPath $wrongTarget) {
        throw "The installer wrote a repository-relative target under the process working directory: $wrongTarget"
    }

    $setupText = [System.IO.File]::ReadAllText($setup)
    $expectedSetupBinding = 'Resolve-HenkaLocalPath -RepositoryRoot $repoRoot -Path $target'
    if (-not $setupText.Contains($expectedSetupBinding)) {
        throw "The Mesa setup path does not use the canonical Henka local-root resolver."
    }

    $global:LASTEXITCODE = 0
    Write-Host "[pass] OpenGL validation paths remain anchored to canonical _local even when the process working directory is elsewhere."
}
finally {
    [Environment]::CurrentDirectory = $previousCurrentDirectory
    Set-Location -LiteralPath $previousLocation
    if (Test-Path -LiteralPath $fixture) {
        Remove-Item -LiteralPath $fixture -Recurse -Force
    }
}
