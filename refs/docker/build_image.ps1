# build_image.ps1 - stages the Docker build context and builds the image.
#
#   powershell -ExecutionPolicy Bypass -File refs\docker\build_image.ps1 [-Tag cubesat-sim] [-MatlabRoot ...]
#
# The context (refs\docker\build\context, git-ignored) holds only what the
# Linux build needs: the cse sources, run_seeds.sh, the generated model code
# (*.c, *.h, *.mk from mathworks-dev\cubeSat\cubesat_adcs_grt_rtw) and the 7
# MATLAB headers it includes (found with g++ -MM; no MATLAB install needed in
# the image). Regenerate the model code first if the model changed.
param(
    [string]$Tag = "cubesat-sim",
    [string]$MatlabRoot = "C:\Program Files\MATLAB\R2023b",
    [string]$Model = "cubesat_adcs"
)
$ErrorActionPreference = "Stop"
$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
$ctx  = Join-Path $PSScriptRoot "build\context"
if (Test-Path $ctx) { Remove-Item -Recurse -Force $ctx }

function Copy-Into([string]$src, [string]$rel) {
    $dst = Join-Path $ctx $rel
    New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null
    Copy-Item $src $dst
}

# cse sources: the files git tracks (working-tree content), nothing built.
Push-Location $repo
foreach ($f in (git ls-files refs/sim/cse refs/docker)) {
    if ($f -notlike "refs/sim/cse/codegen/*") { Copy-Into (Join-Path $repo $f) $f }
}
Pop-Location

# Generated model code.
$gen = "mathworks-dev\cubeSat\$($Model)_grt_rtw"
if (-not (Test-Path "$repo\$gen\$Model.mk")) { throw "$gen\$Model.mk not found: generate code first (slbuild('$Model'))" }
Get-ChildItem "$repo\$gen" -File | Where-Object { $_.Extension -in ".c", ".h", ".mk" } |
    ForEach-Object { Copy-Into $_.FullName "$gen\$($_.Name)" }

# MATLAB headers the build includes (from g++ -MM on Windows, R2023b).
$headers = @(
    "extern\include\tmwtypes.h",
    "simulink\include\rtw_continuous.h",
    "simulink\include\rtw_solver.h",
    "simulink\include\sysran_types.h",
    "rtw\c\src\rtw_capi.h",
    "rtw\c\src\rtw_modelmap.h",
    "rtw\c\src\rtw_modelmap_logging.h"
)
foreach ($h in $headers) { Copy-Into (Join-Path $MatlabRoot $h) "matlab\$h" }

Write-Host "Context staged in $ctx"
docker build -t $Tag -f "$PSScriptRoot\Dockerfile" $ctx
if ($LASTEXITCODE -ne 0) { throw "docker build failed" }
Write-Host "Built image $Tag. Run:  docker run --rm -v `"`${PWD}\mc_out:/out`" $Tag --seeds 1-16 --stop 6000"
