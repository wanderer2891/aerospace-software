#!/bin/sh
# build_image.sh - Linux/WSL twin of build_image.ps1: stages the Docker build
# context (cse sources, generated model code, 7 MATLAB headers) and builds.
#   refs/docker/build_image.sh [tag] [matlab_root]
set -eu
TAG=${1:-cubesat-sim}
MATLAB_ROOT=${2:-/usr/local/MATLAB/R2023b}
MODEL=cubesat_adcs
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
CTX=$HERE/build/context
rm -rf "$CTX"; mkdir -p "$CTX"
cd "$REPO"
git ls-files refs/sim/cse refs/docker | grep -v '^refs/sim/cse/codegen/' | while read -r f; do
    mkdir -p "$CTX/$(dirname "$f")"; cp "$f" "$CTX/$f"
done
GEN=mathworks-dev/cubeSat/${MODEL}_grt_rtw
[ -f "$GEN/$MODEL.mk" ] || { echo "$GEN/$MODEL.mk not found: generate code first" >&2; exit 1; }
mkdir -p "$CTX/$GEN"; cp "$GEN"/*.c "$GEN"/*.h "$GEN"/*.mk "$CTX/$GEN/"
for h in extern/include/tmwtypes.h simulink/include/rtw_continuous.h simulink/include/rtw_solver.h \
         simulink/include/sysran_types.h rtw/c/src/rtw_capi.h rtw/c/src/rtw_modelmap.h \
         rtw/c/src/rtw_modelmap_logging.h; do
    mkdir -p "$CTX/matlab/$(dirname "$h")"; cp "$MATLAB_ROOT/$h" "$CTX/matlab/$h"
done
docker build -t "$TAG" -f "$HERE/Dockerfile" "$CTX"
echo "Built image $TAG. Run: docker run --rm -v \"\$PWD/mc_out:/out\" $TAG --seeds 1-16 --stop 6000"
