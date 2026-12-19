[CmdletBinding()]
param([string]$EngineRoot,[string]$PackageRoot,[ValidateRange(120,1800)][int]$TimeoutSeconds=1200,[switch]$Review,[string]$ExtraExec)
# Rendered review captures of the aim indicators (docs/systems/VISION_AND_UI.md, aim preview) in a solo DEV room on L_Demo's
# sunlit street: Q ground 天女散花 aimed near, far and beyond its reach, E's flight corridor, the attack-move ring and the feet at
# rest (no ring), Q and W cast frames (the Cobalt gather and nova), a monster's cone warning, an announced airdrop and a showdown circle, then a shield up and the scoreboard pinned when the match
# is decided, its result and the room it returns to (no blur, no status icon left). Each aim shot checks its decals render.
# An 8 s showcase (240 frames on a fixed 30 fps step: aims, casts, a cone warning, an airdrop pillar and a showdown circle) is encoded with ffmpeg to AimShowcase.mp4 (H.264) beside the shots.
# -Review hides the NoAI props and the local-only Fab effects and motions (THIRD_PARTY_ASSETS.md section 2), so an agent may
# look at those images; the full set is for a person.
. (Join-Path $PSScriptRoot 'Common.ps1')
. (Join-Path $PSScriptRoot 'DemoEntry.ps1')
Assert-LDDemoInputs
$output=New-LDArtifactDirectory $(if($Review){'AimCapture-Review'}else{'AimCapture'})
$launch=Get-LDGameLaunch -EngineRoot $EngineRoot -PackageRoot $PackageRoot -Output $output
$log=Join-Path $output 'AimCapture.log'
$user=Join-Path $output 'User'
New-Item -ItemType Directory -Path $user | Out-Null
$arguments='-unattended -nop4 -nosound -windowed -RenderOffScreen -ExecCmds="t.MaxFPS 30{3}" -ForceRes -ResX=1920 -ResY=1080 -UserDir="{0}" -LDDevGrowthFixture -LDAimCaptureProbe -LDAimCaptureOutput="{1}" -abslog="{2}"' -f $user,$launch.ProbeOutput,$log,$(if($ExtraExec){','+$ExtraExec}else{''})
if($Review){$arguments+=' -LDAimCaptureReview'}
$process=$null
try {
    $process=Start-Process -FilePath $launch.Binary -ArgumentList (Format-LDGameArguments -Launch $launch -Url '/Game/Lockdown/Generated/Maps/L_Demo?Name=AimCapture' -Arguments $arguments) -WindowStyle Hidden -PassThru
    if(-not $process.WaitForExit($TimeoutSeconds*1000)){throw "Aim capture timed out: $output"}
    Complete-LDGameEvidence $launch
    $report=Join-Path $output 'AimCapture.json'
    if(-not (Test-Path -LiteralPath $report)){throw "Aim capture wrote no report: $output"}
    $r=Get-Content -LiteralPath $report -Raw | ConvertFrom-Json
    $frames=Join-Path $output 'Showcase'
    $video=Join-Path $output 'AimShowcase.mp4'
    if(Test-Path -LiteralPath (Join-Path $frames '00000.png')){
        & ffmpeg -y -loglevel error -framerate 30 -i (Join-Path $frames '%05d.png') -c:v libx264 -preset slow -crf 18 -pix_fmt yuv420p $video
        if($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $video)){throw "The showcase video did not encode: $output"}
    } else {throw "The showcase wrote no frames: $output"}
    $errors=@(Select-String -LiteralPath $log -Pattern 'Fatal error|Assertion failed|LD_DEMO_AUTHORITY_FAULT|LD_AIM_DECALS_NOT_RENDERING')
    if($errors.Count){throw "Aim capture logged an error: $($errors[0].Line). Evidence: $output"}
    if(-not $r.passed){throw "Aim capture failed: $($r.error). Evidence: $output"}
    Write-Host "Aim preview captured ($(@($r.screenshots).Count) shots); inspect visually: $output"
} finally {
    if($process -and -not $process.HasExited){Stop-Process -Id $process.Id}
}
