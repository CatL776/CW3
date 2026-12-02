#!/usr/bin/env bash
set -euo pipefail
cd /workspaces/CW3/cw3

./premake5 --no-way gmake
make -j2 config=debug_x64 CC=gcc-14 CXX=g++-14
cw3_objects=_build_/debug-x64-gcc/x64/debug/cw3
g++-14 -std=c++23 -Wall -Wextra -Wpedantic -Werror \
  -I cw3 -I vmlib/include -I support/include \
  -I third_party/glad/include -I third_party/glfw/include -I third_party/stb/include \
  ../work/check_1_6.cpp \
  "$cw3_objects/mesh.o" "$cw3_objects/renderer.o" "$cw3_objects/environment.o" \
  "$cw3_objects/camera.o" "$cw3_objects/runconfig.o" \
  lib/libsupport-debug-x64-gcc.a lib/libvmlib-debug-x64-gcc.a \
  lib/libx-glad-debug-x64-gcc.a lib/libx-glfw-debug-x64-gcc.a \
  lib/libx-stb-debug-x64-gcc.a -lstdc++exp -ldl -pthread \
  -o /tmp/cw3-check-1-6-bin
xvfb-run -a /tmp/cw3-check-1-6-bin

