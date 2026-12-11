[CmdletBinding()]
param([string]$EngineRoot,[string]$PackageRoot,[ValidateRange(60,900)][int]$TimeoutSeconds=420)
# DEV measurement of forced pushes on the Listen Host (Probes/LDPushTraceProbe.cpp): per rendered frame, the pushed body's
# authority capsule foot and its shown mesh, for the own contender and a camp member, a single push and a chained one.
# Writes PushTrace.csv (one row per frame) and PushTrace.json into a fresh Artifacts folder.
. (Join-Path $PSScriptRoot 'Common.ps1')
. (Join-Path $PSScriptRoot 'DemoEntry.ps1')
Assert-LDDemoInputs
$output=New-LDArtifactDirectory 'PushTrace'
$launch=Get-LDGameLaunch -EngineRoot $EngineRoot -PackageRoot $PackageRoot -Output $output
$log=Join-Path $output 'PushTrace.log'
$user=Join-Path $output 'User'
New-Item -ItemType Directory -Path $user | Out-Null
$arguments='-unattended -nop4 -nosound -windowed -RenderOffScreen -ForceRes -ResX=1600 -ResY=900 -UserDir="{0}" -LDDevGrowthFixture -LDPushTrace -LDPushTraceOutput="{1}" -abslog="{2}"' -f $user,$launch.ProbeOutput,$log
$process=$null
try {
    $process=Start-Process -FilePath $launch.Binary -ArgumentList (Format-LDGameArguments -Launch $launch -Url '/Game/Lockdown/Generated/Maps/L_Demo?listen?Name=PushTrace' -Arguments $arguments) -WindowStyle Hidden -PassThru
    if(-not $process.WaitForExit($TimeoutSeconds*1000)){throw "Push trace timed out: $output"}
    Complete-LDGameEvidence $launch
    $report=Join-Path $output 'PushTrace.json'
    if(-not (Test-Path -LiteralPath $report)){throw "Push trace wrote no report: $output"}
    $r=Get-Content -LiteralPath $report -Raw | ConvertFrom-Json
    if(-not $r.passed){throw "Push trace failed: $($r.error). Evidence: $output"}
    Write-Host "Push trace recorded ($($r.rows) frames): $(Join-Path $output 'PushTrace.csv')"
} finally {
    if($process -and -not $process.HasExited){Stop-Process -Id $process.Id}
}
