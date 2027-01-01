#!/bin/sh
# Starts the editor built by build-linux.sh. Arguments go to the editor.
set -eu
cd "$(dirname "$0")"
editor=build/editor-linux/bin/nyxaith_editor_vulkan
if [ ! -x "$editor" ]; then
    echo "The editor is not built yet. Run: sh build-linux.sh" >&2
    exit 1
fi
# The editor needs DXC to compile shaders. Also look where it is often unpacked.
if ! command -v dxc >/dev/null 2>&1 && [ -z "${DXC_PATH:-}" ]; then
    for dir in "${VULKAN_SDK:-/nonexistent}/bin" "$HOME/dxc/bin"; do
        if [ -x "$dir/dxc" ]; then
            PATH="$dir:$PATH"
            export PATH
            break
        fi
    done
fi
cd build/editor-linux/bin
exec ./nyxaith_editor_vulkan "$@"
