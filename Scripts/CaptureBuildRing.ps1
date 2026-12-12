[CmdletBinding()]
param([string]$EngineRoot,[string]$PackageRoot,[ValidateRange(120,900)][int]$TimeoutSeconds=600,[switch]$BreakdownOnly)
# Rendered review captures of the build page (构筑页, the approved two-wing table) in a solo DEV room: the field chip and stat
# ring, the death wait's page and, in the first mid-match rest, the batches page, the library with marked cards and the stats
# and shop page, at 1920x1080 and 1280x720. Every shot checks the page's layout faults; the images are for a person to compare with the approved mock.
. (Join-Path $PSScriptRoot 'Common.ps1')
. (Join-Path $PSScriptRoot 'DemoEntry.ps1')
Assert-LDDemoInputs
$output=New-LDArtifactDirectory 'BuildRing-Capture'
$launch=Get-LDGameLaunch -EngineRoot $EngineRoot -PackageRoot $PackageRoot -Output $output
$log=Join-Path $output 'BuildRing.log'
$user=Join-Path $output 'User'
New-Item -ItemType Directory -Path $user | Out-Null
$arguments='-unattended -nop4 -nosound -windowed -RenderOffScreen -ExecCmds="t.MaxFPS 15" -ForceRes -ResX=1920 -ResY=1080 -UserDir="{0}" -LDDevGrowthFixture -LDBuildRingProbe -LDBuildRingOutput="{1}" -abslog="{2}"' -f $user,$launch.ProbeOutput,$log
if($BreakdownOnly){$arguments+=' -LDBuildRingBreakdown'}
$process=$null
try {
    $process=Start-Process -FilePath $launch.Binary -ArgumentList (Format-LDGameArguments -Launch $launch -Url '/Game/Lockdown/Generated/Maps/L_Demo?Name=BuildRingCapture' -Arguments $arguments) -WindowStyle Hidden -PassThru
    if(-not $process.WaitForExit($TimeoutSeconds*1000)){throw "Build page capture timed out: $output"}
    Complete-LDGameEvidence $launch
    $report=Join-Path $output 'BuildRing.json'
    if(-not (Test-Path -LiteralPath $report)){throw "Build page capture wrote no report: $output"}
    $r=Get-Content -LiteralPath $report -Raw | ConvertFrom-Json
    if(-not $r.passed){throw "Build page capture failed: $($r.error). Evidence: $output"}
    $errors=@(Select-String -LiteralPath $log -Pattern 'Fatal error|Assertion failed|LD_DEMO_AUTHORITY_FAULT')
    if($errors.Count){throw "Build page capture logged an error: $($errors[0].Line). Evidence: $output"}
    Write-Host "Build page captured ($(@($r.screenshots).Count) shots); inspect visually: $output"
} finally {
    if($process -and -not $process.HasExited){Stop-Process -Id $process.Id}
}
