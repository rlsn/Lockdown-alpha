Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
# UTF-8 for this process and every child it starts, whatever the system locale (a zh-CN console defaults to GBK).
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$OutputEncoding = [Console]::OutputEncoding
$env:PYTHONUTF8 = '1'
$env:PYTHONIOENCODING = 'utf-8'
# The engine starts its local Zen cache server with each editor process and stops it with that process, about 6 s of
# every start. Kept alive, the next editor process of any script connects to the running server instead.
${env:UE-ZenLimitProcessLifetime} = 'false'

function Get-LDProjectRoot {
    (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
}

function Get-LDProjectVersion {
    $inProjectSettings = $false
    $versions = @()
    foreach ($line in Get-Content -LiteralPath (Join-Path (Get-LDProjectRoot) 'Config/DefaultGame.ini') -Encoding utf8) {
        $value = $line.Trim()
        if ($value -match '^\[(.+)\]$') {
            $inProjectSettings = $Matches[1] -eq '/Script/EngineSettings.GeneralProjectSettings'
        } elseif ($inProjectSettings -and $value -match '^ProjectVersion\s*=\s*(.*)$') {
            $version = $Matches[1].Trim()
            if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'ProjectVersion must use major.minor.patch.' }
            $versions += $version
        }
    }
    if ($versions.Count -ne 1) { throw 'Expected exactly one ProjectVersion in GeneralProjectSettings.' }
    $versions[0]
}

function Resolve-LDEngine {
    param([string]$EngineRoot)
    $projectRoot = Get-LDProjectRoot
    if (-not $EngineRoot) { $EngineRoot = $env:LD_UE_ROOT }
    if (-not $EngineRoot) {
        $dotenv = Join-Path $projectRoot '.env'
        if (Test-Path -LiteralPath $dotenv) {
            $bindings = @(foreach ($line in Get-Content -LiteralPath $dotenv -Encoding utf8) {
                if ($line -match '^\s*LD_UE_ROOT\s*=(.*)$') { $Matches[1].Trim() }
            })
            if ($bindings.Count -gt 1) { throw 'Invalid LD_UE_ROOT in .env: duplicate binding.' }
            if ($bindings.Count -eq 1) {
                $EngineRoot = $bindings[0]
                if ($EngineRoot.StartsWith('"') -or $EngineRoot.StartsWith("'")) {
                    if ($EngineRoot.Length -lt 2 -or $EngineRoot[-1] -ne $EngineRoot[0]) {
                        throw 'Invalid LD_UE_ROOT in .env: unmatched quotes.'
                    }
                    $EngineRoot = $EngineRoot.Substring(1, $EngineRoot.Length - 2)
                } elseif ($EngineRoot.EndsWith('"') -or $EngineRoot.EndsWith("'")) {
                    throw 'Invalid LD_UE_ROOT in .env: unmatched quotes.'
                }
            }
        }
    }
    if (-not $EngineRoot) {
        $settingsPath = Join-Path $projectRoot 'Config/Local/Environment.json'
        if (Test-Path -LiteralPath $settingsPath) {
            $EngineRoot = (Get-Content -LiteralPath $settingsPath -Raw | ConvertFrom-Json).engineRoot
        }
    }
    if (-not $EngineRoot) {
        $association = (Get-Content -LiteralPath (Join-Path $projectRoot 'Lockdown.uproject') -Raw | ConvertFrom-Json).EngineAssociation
        $buildsKey = 'HKCU:\Software\Epic Games\Unreal Engine\Builds'
        if (Test-Path -LiteralPath $buildsKey) {
            $associationProperty = (Get-ItemProperty -LiteralPath $buildsKey).PSObject.Properties[$association]
            if ($associationProperty) { $EngineRoot = $associationProperty.Value }
        }
        if (-not $EngineRoot) {
            $installedKey = "HKLM:\SOFTWARE\EpicGames\Unreal Engine\$association"
            if (Test-Path -LiteralPath $installedKey) { $EngineRoot = (Get-ItemProperty -LiteralPath $installedKey).InstalledDirectory }
        }
    }
    if (-not $EngineRoot) { throw 'Engine not found. Set LD_UE_ROOT in the environment or project .env, or use Config/Local/Environment.json (engineRoot).' }
    $resolvedRoot = (Resolve-Path -LiteralPath $EngineRoot).Path
    $version = Get-Content -LiteralPath (Join-Path $resolvedRoot 'Engine/Build/Build.version') -Raw | ConvertFrom-Json
    $lock = Get-Content -LiteralPath (Join-Path $projectRoot 'Config/PlatformLock.json') -Raw | ConvertFrom-Json
    if ($version.MajorVersion -ne $lock.engine.major -or $version.MinorVersion -ne $lock.engine.minor -or $version.PatchVersion -ne $lock.engine.patch -or $version.Changelist -ne $lock.engine.changelist) {
        throw "Engine does not match pinned $($lock.engine.major).$($lock.engine.minor).$($lock.engine.patch) CL $($lock.engine.changelist)."
    }
    $resolvedRoot
}

