# Retargets the chosen Epic Paragon clips onto the hooper (Scripts/ImportParagonAnimations.py; local-only, never committed).
# The pack sources live in the local store under Fab/Paragon/Source/<Pack> (only the hero's Meshes folder and the chosen
# Animations, seeded once from the Epic launcher's Fab library). Each is staged at the mount it was authored for
# (Content/<Pack>, ignored by Git) for the import, then removed.
[CmdletBinding()]
param([string]$EngineRoot, [string]$FabLibrary = (Join-Path $env:LOCALAPPDATA 'com.epicgames.eglv2\FabLibrary'))
. (Join-Path $PSScriptRoot 'Common.ps1')
$engine = Resolve-LDEngine $EngineRoot
Assert-LDEditorModules
$root = Get-LDProjectRoot
$store = Join-Path $root 'Content\ThirdParty\Fab'
if (-not (Test-Path -LiteralPath $store)) { throw 'Content/ThirdParty/Fab is not linked; run python -B Scripts/ThirdPartyAssets.py link.' }
# Keep in step with HEROES in ImportParagonAnimations.py (each hero's standing clip first).
$heroes = [ordered]@{
    Gideon = @('Idle', 'Cosmic_Rift_Targeting')
    Dekker = @('Idle', 'Ability_Q_V2_Targeting_Loop', 'Ability_Q_V2')
    Crunch = @('Idle_Combat', 'Cast', 'Ability_GutPunch')
}
$staged = @()
try {
    foreach ($hero in $heroes.Keys) {
        $pack = "Paragon$hero"
        $relative = "Characters\Heroes\$hero"
        $source = Join-Path $store "Paragon\Source\$pack"
        foreach ($clip in $heroes[$hero]) {
            $want = Join-Path $source "$relative\Animations\$clip.uasset"
            if (Test-Path -LiteralPath $want) { continue }
            $library = Get-ChildItem -LiteralPath $FabLibrary -Directory -ErrorAction SilentlyContinue |
                Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName "Content\$pack\$relative\Animations\$clip.uasset") } | Select-Object -First 1
            if (-not $library) { throw "No $pack in the local store ($source) or the Fab library ($FabLibrary): claim and download it in the Epic launcher." }
            $from = Join-Path $library.FullName "Content\$pack\$relative"
            New-Item -ItemType Directory -Force -Path (Join-Path $source "$relative\Animations") | Out-Null
            Copy-Item -LiteralPath (Join-Path $from "Meshes") -Destination (Join-Path $source $relative) -Recurse -Force
            Copy-Item -LiteralPath (Join-Path $from "Animations\$clip.uasset") -Destination (Join-Path $source "$relative\Animations") -Force
        }
        $mount = Join-Path $root "Content\$pack"
        if (Test-Path -LiteralPath $mount) { throw "$mount already exists; remove it before importing." }
        $staged += $mount
        Copy-Item -LiteralPath $source -Destination $mount -Recurse
    }
    $output = New-LDArtifactDirectory 'ParagonAnimations'
    $logPath = Join-Path $output 'ParagonAnimations.log'
    $arguments = @((Join-Path $root 'Lockdown.uproject'), '-run=pythonscript', "-script=$(Join-Path $PSScriptRoot 'ImportParagonAnimations.py')",
        '-unattended', '-nop4', '-nosound', '-nullrhi')
    Invoke-LDTool -Tool (Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe') -ToolArguments $arguments -LogPath $logPath
    if (-not (Select-String -LiteralPath $logPath -SimpleMatch 'LD_PARAGON_OK' -Quiet)) { throw "Paragon import did not confirm success. Log: $logPath" }
    Select-String -LiteralPath $logPath -SimpleMatch 'LD_PARAGON_CLIP' | ForEach-Object { $_.Line }
    Write-Host "Paragon import passed. Evidence: $output"
}
finally {
    foreach ($mount in $staged) { Remove-Item -LiteralPath $mount -Recurse -Force -ErrorAction SilentlyContinue }
}
