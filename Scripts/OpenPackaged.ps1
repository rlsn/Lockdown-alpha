[CmdletBinding()]
param([Parameter(Mandatory)][string]$PackageRoot,[switch]$Windowed,[ValidateSet('720p','1080p')][string]$Resolution='720p',[switch]$DevTest)
. (Join-Path $PSScriptRoot 'Common.ps1')
. (Join-Path $PSScriptRoot 'DemoEntry.ps1')
$package=Resolve-LDPackage $PackageRoot
Assert-LDDemoPackage $package
# Borderless at the desktop resolution unless -Windowed (several clients on one machine); -Resolution sizes that window.
$window=if(-not $Windowed){''}elseif($Resolution -eq '720p'){'-windowed -ResX=1280 -ResY=720'}else{'-windowed -ResX=1920 -ResY=1080'}
# Explicitly requested visible interactive game; use native Host/Join buttons.
$world=(Get-LDDemoMaps)[0]
# -DevTest: a Host started this way admits the ld.Dev.* test commands (-LDDevGrowthFixture; the Development package keeps them).
$dev=if($DevTest){'-LDDevGrowthFixture'}else{''}
# No -abslog: an interactive game writes the shared log in ~/.FogPortLog (docs/DEVELOPMENT.md, playtest troubleshooting).
Start-Process -FilePath $package.Binary -ArgumentList ('{1} {0} {2}' -f $window,$world,$dev) -WindowStyle Normal
Write-Host ("Packaged frontend opened{0}. Log: $(Join-Path $HOME '.FogPortLog')" -f $(if ($DevTest) { ' as a DEV test session' } else { '' }))
