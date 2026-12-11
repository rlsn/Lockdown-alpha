[CmdletBinding()]
param([string]$EngineRoot,[ValidateSet('Push','Pull')][string]$Control='Push',[switch]$CaptureFrames,[ValidateRange(0,100000)][int]$ProjectileSpeedCmPerSec=0)
. (Join-Path $PSScriptRoot 'Common.ps1')
. (Join-Path $PSScriptRoot 'DemoEntry.ps1')
$resolvedEngine = Resolve-LDEngine $EngineRoot
$env:Path = (Join-Path $resolvedEngine 'Engine/Binaries/ThirdParty/Python3/Win64') + ';' + $env:Path
Assert-LDDemoInputs
$output = New-LDArtifactDirectory "ThreePlayerFan-$Control"
Copy-Item -LiteralPath (Join-Path (Get-LDProjectRoot) 'Content/Lockdown/Data/Demo/demo_content.json') -Destination (Join-Path $output 'FanCatalog.json')
$launch = Get-LDGameLaunch -EngineRoot $EngineRoot -Output $output
$harness = New-LDDemoHarness -Launch $launch -TimeoutSeconds 360 -PollMilliseconds 200 `
    -ExitError {param($p) "Fan scenario process $($p.Id) exited early. $output"} -TimeoutError {"Fan scenario timed out. $output"}
Write-Host "Three-player $Control evidence $output"
try {
    foreach ($role in 'Host','Client1','Client2') {
        $url = if ($role -eq 'Host') {'/Game/Lockdown/Generated/Maps/L_Demo?listen?Name=Host'} else {
            '127.0.0.1:{0}?Name={1}?LDWire={2}?LDProduct={3}?LDCatalog={4}' -f $harness.Port,$role,$harness.Wire,$harness.Version,$harness.Digest
        }
        Start-LDDemoRole -Harness $harness -Role $role -Url $url -Arguments {
            param($user,$log)
            $extra = if ($role -eq 'Host') {"-port=$($harness.Port) -LDDevGrowthFixture"} else {''}
            if ($ProjectileSpeedCmPerSec -gt 0) {$extra += " -LDFanSpeed=$ProjectileSpeedCmPerSec"}
            if ($CaptureFrames) {$extra += ' -LDFanScreenshots'}
            if ($Control -eq 'Pull') {$extra += ' -LDFanPull'}
            '-unattended -nop4 -nosound -windowed -RenderOffScreen -ResX=960 -ResY=540 -ExecCmds="t.MaxFPS 45,r.Streaming.PoolSize 384" -multihome=127.0.0.1 -UserDir="{0}" -LDDemoCombatProbe -LDDemoCombatRole={1} -LDDemoCombatOutput="{2}" -abslog="{3}" -LDThreePlayerFan -LDFanDuel {4}' -f $user,$role,$launch.ProbeOutput,$log,$extra
        }
        if ($role -eq 'Host') { Wait-LDDemoEvidence -Harness $harness -Names @('HostReady.json') }
    }
    Wait-LDDemoEvidence -Harness $harness -Names @('Host.json','Client1.json','Client2.json')
    foreach ($role in 'Host','Client1','Client2') {
        $report = Read-LDDemoReport -Harness $harness -Name "$role.json"
        if (!$report.passed -or $report.cards_installed -ne 2) {throw "$role fan scenario failed. $output"}
    }
    Stop-LDDemoClients -Harness $harness -Message 'Fan scenario complete' -ExitError "Client exit failed. $output"
    Stop-LDDemoHost -Harness $harness
    $speedArg = @()
    if ($ProjectileSpeedCmPerSec -gt 0) { $speedArg += $ProjectileSpeedCmPerSec }
    & python -B (Join-Path $PSScriptRoot 'VerifyThreePlayerFan.py') $output @speedArg
    if ($LASTEXITCODE -ne 0) {throw "Fan verification failed. $output"}
    if (@(Get-LDDemoLogErrors -Harness $harness).Count) {throw "Fan scenario logged an error. $output"}
} finally {
    Close-LDDemoHarness -Harness $harness
}