function New-LDArtifactDirectory {
    param([Parameter(Mandatory)][string]$Name)
    Assert-LDHeavyToolBudget -Name $Name
    $outputPath = Join-Path (Get-LDProjectRoot) ('Artifacts/{0}-{1}' -f (Get-Date -Format 'yyyyMMdd-HHmmss-fff'), $Name)
    New-Item -ItemType Directory -Path $outputPath -Force | Out-Null
    $outputPath
}

# Heavy tool budget per commit (AGENTS.md 工程与验证硬纪律): batch the whole change, then verify once.
$script:LDHeavyToolLimits = [ordered]@{ Build = 3; Bootstrap = 2; Automation = 3; Telemetry = 2 }

function Get-LDHeavyToolBucket {
    param([Parameter(Mandatory)][string]$Name)
    if ($Name -like 'BuildEditor*' -or $Name -like 'BuildGame*') { return 'Build' }
    if ($Name -like 'Bootstrap-*') { return 'Bootstrap' }
    if ($Name -eq 'Automation') { return 'Automation' }
    if ($Name -like 'DemoOpponent-Telemetry*' -or $Name -like 'DemoOpponent-BotMatch*') { return 'Telemetry' }
    return $null
}

# Counts the heavy runs of the current HEAD in Artifacts/HeavyToolBudget.json (a new HEAD starts from zero) and throws
# before any directory or engine process exists once a bucket is spent. CI, steps run by LocalVerification.py
# (LD_VERIFICATION_ORCHESTRATED=1), packaging and whatever a packaging run calls are exempt; a non-empty
# LD_BUDGET_REASON lets one run through and records it in Artifacts/HeavyToolBudgetOverrides.log.
# LD_HEAVY_BUDGET_FILE / LD_HEAVY_BUDGET_OVERRIDE_LOG point the records elsewhere (tests only).
function Assert-LDHeavyToolBudget {
    param([Parameter(Mandatory)][string]$Name)
    if ($Name -like 'Package*') { return }
    $bucket = Get-LDHeavyToolBucket -Name $Name
    if (-not $bucket) { return }
    if ($env:CI -eq 'true' -or $env:GITHUB_ACTIONS -eq 'true' -or $env:LD_VERIFICATION_ORCHESTRATED -eq '1') { return }
    if (@(Get-PSCallStack | Where-Object { $_.ScriptName -and (Split-Path -Leaf $_.ScriptName) -like 'Package*.ps1' }).Count) { return }
    $root = Get-LDProjectRoot
    $head = & git -C $root rev-parse HEAD 2>$null
    if ($LASTEXITCODE -ne 0 -or -not $head) {
        Write-Warning 'Heavy tool budget skipped: HEAD does not resolve.'
        return
    }
    $head = "$head".Trim()
    if ($env:LD_BUDGET_REASON) {
        $log = if ($env:LD_HEAVY_BUDGET_OVERRIDE_LOG) { $env:LD_HEAVY_BUDGET_OVERRIDE_LOG } else { Join-Path $root 'Artifacts/HeavyToolBudgetOverrides.log' }
        New-Item -ItemType Directory -Path (Split-Path -Parent $log) -Force | Out-Null
        Add-Content -LiteralPath $log -Encoding UTF8 -Value ("{0}`tHEAD={1}`t{2}`t{3}" -f (Get-Date -Format 'o'), $head, $Name, $env:LD_BUDGET_REASON)
        return
    }
    $path = if ($env:LD_HEAVY_BUDGET_FILE) { $env:LD_HEAVY_BUDGET_FILE } else { Join-Path $root 'Artifacts/HeavyToolBudget.json' }
    $counts = @{}
    if (Test-Path -LiteralPath $path) {
        try {
            $state = Get-Content -LiteralPath $path -Raw -Encoding UTF8 | ConvertFrom-Json
            if ($state.head -eq $head -and $state.counts) {
                foreach ($property in $state.counts.PSObject.Properties) { $counts[$property.Name] = [int]$property.Value }
            }
        } catch { Write-Warning "Heavy tool budget record unreadable, starting over: $path" }
    }
    $used = if ($counts.ContainsKey($bucket)) { $counts[$bucket] } else { 0 }
    $limit = $script:LDHeavyToolLimits[$bucket]
    if ($used -ge $limit) {
        throw ("触发防碎步硬熔断：当前 HEAD {0} 下 {1}（{2}）已调用 {3} 次，上限 {4} 次。" -f $head.Substring(0, 9), $bucket, $Name, $used, $limit) +
            '请一次性完成本批全部代码/数据修改后使用 .\Scripts\Verify.ps1 -Rules Auto 合并验证；确需突破请设置 $env:LD_BUDGET_REASON 说明原因。'
    }
    $counts[$bucket] = $used + 1
    New-Item -ItemType Directory -Path (Split-Path -Parent $path) -Force | Out-Null
    [ordered]@{ head = $head; counts = $counts } | ConvertTo-Json | Set-Content -LiteralPath $path -Encoding UTF8
}

