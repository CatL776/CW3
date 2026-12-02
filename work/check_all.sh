#!/usr/bin/env bash
set -euo pipefail
cd /workspaces/CW3/cw3
mkdir -p ../work/test_results
g++-14 -std=c++23 -Wall -Wextra -Wpedantic -Werror -I vmlib/include \
  ../work/check_1_1.cpp vmlib/small_matrix.cpp vmlib/small_vector.cpp \
  vmlib/stdtypes.cpp vmlib/transform3d.cpp -o /tmp/cw3-check-1-1
/tmp/cw3-check-1-1 > ../work/test_results/1_1.log 2>&1
tail -n 1 ../work/test_results/1_1.log
python3 ../work/check_1_2.py > ../work/test_results/1_2.log 2>&1
tail -n 1 ../work/test_results/1_2.log
for n in 3 4 5 6 7; do
  if ! bash ../work/check_1_${n}.sh > ../work/test_results/1_${n}.log 2>&1; then
    cat ../work/test_results/1_${n}.log
    exit 1
  fi
  grep 'ALL 1\.' ../work/test_results/1_${n}.log
done
if ! bash ../work/check_2_1_2_3.sh > ../work/test_results/2_1_2_3.log 2>&1; then
  cat ../work/test_results/2_1_2_3.log
  exit 1
fi
grep 'ALL 2\.' ../work/test_results/2_1_2_3.log
for scene in default reflect cars shading1a shading1b shading1c shading1d shading2a shading2b shading2c shading2d; do
  status=0
  xvfb-run -a timeout 3s stdbuf -oL ./bin/cw3-debug-x64-gcc.exe --scene=assets/cw3/${scene}.scene > ../work/test_results/scene_${scene}.log 2>&1 || status=$?
  if [ "$status" -ne 124 ]; then
    cat ../work/test_results/scene_${scene}.log
    exit 1
  fi
  echo "Scene ${scene}: started successfully"
done
echo 'ALL REQUIRED AND 2.1-2.3 CHECKS PASSED'

