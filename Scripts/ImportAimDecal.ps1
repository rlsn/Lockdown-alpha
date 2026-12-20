[CmdletBinding()]
param([string]$EngineRoot,[switch]$Target,[string]$TargetName,[string]$TargetHlsl)
# Builds the aim indicator's art decal material /Game/Lockdown/Art/VFX/Aim/M_LDAimArt (Scripts/MakeAimDecalMaterial.py) in a
# headless editor. Only this one asset is written; no other import runs. -Target builds the targeting indicator's procedural
# decal material /Game/Lockdown/Art/VFX/Aim/M_LDAimTarget (Scripts/MakeAimTargetMaterial.py) instead; with -TargetName and
# -TargetHlsl a side copy under that name from that node code (the perf A/B reference).
. (Join-Path $PSScriptRoot 'Common.ps1')
$engine = Resolve-LDEngine $EngineRoot
$project = Join-Path (Get-LDProjectRoot) 'Lockdown.uproject'
$editor = Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$output = New-LDArtifactDirectory 'AimDecal-Import'
$logPath = Join-Path $output 'AimDecal.log'
$script = Join-Path $PSScriptRoot $(if ($Target) { 'MakeAimTargetMaterial.py' } else { 'MakeAimDecalMaterial.py' })
if ($Target) { $env:LD_AIM_TARGET_NAME = $TargetName; $env:LD_AIM_TARGET_HLSL = $(if ($TargetHlsl) { (Resolve-Path -LiteralPath $TargetHlsl).Path } else { '' }) }
$marker = if ($Target) { 'LD_AIM_TARGET_MATERIAL_BUILT' } else { 'LD_AIM_ART_MATERIAL_BUILT' }
Invoke-LDTool -Tool $editor -ToolArguments @($project, '-run=pythonscript', "-script=$script", '-unattended', '-nop4', '-nosound', '-nullrhi') -LogPath $logPath
if (-not (Select-String -LiteralPath $logPath -SimpleMatch $marker -Quiet)) { throw "The aim decal material was not built. Log: $logPath" }
Write-Host "Aim decal material built. Evidence: $output"
