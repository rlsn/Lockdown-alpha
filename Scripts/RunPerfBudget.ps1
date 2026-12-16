[CmdletBinding()]
param([string]$EngineRoot, [string]$PackageRoot,
    [ValidateRange(1280,3840)][int]$Width=1920, [ValidateRange(720,2160)][int]$Height=1080,
    [ValidateRange(120,900)][int]$TimeoutSeconds=600,
    # Presents to a visible window like a player's session; the default renders off screen without taking focus.
    [switch]$Visible,
    # Plays a real match against the most AI a room takes (Development phase, the Host's game camera) instead of the Lobby field.
    [switch]$Match,
    # P3-F real-load pacing: a real match with real audio through the R1 rest entry and exit and into the final field's barrage
    # of at least six contenders; reports the transitions' worst frame and the barrage's 99th percentile against proposed
    # thresholds (no approved number exists, so they are never gated). Implies -Match and -Audio; replaces the crowd windows.
    [switch]$Pacing,
    # Runs with the real audio device instead of -nosound (always on with -Pacing).
    [switch]$Audio,
    # Records an Unreal Insights CPU trace (PerfBudget.utrace) of the whole run for attributing the frame time.
    [switch]$Trace,
    # Extra command-line arguments for an A/B comparison, e.g. '-ExecCmds="r.Lumen.HardwareRayTracing 0"'.
    [string]$ExtraArguments)
. (Join-Path $PSScriptRoot 'Common.ps1')
. (Join-Path $PSScriptRoot 'DemoEntry.ps1')
Assert-LDDemoInputs
if ($Pacing) { $Match = [switch]$true; $Audio = [switch]$true }
$output = New-LDArtifactDirectory ($(if ($PackageRoot) { 'DemoPerfBudget-Packaged' } else { 'DemoPerfBudget' }) + $(if ($Pacing) { '-Pacing' } elseif ($Match) { '-Match' } else { '' }) + "-$Width`x$Height")
$launch = Get-LDGameLaunch -EngineRoot $EngineRoot -PackageRoot $PackageRoot -Output $output
$user = Join-Path $output 'User'
New-Item -ItemType Directory -Path $user | Out-Null
$window = if ($Visible) { '-windowed' } else { '-windowed -RenderOffScreen' }
$sound = if ($Audio) { '' } else { ' -nosound' }
# Pacing drives the timeline with the Listen Host's DEV skips (opening build, stage ends, the early final).
$modeArguments = $(if ($Match) { ' -LDDemoPerfBudgetMatch' } else { '' }) + $(if ($Pacing) { ' -LDDemoPerfBudgetPacing -LDDevGrowthFixture' } else { '' })
$arguments = '-unattended -nop4{0} {1} -ForceRes -ResX={2} -ResY={3} -UserDir="{4}" -LDDemoPerfBudget -LDDemoPerfBudgetOutput="{5}" -abslog="{6}"{7}' -f $sound,$window,$Width,$Height,$user,$launch.ProbeOutput,(Join-Path $output 'PerfBudget.log'),($modeArguments + $(if ($Trace) { ' -trace=cpu,frame,bookmark -statnamedevents -tracefile="{0}"' -f (Join-Path $output 'PerfBudget.utrace') } else { '' }) + $(if ($ExtraArguments) { ' ' + $ExtraArguments } else { '' }))
$method = if ($Pacing) { 'DEV real-load pacing fixture in a real Demo match (Listen Host, the most AI a room takes, real audio, high preset): the R1 rest entry and exit transitions (worst frame) and the final field barrage of at least six contenders (99th percentile), against proposed thresholds that are reported, not gated' }
    elseif ($Match) { 'DEV frame budget fixture in a real Demo match (Listen Host, 3 AI, Development phase): the Host game camera, uncapped, the match alone and with a crowd of every contender seat and camp tier at the low and high presets' }
    else { 'DEV frame budget fixture in the Demo map Lobby (Listen Host): game camera over open floor, uncapped, empty field and a crowd of every contender seat and camp tier at the low and high presets' }
@{display=(Get-LDDisplayEnvironment);sourceRevision=(git rev-parse HEAD);sourceDirty=[bool](git status --porcelain);packaged=$launch.Packaged;package=$launch.Package;width=$Width;height=$Height;visible=[bool]$Visible;match=[bool]$Match;pacing=[bool]$Pacing;audio=[bool]$Audio;extraArguments=$ExtraArguments
    method=$method} |
    ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $output 'Environment.json') -Encoding utf8
