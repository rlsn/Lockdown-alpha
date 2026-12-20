[CmdletBinding()]
param([string]$EngineRoot, [string]$PackageRoot, [ValidateRange(120,1500)][int]$TimeoutSeconds=600,
    # Optional engine packet simulation for both roles, e.g. '-PktLag=60 -PktLagVariance=15'.
    [ValidatePattern('^-Pkt(Lag|LagVariance|Loss|Dup|Order)=\d+( -Pkt(Lag|LagVariance|Loss|Dup|Order)=\d+)*$')][string]$NetEmulation,
    [ValidateSet('720p','1080p')][string]$Resolution='720p')
# DEV-only network proof of the creations (Probes/LDNetCreationProbe.cpp): a participating Listen Host (with the DEV growth
# fixture) raises a wall, a spring trap, a board, a tape and two stakes beside its one owning client, knocks the client onto
# the trap and into a wall. The client judges what its own connection shows of each (the creation reaches it, its view
# relay presents it in the hostile tint and the authority's pose, the rise and laying warnings, the sprung plate, its own
# body's push flag and samples) and takes four rendered stills
# per moment. Both logs, both reports and the stills land in one Artifacts folder; any missing piece fails the run.
. (Join-Path $PSScriptRoot 'Common.ps1')
. (Join-Path $PSScriptRoot 'DemoEntry.ps1')
Assert-LDDemoInputs
$output = New-LDArtifactDirectory ($(if ($PackageRoot) { 'NetCreations-Packaged' } else { 'NetCreations' }) +
    $(if ($NetEmulation) { '-NetEmulated' } else { '' }))
$resolutionArguments = if ($Resolution -eq '1080p') { '-ForceRes -ResX=1920 -ResY=1080' } else { '-ResX=1280 -ResY=720' }
$launch = Get-LDGameLaunch -EngineRoot $EngineRoot -PackageRoot $PackageRoot -Output $output
$harness = New-LDDemoHarness -Launch $launch -TimeoutSeconds $TimeoutSeconds -PollMilliseconds 250 `
    -ExitError { param($process) "Net creation process exited before its evidence completed: PID $($process.Id). Evidence: $output" } `
    -TimeoutError { "Net creation evidence timed out: $output" }
$evidence = $launch.ProbeOutput
$port = $harness.Port
$roles = @('Host','Client1')
# The moments the Host runs, in order (NetMoment-NN.json); the client writes four stills of each.
$moments = @('wall','trap','board','tape','stake','wall_knock')
$requiredChecks = @{
    Host = @('Net')
    Client1 = @('Net','Proxy','Tint','Pose','Warning','Knock','Rubber','Removal')
}
$fixtureSwitch = '-LDDevGrowthFixture'

function Start-NetRole {
    param([string]$Role,[string]$Url)
    Start-LDDemoRole -Harness $harness -Role $Role -Url $Url -Arguments {
        param($user, $log)
        $extra = if ($Role -eq 'Host') { "-port=$port $fixtureSwitch" } else { '' }
        $arguments = ('-unattended -nop4 -nosound -multihome=127.0.0.1 -windowed -RenderOffScreen -ExecCmds="t.MaxFPS 30" {0} {1} -UserDir="{2}" ' +
            '-LDNetCreationProbe -LDNetCreationRole={3} -LDNetCreationTimeout={4} -LDNetCreationOutput="{5}" -abslog="{6}"') -f
            $resolutionArguments,$extra,$user,$Role,$TimeoutSeconds,$evidence,$log
        if ($NetEmulation) { $arguments += " $NetEmulation" }
        $arguments
    }
}

