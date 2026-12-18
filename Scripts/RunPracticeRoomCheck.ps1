[CmdletBinding()]
param([string]$EngineRoot, [string]$PackageRoot, [ValidateRange(30,300)][int]$TimeoutSeconds=300, [switch]$CaptureHost, [switch]$ConcurrentVfx)
. (Join-Path $PSScriptRoot 'Common.ps1')
. (Join-Path $PSScriptRoot 'DemoEntry.ps1')
$output = New-LDArtifactDirectory $(if ($PackageRoot) { 'PracticeRoom-Packaged' } else { 'PracticeRoom-Editor' })
$launch = Get-LDGameLaunch -EngineRoot $EngineRoot -PackageRoot $PackageRoot -Output $output
$harness = New-LDDemoHarness -Launch $launch -TimeoutSeconds $TimeoutSeconds -ExitError {
    param($process) "Practice process $($process.Id) exited with $($process.ExitCode). Evidence $output"
} -TimeoutError { "Practice room timed out. Evidence $output" }

function Start-PracticeRole([string]$Role, [string]$Url) {
    Start-LDDemoRole -Harness $harness -Role $Role -Url $Url -Arguments {
        param($user, $log)
        $render = if ($CaptureHost -and $Role -eq 'Host') { '-windowed -RenderOffscreen -ForceRes -d3d12 -ResX=1600 -ResY=900 -LDPracticeCapture' } else { '-nullrhi' }
        if ($ConcurrentVfx -and -not ($CaptureHost -and $Role -eq 'Host')) { $render = '-windowed -RenderOffScreen -ForceRes -ResX=1280 -ResY=720' }
        if ($ConcurrentVfx) { $render += ' -LDPracticeConcurrentVfx -DisablePlugins=AllToolsets,ModelContextProtocol,Fab -DisablePython' }
        $portOption = if ($Role -eq 'Host') { "-port=$($harness.Port)" } else { '' }
        '-unattended -nop4 -nosound -NoSplash -multihome=127.0.0.1 -ExecCmds="t.MaxFPS 40" {0} {1} -UserDir="{2}" -LDPracticeRoomProbe -LDDemoWorldRoomRole={3} -LDDemoWorldRoomTimeout={4} -LDDemoWorldRoomOutput="{5}" -abslog="{6}"' -f $render,$portOption,$user,$Role,$TimeoutSeconds,$launch.ProbeOutput,$log
    }
}

