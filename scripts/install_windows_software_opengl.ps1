param(
    [Parameter(Mandatory = $true)][string]$SourceDirectory,
    [Parameter(Mandatory = $true)][string]$TargetDirectory
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "henka_script_common.ps1")
. (Join-Path $PSScriptRoot "henka_ci_software_opengl_policy.ps1")

$repoRoot = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$source = Resolve-HenkaLocalPath -RepositoryRoot $repoRoot -Path $SourceDirectory
$target = Resolve-HenkaLocalPath -RepositoryRoot $repoRoot -Path $TargetDirectory
if (-not (Test-Path -LiteralPath $source -PathType Container)) {
    throw "CI-only Mesa OpenGL runtime directory was not found: $source"
}
$null = New-HenkaLocalDirectory -RepositoryRoot $repoRoot -Path $target
if (-not [string]::Equals($source, $env:HENKA_CI_SOFTWARE_OPENGL_ROOT, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'CI software OpenGL source differs from the explicitly authorized setup path'
}
Install-HenkaOwnedCiOpenGL -SourceDirectory $source -TargetDirectory $target -SourceReceiptHash $env:HENKA_CI_SOFTWARE_OPENGL_RECEIPT_SHA256
Write-Host "[pass] Installed CI-only Mesa OpenGL runtime into $target"
