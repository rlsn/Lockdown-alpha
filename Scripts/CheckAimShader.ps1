[CmdletBinding()]
param([string]$Hlsl,[switch]$Quiet)
# Compiles the targeting pass's custom node (Scripts/AimTargetMaterial.hlsl, docs/systems/VFX.md) as a pixel shader with the
# Windows SDK's dxc in about a second, without the editor: the node's code wrapped in a function with M_LDAimTarget's inputs
# (Scripts/MakeAimTargetMaterial.py: WP, Cam, Plate, Nrm, UV, VS, T, Marks, Tune, Tune2, Tune3) as the material compiler
# passes them, HLSL 2021 at -O3. A syntax or type error fails it before the editor ever sees the material; the DXIL
# instruction count is printed (a static size, not a cost: loops count once). Then the same wrapper with the SDK's fxc as
# ps_5_0 at /O3 (COMPILER_FXC 1), the compiler the cook uses for the D3D11 / SM5 shader format: fxc can crash on a pass
# that dxc compiles, and in the cook that crash takes the whole package down (round 6), not the editor.
$ErrorActionPreference='Stop'
if(-not $Hlsl){$Hlsl=Join-Path $PSScriptRoot 'AimTargetMaterial.hlsl'}
$kits=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
$dxc=Get-ChildItem -LiteralPath $kits -Directory -ErrorAction SilentlyContinue | Where-Object {$_.Name -match '^10\.'} |
    Sort-Object {[version]$_.Name} -Descending | ForEach-Object {Join-Path $_.FullName 'x64\dxc.exe'} | Where-Object {Test-Path -LiteralPath $_} | Select-Object -First 1
if(-not $dxc){throw "No dxc.exe under $kits (install the Windows 10/11 SDK)."}
$fxc=Join-Path (Split-Path $dxc) 'fxc.exe'
if(-not (Test-Path -LiteralPath $fxc)){throw "No fxc.exe beside $dxc (install the Windows 10/11 SDK)."}
$work=Join-Path ([IO.Path]::GetTempPath()) ('LDAimShader-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
try {
    Copy-Item -LiteralPath $Hlsl -Destination (Join-Path $work 'AimTargetMaterial.hlsl')
    $wrap=@'
#define PI 3.1415926535897932
Texture2D Marks : register(t0);
SamplerState MarksSampler : register(s0);
cbuffer Inputs : register(b0) { float3 InCam; float4 InPlate; float4 InNrm; float2 InUV; float2 InVS; float InT; float4 InTune; float4 InTune2; float4 InTune3; };
float3 LDAimTarget(float3 WP, float3 Cam, float4 Plate, float4 Nrm, float2 UV, float2 VS, float T, float4 Tune, float4 Tune2, float4 Tune3)
{
#include "AimTargetMaterial.hlsl"
}
float4 main(float4 Pos : SV_Position, float3 W : TEXCOORD0) : SV_Target
{
    return float4(LDAimTarget(W, InCam, InPlate, InNrm, InUV, InVS, InT, InTune, InTune2, InTune3), 1);
}
'@
    Set-Content -LiteralPath (Join-Path $work 'Wrap.hlsl') -Value $wrap -Encoding ascii
    $listing=Join-Path $work 'Wrap.dis'
    $output=& $dxc -nologo -T ps_6_6 -E main -O3 -HV 2021 -D COMPILER_FXC=0 -Fc $listing (Join-Path $work 'Wrap.hlsl') 2>&1
    if($LASTEXITCODE -ne 0){$output | Out-Host;throw "AimTargetMaterial.hlsl does not compile (dxc $LASTEXITCODE)."}
    $sm5=& $fxc /nologo /T ps_5_0 /E main /O3 /D COMPILER_FXC=1 /Fo (Join-Path $work 'Wrap.cso') (Join-Path $work 'Wrap.hlsl') 2>&1
    if($LASTEXITCODE -ne 0){$sm5 | Out-Host;throw "AimTargetMaterial.hlsl does not compile for SM5 (fxc exit $LASTEXITCODE; 0xC00000FD is fxc's stack overflow)."}
    $warnings=@($output | Where-Object {"$_" -match 'warning'})
    $count=@(Select-String -LiteralPath $listing -Pattern '^\s+(%\S+ = |call |br |ret |store )').Count
    if(-not $Quiet){
        $warnings | ForEach-Object {Write-Warning "$_"}
        Write-Host ("AimTargetMaterial.hlsl compiles (dxc {0}, ps_6_6, HLSL 2021; and fxc ps_5_0): {1} DXIL instructions, {2} warnings." -f (Split-Path (Split-Path $dxc)).Split('\')[-1],$count,$warnings.Count)
    }
    if($Quiet){[pscustomobject]@{Instructions=$count;Warnings=$warnings.Count}}
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
