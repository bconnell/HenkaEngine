$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'henka_package_runtime_dll_policy.ps1')
$root=Join-Path ([IO.Path]::GetTempPath()) ("henka-runtime-dll-fixture-" + [Guid]::NewGuid().ToString('N'))
$null=[IO.Directory]::CreateDirectory($root)
try {
    $build=Join-Path $root 'build'
    $stage=Join-Path $root 'stage'
    $null=[IO.Directory]::CreateDirectory($build)
    $null=[IO.Directory]::CreateDirectory($stage)
    $exe=Join-Path $build 'sandbox.exe'
    [IO.File]::WriteAllText($exe,'fixture')
    $list=Join-Path $build 'henka-sandbox-runtime-dlls-Debug.txt'
    [IO.File]::WriteAllText($list,'')
    $plan=@(Get-HenkaDeclaredRuntimeDllPlan -BuildRoot $build -Configuration Debug -ExecutablePath $exe)
    if ($plan.Count -ne 0) { throw 'Empty CMake runtime declaration rejected' }
    Assert-HenkaRuntimeDllPlanMatches -Current $plan -Recorded @()
    $hash=Copy-HenkaRuntimeDllPlan -BuildRoot $build -PackageRoot $stage -Plan $plan
    if (-not (Test-HenkaPackagedRuntimeDllManifest -PackageRoot $stage -ExpectedHash $hash)) { throw 'Empty runtime set rejected' }
    $injected=Join-Path $stage 'injected.dll'
    [IO.File]::WriteAllText($injected,'fixture')
    if (Test-HenkaPackagedRuntimeDllManifest -PackageRoot $stage -ExpectedHash $hash) { throw 'Unexpected package DLL accepted' }
    Remove-Item -LiteralPath $injected
    $dll=Join-Path $build 'optional.dll'
    [IO.File]::WriteAllText($dll,'fixture; not an executable')
    $rejected=$false
    try { $null=Get-HenkaDeclaredRuntimeDllPlan -BuildRoot $build -Configuration Debug -ExecutablePath $exe } catch { $rejected=$_.Exception.Message -match 'Undeclared DLL' }
    if (-not $rejected) { throw 'Unexpected build DLL accepted' }
    [IO.File]::WriteAllText($list,$dll)
    $plan=@(Get-HenkaDeclaredRuntimeDllPlan -BuildRoot $build -Configuration Debug -ExecutablePath $exe)
    if ($plan.Count -ne 1 -or $plan[0].name -ne 'optional.dll') { throw 'Declared DLL omitted' }
    $hash=Copy-HenkaRuntimeDllPlan -BuildRoot $build -PackageRoot $stage -Plan $plan
    if (-not (Test-HenkaPackagedRuntimeDllManifest -PackageRoot $stage -ExpectedHash $hash)) { throw 'Declared DLL rejected' }
    [IO.File]::WriteAllText($dll,'changed after provenance')
    $current=@(Get-HenkaDeclaredRuntimeDllPlan -BuildRoot $build -Configuration Debug -ExecutablePath $exe)
    $rejected=$false
    try { Assert-HenkaRuntimeDllPlanMatches -Current $current -Recorded $plan } catch { $rejected=$true }
    if (-not $rejected) { throw 'Build DLL tampering accepted' }
    [IO.File]::WriteAllText((Join-Path $stage 'optional.dll'),'changed after packaging')
    if (Test-HenkaPackagedRuntimeDllManifest -PackageRoot $stage -ExpectedHash $hash) { throw 'Packaged DLL tampering accepted' }
    Remove-Item -LiteralPath (Join-Path $stage 'optional.dll')
    if (Test-HenkaPackagedRuntimeDllManifest -PackageRoot $stage -ExpectedHash $hash) { throw 'Missing packaged DLL accepted' }
    [IO.File]::WriteAllText($list,(Join-Path $root 'outside.dll'))
    $rejected=$false
    try { $null=Get-HenkaDeclaredRuntimeDllPlan -BuildRoot $build -Configuration Debug -ExecutablePath $exe } catch { $rejected=$_.Exception.Message -match 'leaves build root' }
    if (-not $rejected) { throw 'Out-of-root DLL declaration accepted' }
    # Deliberately use a synthetic source receipt for this isolated ownership
    # test; the production source verifier must reject its unpinned archive.
    $ciSource = Join-Path $root 'ci-source'
    $null = [IO.Directory]::CreateDirectory($ciSource)
    $fakeArchive = Join-Path $root 'fixture.7z'
    [IO.File]::WriteAllText($fakeArchive,'not the pinned archive')
    $ciRows = @(foreach ($name in @('libgallium_wgl.dll','opengl32.dll')) {
        $path = Join-Path $ciSource $name
        [IO.File]::WriteAllText($path,"test bytes for $name")
        [pscustomobject]@{name=$name;sha256=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()}
    })
    $sourceReceipt = Join-Path $ciSource '.henka-ci-opengl-source.json'
    $receipt = @{schema_version=1;archive_path=$fakeArchive;archive_sha256='c6e90c3117233b66f7816df05026a5fb0f88eaf7829bd07a1724b981487ec0bb';files=$ciRows}
    [IO.File]::WriteAllText($sourceReceipt,($receipt | ConvertTo-Json -Depth 4))
    $env:HENKA_CI_SOFTWARE_OPENGL_ROOT = $ciSource
    $env:HENKA_CI_SOFTWARE_OPENGL_RECEIPT_SHA256 = (Get-FileHash -LiteralPath $sourceReceipt -Algorithm SHA256).Hash.ToLowerInvariant()
    $rejected=$false
    try { $null=Get-HenkaCiSoftwareOpenGLSource -SourceDirectory $ciSource -ReceiptHash $env:HENKA_CI_SOFTWARE_OPENGL_RECEIPT_SHA256 }
    catch { $rejected=$_.Exception.Message -match 'pinned archive changed' }
    if (-not $rejected) { throw 'Unpinned CI OpenGL archive accepted' }
    # Inject only the source verification result to exercise actual target
    # ownership, installation, repeated validation, and distribution exclusion.
    function Get-HenkaCiSoftwareOpenGLSource { param($SourceDirectory,$ReceiptHash); return $ciRows }
    $ciBuild=Join-Path $root 'ci-build'
    $null=[IO.Directory]::CreateDirectory($ciBuild)
    $ciExe=Join-Path $ciBuild 'sandbox.exe'
    [IO.File]::WriteAllText($ciExe,'fixture')
    [IO.File]::WriteAllText((Join-Path $ciBuild 'henka-sandbox-runtime-dlls-Debug.txt'),'')
    $existing=Join-Path $ciBuild 'opengl32.dll'
    [IO.File]::WriteAllText($existing,'prior unrelated file')
    $rejected=$false
    try { Install-HenkaOwnedCiOpenGL -SourceDirectory $ciSource -TargetDirectory $ciBuild -SourceReceiptHash $env:HENKA_CI_SOFTWARE_OPENGL_RECEIPT_SHA256 }
    catch { $rejected=$_.Exception.Message -match 'Existing unowned' }
    if (-not $rejected -or [IO.File]::ReadAllText($existing) -ne 'prior unrelated file') { throw 'Prior unowned DLL overwritten' }
    Remove-Item -LiteralPath $existing
    Install-HenkaOwnedCiOpenGL -SourceDirectory $ciSource -TargetDirectory $ciBuild -SourceReceiptHash $env:HENKA_CI_SOFTWARE_OPENGL_RECEIPT_SHA256
    Install-HenkaOwnedCiOpenGL -SourceDirectory $ciSource -TargetDirectory $ciBuild -SourceReceiptHash $env:HENKA_CI_SOFTWARE_OPENGL_RECEIPT_SHA256
    if (@(Get-HenkaDeclaredRuntimeDllPlan -BuildRoot $ciBuild -Configuration Debug -ExecutablePath $ciExe).Count -ne 0) { throw 'CI-only DLL shipped' }
    $unexpected=Join-Path $ciBuild 'injected.dll'
    [IO.File]::WriteAllText($unexpected,'not authorized')
    $rejected=$false
    try { $null=Get-HenkaDeclaredRuntimeDllPlan -BuildRoot $ciBuild -Configuration Debug -ExecutablePath $ciExe } catch { $rejected=$_.Exception.Message -match 'Undeclared DLL' }
    if (-not $rejected) { throw 'Additional CI sibling DLL accepted' }
    Remove-Item -LiteralPath $unexpected
    [IO.File]::WriteAllText($existing,'modified CI file')
    $rejected=$false
    try { $null=Get-HenkaDeclaredRuntimeDllPlan -BuildRoot $ciBuild -Configuration Debug -ExecutablePath $ciExe } catch { $rejected=$_.Exception.Message -match 'Changed CI OpenGL DLL' }
    if (-not $rejected) { throw 'Changed owned CI DLL accepted' }
    Write-Host 'Runtime DLL provenance: zero, declared, injected, changed, missing, outside-root and CI receipt checks PASS'

} finally { Remove-Item -LiteralPath $root -Recurse -Force }