$process = Start-Process -FilePath $launch.Binary -ArgumentList (Format-LDGameArguments -Launch $launch -Url ((Get-LDDemoMaps)[1] + '?listen') -Arguments $arguments) -WindowStyle Hidden -PassThru
try {
    if (-not $process.WaitForExit($TimeoutSeconds * 1000)) { throw "Frame budget fixture timed out: $output" }
    Complete-LDGameEvidence $launch
    $reportPath = Join-Path $output 'PerfBudget.json'
    if (-not (Test-Path -LiteralPath $reportPath)) { throw "Missing frame budget report: $output" }
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    if ($process.ExitCode -ne 0 -or -not $report.passed -or @($report.checks | Where-Object { -not $_.passed }).Count) { throw "Frame budget measurement failed: $reportPath" }
    $mode = if ($launch.Packaged) { 'packaged' } else { 'editor -game (editor overhead included; the packaged result is authoritative)' }
    if ($Pacing) {
        if ($report.mode -ne 'pacing' -or -not $report.audio) { throw "The pacing measurement did not run a real-audio pacing match: $reportPath" }
        $windows = @($report.pacing)
        foreach ($name in @('rest_entry','rest_exit','final_barrage')) {
            if (@($windows | Where-Object { $_.name -eq $name }).Count -ne 1) { throw "The pacing measurement has no $name window: $reportPath" }
        }
        $windows | Format-Table name, metric, frames, @{n='value';e={[math]::Round($_.value_ms,2)}}, @{n='max';e={[math]::Round($_.frame_max_ms,2)}},
            @{n='p99';e={[math]::Round($_.frame_p99_ms,2)}}, @{n='mean';e={[math]::Round($_.frame_mean_ms,2)}},
            @{n='proposed';e={[math]::Round($_.proposed_threshold_ms,2)}}, within_proposed, shader_compile_frames -AutoSize | Out-String | Write-Host
        # No approved budget exists for a transition's worst frame or the barrage's tail (docs/systems/VERIFICATION.md): the
        # proposed thresholds are reported for the PO's decision and never fail the run.
        foreach ($entry in $windows) {
            if (-not $entry.within_proposed) { Write-Warning ("{0} {1} {2:N2} ms is over the PROPOSED (not approved, not gated) {3:N2} ms" -f $entry.name, $entry.metric, $entry.value_ms, $entry.proposed_threshold_ms) }
            if ($entry.shader_compile_frames -gt 0) { Write-Warning ("{0} overlapped {1} shader-compiling frames; its numbers include the compiler" -f $entry.name, $entry.shader_compile_frames) }
        }
        Write-Host "DEV-only real-load pacing measured on this machine ($mode, $($report.width)x$($report.height), $($report.adapter)); thresholds are proposals awaiting approval. Evidence: $output"
        return
    }
    $primers = @($report.primers)
    if ($primers.Count -ne 2) { throw "Frame budget measurement did not prime both quality tiers: $reportPath" }
    foreach ($tier in @('low','high')) {
        $primer = @($primers | Where-Object { $_.tier -eq $tier })
        if ($primer.Count -ne 1 -or $primer[0].elapsed_seconds -lt 4 -or $primer[0].frames -lt 1) {
            throw "Frame budget measurement did not prime $tier with the crowd for four seconds: $reportPath"
        }
    }
    $report.windows | Format-Table tier, scene, frames, @{n='fps';e={[math]::Round($_.fps,1)}}, @{n='frame';e={[math]::Round($_.frame_ms,2)}},
        @{n='p95';e={[math]::Round($_.frame_p95_ms,2)}}, @{n='game';e={[math]::Round($_.game_ms,2)}}, @{n='render';e={[math]::Round($_.render_ms,2)}},
        @{n='rhi';e={[math]::Round($_.rhi_ms,2)}}, @{n='gpu';e={[math]::Round($_.gpu_ms,2)}}, budget_ms, within_budget -AutoSize | Out-String | Write-Host
    if (-not $report.budget_passed) { throw "The crowd exceeds the frame budget ($mode): $reportPath" }
    Write-Host "DEV-only frame budget passed on this machine ($mode, $($report.width)x$($report.height), $($report.adapter)). Evidence: $output"
}
finally {
    if (-not $process.HasExited) { Stop-Process -Id $process.Id; $process.WaitForExit() }
    Complete-LDGameEvidence $launch
}
