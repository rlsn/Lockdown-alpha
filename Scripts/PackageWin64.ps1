[CmdletBinding()]
param([string]$EngineRoot,[ValidateRange(1,4)][int]$MaxParallelActions=2)
. (Join-Path $PSScriptRoot 'Common.ps1')
. (Join-Path $PSScriptRoot 'DemoEntry.ps1')
Assert-LDDemoInputs
$projectVersion = Get-LDProjectVersion
$engine = Resolve-LDEngine $EngineRoot
Assert-LDEditorModules
Set-LDPlatformValidation Validate
& (Join-Path $PSScriptRoot 'BootstrapAssets.ps1') -EngineRoot $engine -Mode Validate
$output = New-LDArtifactDirectory 'PackageWin64'
$project = Join-Path (Get-LDProjectRoot) 'Lockdown.uproject'
# New per-run output directories avoid any recursive cleanup of an existing build.
$archive = Join-Path $output 'Archive'
$maps = (Get-LDDemoMaps) -join '+'
Invoke-LDTool -Tool (Join-Path $engine 'Engine/Build/BatchFiles/RunUAT.bat') -ToolArguments @('BuildCookRun', "-project=$project", '-noP4', '-platform=Win64', '-clientconfig=Development', '-build', '-cook', '-stage', '-pak', '-iostore', '-archive', "-archivedirectory=$archive", "-map=$maps", "-UbtArgs=-MaxParallelActions=$MaxParallelActions -DisableAdaptiveUnity -UBADisableRemote", '-unattended', '-utf8output') -LogPath (Join-Path $output 'Package.log')
$executables = @(Get-ChildItem -LiteralPath $archive -Recurse -Filter 'Lockdown.exe' -File)
if ($executables.Count -eq 0) { throw "UAT returned success but no Lockdown.exe was archived: $archive" }
$package=Resolve-LDPackage $archive
# UAT stages the Vulkan validation layers into every Development/Debug Win64 package whatever the RHI (#189). Windows
# cooks only D3D shader formats, so the package never loads them.
$vulkanLayers=Join-Path $package.Root 'Engine/Binaries/ThirdParty/Vulkan'
if (Test-Path -LiteralPath $vulkanLayers) { Remove-Item -LiteralPath $vulkanLayers -Recurse -Force }
$root=Get-LDProjectRoot
$payload=@(Get-ChildItem -LiteralPath $package.Root -Recurse -File | Where-Object {$_.Extension -in '.exe','.pak','.utoc','.ucas' -or $_.Name -eq 'AssetRegistry.bin'} | ForEach-Object {[pscustomobject]@{path=[IO.Path]::GetRelativePath($package.Root,$_.FullName);bytes=$_.Length;sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash}})
$sources=@(Get-ChildItem -LiteralPath (Join-Path $root 'Source'),(Join-Path $root 'Config'),(Join-Path $root 'SourceData') -Recurse -File | Where-Object {$_.FullName -notlike '*\Config\Local\*'} | ForEach-Object {[pscustomobject]@{path=[IO.Path]::GetRelativePath($root,$_.FullName);sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash}})
@{demoEntryContractVersion=1;productVersion=$projectVersion;configuration='Development';platform='Win64';engine=(Get-Content (Join-Path $root 'Config/PlatformLock.json') -Raw|ConvertFrom-Json).engine;sourceRevision=(& git -C $root rev-parse HEAD);sourceDirty=[bool](& git -C $root status --porcelain);sourceFiles=$sources;files=$payload;maps=$maps.Split('+');runtime='Lockdown/Binaries/Win64/Lockdown.exe';topologyNote='The Listen Host is a participating human. Gameplay acceptance requires real owning clients; a package alone is not a ready Demo.'} | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $output 'PackageManifest.json')
Write-Host "Development package archived at $archive. Runtime acceptance still requires launching it."