function Invoke-LDTool {
    param([Parameter(Mandatory)][string]$Tool, [string[]]$ToolArguments, [Parameter(Mandatory)][string]$LogPath)
    & $Tool @ToolArguments 2>&1 | Tee-Object -FilePath $LogPath | Out-Host
    $toolExitCode = $LASTEXITCODE
    if ($toolExitCode -ne 0) { throw "Tool failed with exit code $toolExitCode. Log: $LogPath" }
}

function Assert-LDEditorModules {
    $projectRoot = Get-LDProjectRoot
    foreach ($module in @('Lockdown', 'LockdownEditor', 'LockdownTests')) {
        if (-not (Test-Path -LiteralPath (Join-Path $projectRoot "Binaries/Win64/UnrealEditor-$module.dll"))) {
            throw "Missing $module editor module. Run Preflight.ps1 and BuildEditor.ps1 successfully before launching commandlets or reopening this C++ project."
        }
    }
}

# Every editor process starts `Build.bat -Mode=ValidatePlatforms`, and Build.bat waits for any other build on this
# machine, so an editor run can stall for the whole length of someone else's build. The engine's own switch
# UE_SKIP_UBT_SDK_SETUP=1 skips that call and treats every platform SDK as valid. Rule tests, DEV scenarios and
# evidence captures neither cook nor package, so they skip it; the interactive editor, packaging and asset
# commandlets keep the real validation and clear any value inherited from an earlier runner in the same shell.
function Set-LDPlatformValidation {
    param([Parameter(Mandatory)][ValidateSet('Skip', 'Validate')][string]$Mode)
    if ($Mode -eq 'Skip') { $env:UE_SKIP_UBT_SDK_SETUP = '1' }
    else { Remove-Item -LiteralPath Env:UE_SKIP_UBT_SDK_SETUP -ErrorAction SilentlyContinue }
}

function Resolve-LDPackage {
    param([Parameter(Mandatory)][string]$PackageRoot)
    $root = (Resolve-Path -LiteralPath $PackageRoot).Path
    # Accept the archive's Windows folder or its parent, never a workspace executable.
    if (Test-Path -LiteralPath (Join-Path $root 'Windows/Lockdown/Binaries/Win64/Lockdown.exe')) { $root = Join-Path $root 'Windows' }
    $binary = Join-Path $root 'Lockdown/Binaries/Win64/Lockdown.exe'
    if (-not (Test-Path -LiteralPath $binary)) { throw "No packaged runtime executable: $binary" }
    $paks = @(Get-ChildItem -LiteralPath (Join-Path $root 'Lockdown/Content/Paks') -File -Filter '*.pak')
    if (-not $paks.Count) { throw "No cooked pak found in $root" }
    [pscustomobject]@{ Root=$root; Binary=$binary }
}

# Read-only display metadata. An offscreen render does not exercise OS-scale window placement.
function Get-LDDisplayEnvironment {
    if(-not ('LDDisplayMetadata' -as [type])) {
        Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class LDDisplayMetadata {
    [StructLayout(LayoutKind.Sequential)] public struct Point {public int X; public int Y;}
    [DllImport("user32.dll")] public static extern IntPtr MonitorFromPoint(Point point, uint flags);
    [DllImport("shcore.dll")] public static extern int GetScaleFactorForMonitor(IntPtr monitor, out int scale);
}
"@
    }
    $monitor=[LDDisplayMetadata]::MonitorFromPoint([LDDisplayMetadata+Point]::new(),1)
    [int]$scale=0
    $result=[LDDisplayMetadata]::GetScaleFactorForMonitor($monitor,[ref]$scale)
    @{primaryMonitorScalePercent=$(if($result -eq 0){$scale}else{$null});scaleQueryResult=$result;method='Read-only primary monitor scale query; offscreen UI does not certify OS scaling/window placement'}
}
