#!/usr/bin/env bash
set -euo pipefail
cd /workspaces/CW3/cw3

# 1.3：先构建正式项目，再用同一批目标文件运行实际 OpenGL 渲染检查。
./premake5 --no-way gmake
make -j2 config=debug_x64 CC=gcc-14 CXX=g++-14
cw3_objects=_build_/debug-x64-gcc/x64/debug/cw3
g++-14 -std=c++23 -Wall -Wextra -Wpedantic -Werror \
  -I cw3 -I vmlib/include -I support/include \
  -I third_party/glad/include -I third_party/glfw/include -I third_party/stb/include \
  ../work/check_1_3.cpp \
  "$cw3_objects/mesh.o" "$cw3_objects/renderer.o" "$cw3_objects/environment.o" \
  "$cw3_objects/camera.o" "$cw3_objects/runconfig.o" \
  lib/libsupport-debug-x64-gcc.a lib/libvmlib-debug-x64-gcc.a \
  lib/libx-glad-debug-x64-gcc.a lib/libx-glfw-debug-x64-gcc.a \
  lib/libx-stb-debug-x64-gcc.a -lstdc++exp -ldl -pthread \
  -o /tmp/cw3-check-1-3

# 虚拟显示只供终端验证，不控制用户键鼠，也不修改正式程序的命令行参数。
xvfb-run -a /tmp/cw3-check-1-3
python3 - <<'PY'
from pathlib import Path
import hashlib
import json
root = Path('/workspaces/CW3')
baseline = json.loads((root / 'work/before_2_1_2_3/protected.json').read_text())
for name, expected in baseline.items():
    assert hashlib.sha256((root / 'cw3' / name).read_bytes()).hexdigest() == expected, name
print('Protected config and camera files are unchanged; P handling is verified in the advanced test')
PY