try {
    Start-PracticeRole 'Host' '/Game/Lockdown/Generated/Maps/L_Demo?listen?LDName=Host'
    Wait-LDDemoEvidence -Harness $harness -Names @('HostReady.json')
    foreach ($role in @('Client1','Client2')) {
        $url = '127.0.0.1:{0}?LDName={1}?LDWire={2}?LDProduct={3}?LDCatalog={4}' -f $harness.Port,$role,$harness.Wire,$harness.Version,$harness.Digest
        Start-PracticeRole $role $url
    }
    Wait-LDDemoEvidence -Harness $harness -Names @('Host.json','Client1.json','Client2.json')
    $reports = foreach ($role in @('Host','Client1','Client2')) {
        $r = Read-LDDemoReport -Harness $harness -Name "$role.json"
        if (!$r.passed -or $r.role -ne $role -or $r.field_ids.Count -ne 9 -or
            ($launch.Packaged -and !$r.cooked_ordinary_menu_blocked)) { throw "Practice verification failed on $role. Evidence $output" }
        if ($ConcurrentVfx -and (!$r.mutual_basic_blood -or $r.concurrent_death_fx -ne 4 -or $r.concurrent_death_decals -ne 4)) {
            throw "Concurrent combat VFX verification failed on $role. Evidence $output"
        }
        # P4-C: every role saw the strip and the room toggles replicate; Client2 ran its budget cycle to the real L8.
        if (!$r.practice_strip -or !$r.practice_toggles -or $r.practice_reset_serial -lt 1 -or
            ($role -eq 'Client2' -and $r.practice_budget_level -lt 8)) { throw "Practice strip toggles failed on $role. Evidence $output" }
        # Phase 4R: Client2 went on to L16 and back down to exactly L8 (the level, its threshold XP and exactly L8's points,
        # all unspent after the rebuild).
        if ($role -eq 'Client2' -and ($r.practice_budget_peak_level -lt 16 -or $r.practice_budget_downgrade_level -ne 8 -or
            !$r.practice_budget_downgrade_exact_xp -or $r.practice_budget_downgrade_points_expected -lt 0 -or
            $r.practice_budget_downgrade_points -ne $r.practice_budget_downgrade_points_expected)) {
            throw "Practice L16 -> L8 downgrade failed on $role. Evidence $output"
        }
        # Phase 4R 模拟持章冲圈 AI: every role painted the runner's ring at the approved delivery radius (TURF.DeliveryRadiusCm)
        # around an AI seat's route and saw it torn down; the host watched the runner carry its badge away from its seat.
        if ($null -eq $r.practice_runner_ring_cm -or $r.practice_runner_ring_data_cm -le 0 -or
            $r.practice_runner_ring_cm -ne $r.practice_runner_ring_data_cm -or !$r.practice_runner_ai -or !$r.practice_runner_teardown) {
            throw "Practice emblem runner ring failed on $role. Evidence $output"
        }
        if ($role -eq 'Host' -and (!$r.practice_runner_carried -or $null -eq $r.practice_runner_rounds -or
            $null -eq $r.practice_runner_span_cm -or $r.practice_runner_moved_cm -lt 100)) {
            throw "Practice emblem runner round failed on $role. Evidence $output"
        }
        if ($role -eq 'Host' -and (@($r.monster_dummies).Count -ne 18 -or !$r.monster_engaged -or !$r.monster_attack_cue -or !$r.monster_respawned)) {
            throw "Monster dummy verification failed on $role. Evidence $output"
        }
        $r
    }
    $baseline = $reports[0]
    if (@($reports.owner | Select-Object -Unique).Count -ne 3) { throw "Owner identities overlapped. Evidence $output" }
    foreach ($r in $reports) {
        if ($r.lobby_generation -ne $baseline.lobby_generation -or $r.field_generation -ne $baseline.field_generation -or
            $r.return_generation -ne $baseline.return_generation -or (Compare-Object $baseline.field_ids $r.field_ids)) {
            throw "Room members disagree on roster or generation. Evidence $output"
        }
    }
    if ($CaptureHost) {
        $png = [IO.File]::ReadAllBytes((Join-Path $launch.ProbeOutput 'PracticeMenu.png'))
        $width = [Net.IPAddress]::NetworkToHostOrder([BitConverter]::ToInt32($png, 16))
        $height = [Net.IPAddress]::NetworkToHostOrder([BitConverter]::ToInt32($png, 20))
        if ($width -ne 1600 -or $height -ne 900) { throw "Unexpected host menu capture size ${width}x${height}. Evidence $output" }
        if (!(Test-Path -LiteralPath (Join-Path $launch.ProbeOutput 'PracticeMonsters.png'))) { throw "Missing monster dummy capture. Evidence $output" }
    }
    Stop-LDDemoHost -Harness $harness
    foreach ($client in @($harness.Processes | Select-Object -Skip 1)) {
        if (!$client.WaitForExit(30000) -or $client.ExitCode -ne 0) { throw "Client did not exit cleanly. Evidence $output" }
    }
    $errors = @(Get-LDDemoLogErrors -Harness $harness -Pattern 'Fatal error|Assertion failed|LD_DEMO_AUTHORITY_FAULT|LD_LOBBY_PROJECTION_REJECTED|LD_PUBLIC_MATCH_INVALID|LD_KILL_FEED_INVALID')
    if ($errors.Count) { throw "Practice run logged $($errors[0].Line). Evidence $output" }
    $runner = $reports[0]
    Write-Host "Three owners, six dummies, eighteen monster dummies that fight back and respawn, isolated skill costs and cooldowns, the practice strip's three toggles (real L8 check, L16 -> L8 rebuild, duel, block reset, sparring), the emblem runner (ring $($runner.practice_runner_ring_cm) cm, $($runner.practice_runner_rounds) round(s), last $($runner.practice_runner_outcome)) and round-trip travel verified. Evidence $output"
}
finally {
    Close-LDDemoHarness -Harness $harness
}