$problems = [Collections.Generic.List[string]]::new()
try {
    Start-NetRole 'Host' '/Game/Lockdown/Generated/Maps/L_Demo?listen?Name=NetCreationHost'
    Wait-LDDemoEvidence -Harness $harness -Names @('HostReady.json')
    $url = '127.0.0.1:{0}?Name=NetCreationClient1?LDWire={1}?LDProduct={2}?LDCatalog={3}' -f $port,$harness.Wire,$harness.Version,$harness.Digest
    Start-NetRole 'Client1' $url
    Wait-LDDemoEvidence -Harness $harness -Names @('Host.json','Client1.json')
    $reports = @{}
    foreach ($role in $roles) {
        $report = Read-LDDemoReport -Harness $harness -Name "$role.json"
        $reports[$role] = $report
        if ($report.role -ne $role -or -not $report.dev_probe) { $problems.Add("$role report is not this probe's") }
        foreach ($row in @($report.checks | Where-Object { -not $_.passed })) {
            $detail = if ($row.PSObject.Properties['detail'] -and $row.detail) { " ($($row.detail))" } else { '' }
            $problems.Add("$role [$($row.id)] $($row.name)$detail")
        }
        foreach ($id in $requiredChecks[$role]) {
            if (@($report.checks | Where-Object { $_.id -eq $id }).Count -eq 0) { $problems.Add("$role report lacks its $id checks") }
        }
    }
    if ($reports['Host'].growth_fixture -ne $true -or $reports['Client1'].growth_fixture -ne $false) {
        $problems.Add('Only the Host may run with the DEV growth fixture')
    }
    if (@($reports['Client1'].moments).Count -ne $moments.Count) {
        $problems.Add("Client1 watched $(@($reports['Client1'].moments).Count) of $($moments.Count) moments")
    }
    for ($index = 0; $index -lt $moments.Count; $index++) {
        for ($still = 0; $still -lt 4; $still++) {
            $name = '{0:D2}_{1}_{2}.jpg' -f $index,$moments[$index],$still
            $image = Join-Path $evidence $name
            if (-not (Test-Path -LiteralPath $image) -or (Get-Item -LiteralPath $image).Length -le 0) { $problems.Add("Missing client still $name") }
        }
    }
    Stop-LDDemoClients -Harness $harness -Message 'Disconnect owning clients' -ExitError "Owning client did not exit cleanly: $output"
    Stop-LDDemoHost -Harness $harness
}
finally {
    Close-LDDemoHarness -Harness $harness
}

# Both logs: engine and net errors and the fixture switch.
$hostLog = Join-Path $output 'Host.log'
$clientLog = Join-Path $output 'Client1.log'
foreach ($log in @($hostLog,$clientLog)) { if (-not (Test-Path -LiteralPath $log)) { $problems.Add("Missing log $(Split-Path $log -Leaf)") } }
$netErrors = @(Get-ChildItem -LiteralPath $output -Filter '*.log' -File | Select-String -Pattern 'LogNet: Error:|LogNetTraffic: Error:')
$otherErrors = @(Get-LDDemoLogErrors -Harness $harness -Pattern 'Fatal error|Assertion failed|Log(Temp|LD\w+): Error:|LD_DEMO_AUTHORITY_FAULT|LD_OBSERVATION_PROTOCOL_REJECTED')
if ($netErrors.Count) { $problems.Add("$($netErrors.Count) LogNet error line(s), first: $($netErrors[0].Line)") }
if ($otherErrors.Count) { $problems.Add("$($otherErrors.Count) engine/authority error line(s), first: $($otherErrors[0].Line)") }
if ((Test-Path -LiteralPath $hostLog) -and -not (Select-String -LiteralPath $hostLog -Pattern 'LD_DEV_FIXTURE_ACTIVE' -Quiet)) {
    $problems.Add('The DEV growth fixture was not active on the Host')
}
Assert-LDNetEmulationApplied -Output $output -Roles $roles -NetEmulation $NetEmulation

$summary = [ordered]@{
    passed = $problems.Count -eq 0
    problems = @($problems)
    net_error_lines = $netErrors.Count
    other_error_lines = $otherErrors.Count
    net_emulation = $NetEmulation
    moments = $moments
}
$summary | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $output 'NetCreations.json') -Encoding UTF8
$clientReport = Join-Path $output 'Client1.json'
if (Test-Path -LiteralPath $clientReport) {
    $rows = (Get-Content -LiteralPath $clientReport -Raw -Encoding UTF8 | ConvertFrom-Json).moments
    $rows | ForEach-Object {
        '{0:D2} {1,-11} view={2} proxy={3} enemy_tint={4} yaw_err={5:N1} warn={6}({7}ms) sprung={8} hit={9} shoved={10} knock={11} jumps={12} hp {13}->{14}' -f
            [int]$_.index,$_.name,$_.view_seen,$_.proxy_seen,$_.enemy_tint,[double]$_.yaw_error_deg,$_.warning_seen,$_.warning_max_ms,
            $_.sprung_seen,$_.hit,$_.shoved_flag_seen,$_.knock_motion_seen,$_.jumps,$_.hp_start_p2,$_.hp_min_p2
    } | Write-Host
}
Write-Host "LogNet errors: $($netErrors.Count); other errors: $($otherErrors.Count)."
if ($problems.Count) {
    throw ("Net creation proof failed ($($problems.Count)):`n  " + ($problems -join "`n  ") + "`nEvidence: $output")
}
Write-Host "DEV-only net creation proof passed over a real owning connection. Stills and logs: $output"
