#!/bin/sh
set -eu
cd "$(dirname "$0")"
test "$(uname -s)" = Darwin || { echo "macOS host required" >&2; exit 1; }
export CMAKE_BUILD_PARALLEL_LEVEL=4 CTEST_PARALLEL_LEVEL=1
: "${VULKAN_SDK:?Set VULKAN_SDK for the Vulkan loader and MoltenVK}"
command -v dxc >/dev/null || { echo "Local DXC with SPIR-V support required" >&2; exit 1; }
root="$PWD/build/darwin"
core="$root/core"
editor="$root/editor"
cmake -S . -B "$core" -G Ninja -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build "$core" --parallel 4
ctest --test-dir "$core" -j1 --output-on-failure
cmake --install "$core" --prefix "$root/package"
cmake -S Engine -B "$editor" -DKROM_PROJECT_ROOT= -G Ninja -DCMAKE_BUILD_TYPE=Release -DKROM_USE_GLFW=ON \
    -DKROM_BUILD_VULKAN=ON -DKROM_BUILD_DX11=OFF -DKROM_BUILD_DX12=OFF \
    -DFETCHCONTENT_FULLY_DISCONNECTED=ON "-DKromCore_DIR=$root/package/lib/cmake/KromCore" \
    "-DKROM_ADDON_FILE:FILEPATH=$root/selection.txt"
cmake --build "$editor" --parallel 4 --target krom_editor_vulkan krom_addon_tests krom_addon_selection_tests krom_example_tests krom_examples_vulkan
ctest --test-dir "$editor" -R '^addon_' -j1 --output-on-failure
"$(cat "$editor/krom_editor_vulkan.path")" --check-addons krom.addons
[ ! -d Examples/projects ] || python3 -B Engine/tools/release.py scenes --build "$editor" --out "$root/scenes-$(date +%Y%m%d-%H%M%S)" --apis vulkan
