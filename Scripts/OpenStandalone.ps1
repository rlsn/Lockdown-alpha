[CmdletBinding()]
param([string]$EngineRoot,[switch]$HostRoom,[switch]$Windowed,[switch]$DevTest,[switch]$DevContentReload)
. (Join-Path $PSScriptRoot 'Common.ps1')
. (Join-Path $PSScriptRoot 'DemoEntry.ps1')
if ($HostRoom) { Assert-LDDemoInputs }
$engine = Resolve-LDEngine $EngineRoot
Assert-LDEditorModules
Set-LDPlatformValidation Validate
$world=if($HostRoom){(Get-LDDemoMaps)[1]+'?listen'}else{(Get-LDDemoMaps)[0]}
# The game always runs borderless at the desktop resolution. -Windowed is only for several clients on one machine;
# a window cannot edge-pan once the pointer leaves it.
$window = if ($Windowed) { '-windowed -ResX=1280 -ResY=720' } else { '' }
# -DevTest starts a DEV test session: as Host, this process admits the ld.Dev.* test commands of every member for
# their own contender (-LDDevGrowthFixture). Evidence from such a session is fixture evidence, never a cheat-free match.
$dev = if ($DevTest) { '-LDDevGrowthFixture' } else { '' }
# -DevContentReload: each new match plays the demo_content.json last written by SyncDemoContentData.py, without
# rebuilding C++ (-LDDevContentReload). Only those numbers reload; the room plays only the Host and AI.
if ($DevContentReload) { $dev += ' -LDDevContentReload' }
$arguments = '"{0}" {1} -game {2} {3} -nosplash -DisablePlugins=AllToolsets,ModelContextProtocol -DisablePython' -f (Join-Path (Get-LDProjectRoot) 'Lockdown.uproject'), $world, $window, $dev
# This command requests a visible interactive game. Editor Python toolsets cannot
# initialize in a -game world; the normal editor retains its MCP plugins. No -abslog: the game writes the shared log in
# ~/.FogPortLog (docs/DEVELOPMENT.md, playtest troubleshooting).
Start-Process -FilePath (Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor.exe') -ArgumentList $arguments -WindowStyle Normal
Write-Host ("Standalone opened {0}{1}. Log: $(Join-Path $HOME '.FogPortLog')" -f $(if ($Windowed) { "in a 1280x720 window" } else { "borderless" }), ($(if ($DevTest) { " as a DEV test session" } else { "" }) + $(if ($DevContentReload) { " with content hot reload" } else { "" })))
