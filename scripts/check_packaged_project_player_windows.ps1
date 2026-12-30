param([ValidateSet('Debug','Release')][string]$Configuration = 'Debug')

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'henka_script_common.ps1')

$repo = Get-HenkaRepoRoot -ScriptDirectory $PSScriptRoot
$package = Get-HenkaPackageRoot -RepositoryRoot $repo -PackageName HenkaSandbox3D
$buildRoot = Get-HenkaBuildRoot -RepositoryRoot $repo
$fixture = Join-Path $buildRoot "tests\$Configuration\henka_sandbox3d_native_scene_geometry_tests.exe"
$player = Join-Path $package 'HenkaSandbox3D.exe'
$sourcePlayer = Join-Path $buildRoot "examples\sandbox3d\$Configuration\henka_sandbox3d.exe"
$marker = [IO.File]::ReadAllText((Join-Path $package 'PACKAGE_INFO.txt'))
$config = [regex]::Matches($marker,'(?m)^Build configuration:[ \t]*([^\r\n]+)\r?$')
if ($config.Count -ne 1 -or $config[0].Groups[1].Value.Trim() -cne $Configuration) {
    throw 'Packaged player does not match the explicitly tested build configuration.'
}
$playerHash = (Get-FileHash -LiteralPath $player -Algorithm SHA256).Hash
if ($playerHash -cne (Get-FileHash -LiteralPath $sourcePlayer -Algorithm SHA256).Hash) {
    throw 'Packaged player differs from the selected native build.'
}
$temp = New-HenkaTemporaryDirectory -RepositoryRoot $repo -Purpose 'project-player'
try {
    $project = Join-Path $temp 'shop'
    Invoke-HenkaNative -FilePath $fixture -Arguments @('--retain-aisle',$project) -WorkingDirectory $temp -TimeoutMilliseconds 15000 -Label 'Create native project'
    function Get-ProjectSnapshot {
        Get-ChildItem -LiteralPath $project -File -Recurse -Force | Sort-Object FullName | ForEach-Object {
            $_.FullName + ' ' + (Get-FileHash -LiteralPath $_.FullName).Hash
        }
    }
    $before = @(Get-ProjectSnapshot)
    Invoke-HenkaNative -FilePath $player -Arguments @('--check-project',$project) -WorkingDirectory $package -TimeoutMilliseconds 90000 -Label 'Rendered project playback'
    if (!$before.Count -or (Compare-Object $before @(Get-ProjectSnapshot))) { throw 'Playback changed authored project files.' }
    if ((Get-FileHash -LiteralPath $player -Algorithm SHA256).Hash -cne $playerHash) { throw 'Playback changed the packaged executable.' }
    Write-Host "[pass] $Configuration packaged player rendered an actual native project and preserved authored file and executable identities."
} finally {
    Remove-Item -LiteralPath $temp -Recurse -Force
}
