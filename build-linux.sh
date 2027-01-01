#!/bin/sh
set -eu
cd "$(dirname "$0")"
# Extra arguments go to the editor configuration, e.g. -DVulkan_INCLUDE_DIR=/path/include
export CMAKE_BUILD_PARALLEL_LEVEL=4 CTEST_PARALLEL_LEVEL=1
# Restrict every child, including compiler probes and linker threads.
cpu=$(python3 -c 'import os; print(",".join(map(str,sorted(os.sched_getaffinity(0))[:4])))')
taskset -pc "$cpu" $$ >/dev/null
core=build/native-linux
editor=build/editor-linux
cmake -S . -B "$core" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$core" --parallel 4
ctest --test-dir "$core" -j1 --output-on-failure
cmake --install "$core" --prefix "$PWD/Engine/Core/Linux" --strip
cmake -S Engine -B "$editor" -DKROM_PROJECT_ROOT= -G Ninja -DKROM_BUILD_VULKAN=ON -DKROM_USE_GLFW=ON -DCMAKE_BUILD_TYPE=Release "$@"
cmake --build "$editor" --parallel 4 --target krom_editor_vulkan krom_addon_tests krom_addon_selection_tests krom_example_tests krom_examples_vulkan
ctest --test-dir "$editor" -R '^addon_' -j1 --output-on-failure
"$(cat "$editor/krom_editor_vulkan.path")" --check-addons krom.addons