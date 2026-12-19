[CmdletBinding()]
param([string]$EngineRoot)
# Builds the aim indicator's art decal material /Game/Lockdown/Art/VFX/Aim/M_LDAimArt (Scripts/MakeAimDecalMaterial.py) in a
# headless editor. Only this one asset is written; no other import runs.
. (Join-Path $PSScriptRoot 'Common.ps1')
$engine = Resolve-LDEngine $EngineRoot
$project = Join-Path (Get-LDProjectRoot) 'Lockdown.uproject'
$editor = Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$output = New-LDArtifactDirectory 'AimDecal-Import'
$logPath = Join-Path $output 'AimDecal.log'
$script = Join-Path $PSScriptRoot 'MakeAimDecalMaterial.py'
Invoke-LDTool -Tool $editor -ToolArguments @($project, '-run=pythonscript', "-script=$script", '-unattended', '-nop4', '-nosound', '-nullrhi') -LogPath $logPath
if (-not (Select-String -LiteralPath $logPath -SimpleMatch 'LD_AIM_ART_MATERIAL_BUILT' -Quiet)) { throw "The aim decal material was not built. Log: $logPath" }
Write-Host "Aim decal material built. Evidence: $output"
