[CmdletBinding()]
param([string]$EngineRoot,[string]$PackageRoot,[ValidateRange(120,3600)][int]$TimeoutSeconds=2400,[switch]$Review,[string]$ExtraExec,
    [string]$Only,[switch]$Video,[switch]$Smoke,[switch]$Perf,[ValidateRange(1280,3840)][int]$Width=1920,[ValidateRange(720,2160)][int]$Height=1080,
    [ValidateRange(30,5000)][int]$PerfFrames=400,[switch]$AcceptSmoke,[string]$AimReference,[switch]$Trace,[ValidateRange(0,600)][double]$LobbyWait=0,
    [ValidateSet('','dx11','dx12')][string]$Rhi='',[string]$ExtraArgs)
# Rendered review captures of the aim indicators (docs/systems/VISION_AND_UI.md, aim preview) in a solo DEV room on L_Demo's
# sunlit street: Q ground 天女散花 aimed near, far and beyond its reach, E's flight corridor, the attack-move ring and the feet at
# rest (no ring), Q and W cast frames (the Cobalt gather and nova), a monster's cone warning, an announced airdrop and a showdown circle, then a shield up and the scoreboard pinned when the match
# is decided, its result and the room it returns to (no blur, no status icon left). Each aim shot checks its decals render.
# -Review hides the NoAI props and the local-only Fab effects and motions (THIRD_PARTY_ASSETS.md section 2), so an agent may
# look at those images; the full set is for a person.
# The fast check (docs/systems/VFX.md, 快速检查): every cell, or -Only <cell,cell>, as JPEG stills of its key frames (no frame
# sequence, showcase or ffmpeg); a cell whose precondition fails is reported skipped, only a failed check fails the run.
# -Smoke: the fixed hand-off gate (the four deliveries' own view, the ground warning charging with its cracks, fog on a killed
# unit and an overload on a living one with the aim up, the action bar, and the creation aim shapes: the
# board's face line, the bounce path, a push's end and wall-hit marker, the trap's ring and arrow), -Review
# always, into Artifacts/AimSmoke (overwritten) with smoke.html. -Video: the full frame sequences, the 8 s showcase
# (AimShowcase.mp4) and one mp4 per sequence (with -Only: those cells' clips).
# -Trace (with any mode): an Unreal Insights CPU trace of the whole run (AimCapture.utrace, as RunPerfBudget.ps1 -Trace records)
# for attributing the boot, the lobby-to-field transition and the stages' frame time.
# -Rhi dx11|dx12: the RHI to run (default: the project's, DX12); -Rhi dx11 runs the SM5 fallback a DX11-only GPU gets.
# -ExtraArgs '<switches>': appended to the game's command line (e.g. -LDAimNoPassWarm, the first-aim PSO comparison).
# -LobbyWait <s>: the room waits this long in its lobby before the match starts (a real room's wait; default 0.3 s), to
# measure the lobby-to-field transition as a player meets it. Each phase's longest frame is in AimCapture.json phase_frames.
# -Perf: the indicator's frame cost (Artifacts/ux-candidates/aim-vfx-redesign/perf/README.md) at -Width x -Height, uncapped and
# without vsync: each scenario (no mark, one of each delivery, the real fan, the worst realistic frame, the 32-row cap)
# -PerfFrames frames after a warm-up, then one ProfileGPU each for the pass's own GPU time (the M_LDAimTarget rows). No image;
# AimPerf.json and a table. The GPU is shared: a game left open alongside skews the numbers. -AimReference <package> (with
# -Perf): each scenario also paused and shot twice without UI, the pass as built (AB/<scenario>_new.png) and with that side
# copy (AB/<scenario>_ref.png; ImportAimDecal.ps1 -Target -TargetName -TargetHlsl builds one from other node code), for a
# shader change compared without run-to-run noise.
# Every -Smoke run is compared with this machine's accepted set (Scripts/AimSmokeCompare.py, Artifacts/AimSmoke-Accepted): a
# still that moved beyond run-to-run noise fails the run with a heat map beside it. -AcceptSmoke (alone) takes the last
# smoke stills as the accepted set once a person has looked at them; nothing is launched.
. (Join-Path $PSScriptRoot 'Common.ps1')
if($AcceptSmoke){
    $from=Join-Path (Get-LDProjectRoot) 'Artifacts/AimSmoke';$to=Join-Path (Get-LDProjectRoot) 'Artifacts/AimSmoke-Accepted'
    $stillsFound=@(Get-ChildItem -LiteralPath $from -Filter *.jpg -File -ErrorAction SilentlyContinue)
    if(-not $stillsFound.Count){throw "No smoke stills to accept in $from; run -Smoke first."}
    if(Test-Path -LiteralPath $to){Get-ChildItem -LiteralPath $to -Force | Remove-Item -Recurse -Force}else{New-Item -ItemType Directory -Path $to | Out-Null}
    $stillsFound | Copy-Item -Destination $to
    # Each still's mark boxes (<stem>.marks.json) go with it: the per-mark comparison reads the accepted boxes.
    Get-ChildItem -LiteralPath $from -Filter *.marks.json -File -ErrorAction SilentlyContinue | Copy-Item -Destination $to
    Write-Host "Accepted $($stillsFound.Count) smoke stills: $to"
    return
}
. (Join-Path $PSScriptRoot 'DemoEntry.ps1')
Assert-LDDemoInputs
if($Smoke -and ($Video -or $Only)){throw '-Smoke is a fixed set of stills; it takes neither -Video nor -Only.'}
if($Perf -and ($Smoke -or $Video -or $Only -or $Review)){throw '-Perf measures the fixed scenarios alone; it takes no other mode.'}
$smokeCells='ground_own,directional_own,targeted_own,self_own,ground_enemy,reaction_fog,reaction_overload,icons,aim_board,aim_bounce,aim_knock,aim_trap'
if($Smoke){
    $Review=$true;$Only=$smokeCells
    $output=Join-Path (Get-LDProjectRoot) 'Artifacts/AimSmoke'
    # Emptied, not removed: a shell or viewer standing in the folder would lock its removal.
    if(Test-Path -LiteralPath $output){Get-ChildItem -LiteralPath $output -Force | Remove-Item -Recurse -Force}
    else{New-Item -ItemType Directory -Path $output | Out-Null}
} elseif($Perf) {
    $output=New-LDArtifactDirectory "AimPerf-$Width`x$Height"
} else {
    $output=New-LDArtifactDirectory $(if($Review){'AimCapture-Review'}else{'AimCapture'})
}
$stills=-not $Video -and -not $Perf
$started=Get-Date
$launch=Get-LDGameLaunch -EngineRoot $EngineRoot -PackageRoot $PackageRoot -Output $output
$log=Join-Path $output 'AimCapture.log'
$user=Join-Path $output 'User'
New-Item -ItemType Directory -Path $user | Out-Null
$arguments='-unattended -nop4 -nosound -windowed -RenderOffScreen -ExecCmds="t.MaxFPS 30{3}" -ForceRes -ResX={4} -ResY={5} -UserDir="{0}" -LDDevGrowthFixture -LDAimCaptureProbe -LDAimCaptureOutput="{1}" -abslog="{2}"' -f $user,$launch.ProbeOutput,$log,$(if($ExtraExec){','+$ExtraExec}else{''}),$(if($Perf){$Width}else{1920}),$(if($Perf){$Height}else{1080})
if($Review){$arguments+=' -LDAimCaptureReview'}
if($Only){$arguments+=' -LDAimCaptureOnly='+(($Only -split ',' | ForEach-Object {$_.Trim()} | Where-Object {$_}) -join ',')}
if($stills){$arguments+=' -LDAimCaptureStills'}
if($Smoke){$arguments+=' -LDAimCaptureSmoke'}
if($Perf){$arguments+=" -LDAimCapturePerf -LDAimCapturePerfFrames=$PerfFrames"}
if($LobbyWait -gt 0){$arguments+=" -LDAimCaptureLobbyWait=$LobbyWait"}
if($Rhi){$arguments+=" -$Rhi"}
if($ExtraArgs){$arguments+=' '+$ExtraArgs}
if($Trace){$arguments+=' -trace=cpu,frame,bookmark,loadtime -statnamedevents -tracefile="{0}"' -f (Join-Path $output 'AimCapture.utrace')}
if($AimReference){if(-not $Perf){throw '-AimReference goes with -Perf.'};$arguments+=" -LDAimCaptureRef=$AimReference"}
$process=$null
try {
    $process=Start-Process -FilePath $launch.Binary -ArgumentList (Format-LDGameArguments -Launch $launch -Url '/Game/Lockdown/Generated/Maps/L_Demo?Name=AimCapture' -Arguments $arguments) -WindowStyle Hidden -PassThru
    if(-not $process.WaitForExit($TimeoutSeconds*1000)){throw "Aim capture timed out: $output"}
    Complete-LDGameEvidence $launch
    $report=Join-Path $output 'AimCapture.json'
    if(-not (Test-Path -LiteralPath $report)){throw "Aim capture wrote no report: $output"}
    $r=Get-Content -LiteralPath $report -Raw | ConvertFrom-Json
    if($Perf){
        # The pass's own GPU time: the M_LDAimTarget rows of each scenario's ProfileGPU table (the log between its markers).
        $lines=Get-Content -LiteralPath $log
        $pass=@{};$name=$null
        foreach($line in $lines){
            if($line -match 'LD_AIM_PERF_PROFILE_BEGIN (\S+)'){$name=$Matches[1];$pass[$name]=New-Object System.Collections.Generic.List[string];continue}
            if($line -match 'LD_AIM_PERF_PROFILE_END'){$name=$null;continue}
            if($name -and $line -match 'PostProcessMaterial \S+ Material=M_LDAimTarget'){$pass[$name].Add(($line -replace '^.*?LogRHI: (Display: )?','').Trim())}
        }
        $rows=foreach($row in @($r.perf)){
            $text=if($pass.ContainsKey($row.scenario)-and $pass[$row.scenario].Count){[string]$pass[$row.scenario][0]}else{''}
            # The row's last time is the inclusive one (the pass's draw).
            $times=[regex]::Matches($text,'([0-9]+\.[0-9]+) ms')
            $passMs=if($times.Count){[double]$times[$times.Count-1].Groups[1].Value}else{0.}
            Add-Member -InputObject $row -NotePropertyName pass_ms -NotePropertyValue $passMs -Force
            Add-Member -InputObject $row -NotePropertyName pass_row -NotePropertyValue $text -Force
            $row
        }
        $rows | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $output 'AimPerf.json') -Encoding utf8
        $rows | Format-Table scenario,shown,frames,@{n='frame';e={'{0:N2}' -f $_.frame_ms_mean}},@{n='p95';e={'{0:N2}' -f $_.frame_ms_p95}},
            @{n='p99';e={'{0:N2}' -f $_.frame_ms_p99}},@{n='gpu';e={'{0:N2}' -f $_.gpu_ms_mean}},@{n='gpu95';e={'{0:N2}' -f $_.gpu_ms_p95}},
            @{n='pass';e={'{0:N3}' -f $_.pass_ms}},@{n='game';e={'{0:N2}' -f $_.game_ms_mean}},@{n='tick_us';e={'{0:N1}' -f (1000*$_.carrier_tick_ms_mean)}},
            @{n='present_us';e={'{0:N1}' -f (1000*$_.present_ms_mean)}} -AutoSize | Out-String | Write-Host
        if(Test-Path -LiteralPath $user){Remove-Item -LiteralPath $user -Recurse -Force}
    } elseif($Video){
        $frames=Join-Path $output 'Showcase'
        # Not $video: PowerShell names are case-blind, and a string assigned to the -Video switch throws.
        $showcaseVideo=Join-Path $output 'AimShowcase.mp4'
        if(Test-Path -LiteralPath (Join-Path $frames '00000.png')){
            & ffmpeg -y -loglevel error -framerate 30 -i (Join-Path $frames '%05d.png') -c:v libx264 -preset slow -crf 18 -pix_fmt yuv420p $showcaseVideo
            if($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $showcaseVideo)){throw "The showcase video did not encode: $output"}
        } elseif(-not $Only){throw "The showcase wrote no frames: $output"}
        # The four deliveries' sequences (own and enemy view: aim, windup, release), on the sunlit paving and in the shade (_dark),
        # and the enemy views at the game's own windup length (_real, sunlit only), one 30 fps clip each.
        $deliveries=@('ground_own','directional_own','self_own','targeted_own','ground_enemy','directional_enemy','self_enemy','targeted_enemy')
        $real=@('ground_enemy_real','directional_enemy_real','self_enemy_real','targeted_enemy_real','self_own_real')
        foreach($sequence in @($deliveries + ($deliveries|ForEach-Object{$_+'_dark'}) + $real)){
            $frames=Join-Path $output $sequence
            if(-not (Test-Path -LiteralPath (Join-Path $frames '00000.png'))){
                # A cell not run has no field (strict mode throws on reading it): with -Only every unrun one is skipped.
                if($Only){continue}
                $cell=$r.cells.PSObject.Properties[$sequence]
                if($cell -and $cell.Value.status -eq 'skipped'){continue}
                throw "The $sequence sequence wrote no frames: $output"
            }
            & ffmpeg -y -loglevel error -framerate 30 -i (Join-Path $frames '%05d.png') -c:v libx264 -preset slow -crf 18 -pix_fmt yuv420p (Join-Path $output "$sequence.mp4")
            if($LASTEXITCODE -ne 0){throw "The $sequence clip did not encode: $output"}
        }
    } else {
        # The probe writes JPEG stills itself; a PNG left behind (an engine without the screenshot delegate) is converted here.
        foreach($png in @(Get-ChildItem -LiteralPath $output -Filter *.png -File)){
            & ffmpeg -y -loglevel error -i $png.FullName -q:v 3 ([IO.Path]::ChangeExtension($png.FullName,'.jpg'))
            if($LASTEXITCODE -eq 0){Remove-Item -LiteralPath $png.FullName}
        }
        if(Test-Path -LiteralPath $user){Remove-Item -LiteralPath $user -Recurse -Force}
        # Each mechanics clip's strip (<stem>_NN.jpg, a frame about 50 ms of game time apart) as one mp4 beside it, at
        # 20 fps (about real time), when ffmpeg is on the path.
        if(Get-Command ffmpeg -ErrorAction SilentlyContinue){
            $strips=@(Get-ChildItem -LiteralPath $output -Filter *_??.jpg -File | Where-Object {$_.BaseName -match '^(.+)_(\d\d)$'} |
                Group-Object {$_.BaseName -replace '_\d\d$',''} | Where-Object {$_.Count -ge 6})
            foreach($strip in $strips){
                $clip=Join-Path $output ($strip.Name+'.mp4')
                & ffmpeg -y -loglevel error -framerate 20 -start_number 0 -i (Join-Path $output ($strip.Name+'_%02d.jpg')) -c:v libx264 -preset slow -crf 18 -pix_fmt yuv420p $clip
                if($LASTEXITCODE -ne 0){Write-Warning "The $($strip.Name) clip did not encode."}
            }
        }
    }
    $wall=((Get-Date)-$started).TotalSeconds
    Write-Host ('Phases (s): ' + (($r.phases.PSObject.Properties | ForEach-Object {'{0} {1:N1}' -f $_.Name,[double]$_.Value}) -join ', ') + ('; script wall {0:N0}' -f $wall))
    # A cell's optional fields (a passed cell has no reason).
    function Get-CellField($cell,$name){$p=$cell.PSObject.Properties[$name];if($p){$p.Value}else{''}}
    foreach($cell in $r.cells.PSObject.Properties){
        Write-Host ('  {0,-22} {1,-8} {2,6:N1}s {3}' -f $cell.Name,$cell.Value.status,[double](Get-CellField $cell.Value 'seconds'),(Get-CellField $cell.Value 'reason'))
    }
    $changed=$false
    # A smoke still with no accepted counterpart yet (a cell added since the last -AcceptSmoke) is new: listed, never a change.
    $newStills=@()
    if($Smoke){
        $acceptedRoot=Join-Path (Get-LDProjectRoot) 'Artifacts/AimSmoke-Accepted'
        if(Test-Path -LiteralPath $acceptedRoot){
            $newStills=@(Get-ChildItem -LiteralPath $output -Filter *.jpg -File | Where-Object {$_.Name -notmatch '_diff' -and -not (Test-Path -LiteralPath (Join-Path $acceptedRoot $_.Name))} | ForEach-Object {$_.Name})
        }
        foreach($still in $newStills){Write-Host ('  {0,-28} new      no accepted still yet (take it with -AcceptSmoke once looked at)' -f $still)}
    }
    if($Smoke -and $r.passed){
        & python -B (Join-Path $PSScriptRoot 'AimSmokeCompare.py') --current $output
        if($LASTEXITCODE -eq 2){$changed=$true}elseif($LASTEXITCODE -ne 0){throw "The smoke comparison failed ($LASTEXITCODE). Evidence: $output"}
    }
    if($Smoke){
        $compare=Join-Path $output 'compare.json'
        $diffRows=@(if(Test-Path -LiteralPath $compare){foreach($row in @(Get-Content -LiteralPath $compare -Raw | ConvertFrom-Json)){'<tr><td>{0}</td><td class="{1}">{1}</td><td>{2}</td></tr>' -f $row.still,$(if($row.status -eq 'same'){'passed'}else{'failed'}),[Net.WebUtility]::HtmlEncode("$($row.mean) / $($row.share_over_48) %")}})
        $diffRows+=@(foreach($still in $newStills){'<tr><td>{0}</td><td class="skipped">new</td><td>无已接受版本</td></tr>' -f $still})
        $rows=foreach($cell in $r.cells.PSObject.Properties){'<tr><td>{0}</td><td class="{1}">{1}</td><td>{2:N1} s</td><td>{3}</td></tr>' -f $cell.Name,$cell.Value.status,[double](Get-CellField $cell.Value 'seconds'),[Net.WebUtility]::HtmlEncode([string](Get-CellField $cell.Value 'reason'))}
        $tiles=foreach($image in @(Get-ChildItem -LiteralPath $output -Filter *.jpg -File | Sort-Object Name)){'<figure><img src="{0}"><figcaption>{0}</figcaption></figure>' -f $image.Name}
        $phases=($r.phases.PSObject.Properties | ForEach-Object {'{0} {1:N1} s' -f $_.Name,[double]$_.Value}) -join ' · '
        $html=@"
<!DOCTYPE html><html lang="zh"><head><meta charset="utf-8"><title>Aim smoke</title><style>
body{margin:16px;background:#15171c;color:#e8e8e8;font:14px system-ui,sans-serif}table{border-collapse:collapse;margin:8px 0 16px}
td{padding:3px 12px;border-bottom:1px solid #333}.passed{color:#6fd37a}.failed{color:#ff6b6b}.skipped{color:#e6c35c}
main{display:grid;grid-template-columns:repeat(3,1fr);gap:10px}figure{margin:0}img{width:100%;display:block}figcaption{font-size:12px;color:#aaa;padding:2px 0}
</style></head><body><p>$(if($r.passed){'通过'}else{'失败：'+[Net.WebUtility]::HtmlEncode([string]$r.error)}) · $phases · 脚本总耗时 $('{0:N0}' -f $wall) s</p>
<table>$($rows -join '')</table><p>与已接受版本对比（平均差 / 超过 48 的像素占比）</p><table>$($diffRows -join '')</table><main>$($tiles -join '')</main></body></html>
"@
        Set-Content -LiteralPath (Join-Path $output 'smoke.html') -Value $html -Encoding utf8
    }
    $bytes=(Get-ChildItem -LiteralPath $output -Recurse -File | Measure-Object Length -Sum).Sum
    Write-Host ('Output {0:N1} MB: {1}' -f ($bytes/1MB),$output)
    if($stills -and $bytes -gt 50MB){Write-Warning 'The stills path wrote more than 50 MB.'}
    $errors=@(Select-String -LiteralPath $log -Pattern 'Fatal error|Assertion failed|LD_DEMO_AUTHORITY_FAULT|LD_AIM_DECALS_NOT_RENDERING')
    if($errors.Count){throw "Aim capture logged an error: $($errors[0].Line). Evidence: $output"}
    if(-not $r.passed){throw "Aim capture failed: $($r.error). Evidence: $output"}
    if($changed){throw "Smoke stills changed against the accepted set (see above). Evidence: $output\smoke.html"}
    Write-Host "Aim preview captured ($(@($r.screenshots).Count) shots); inspect visually: $output$(if($Smoke){'\smoke.html'})"
} finally {
    if($process -and -not $process.HasExited){Stop-Process -Id $process.Id}
}
