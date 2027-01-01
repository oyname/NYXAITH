# Run a game in the browser

The WebGPU export is a beta. It needs its own compiler, which is separate from the desktop build.

## Set up the tools once

Linux x86_64 needs Git, Bash, curl, tar, CMake, Ninja, Python 3.10 or newer and DXC with SPIR-V support. DXC must be in `PATH`, or `DXC_PATH` must point to it. Run this from the repository root:

```sh
bash Engine/tools/setup_webgpu.sh
```

On Windows run `Engine/tools/setup_webgpu.ps1` in PowerShell. It needs Visual Studio 2022 with C++ and CMake tools, Git and Python 3.

The script downloads fixed versions of Emscripten, Node.js, Tint and Emdawnwebgpu to `Engine/out/`. They use about 1.2 GB and are not part of the repository.

## Test and export

- **Project → Test Scene in Browser (WebGPU Beta)** saves the scene, builds the game and opens the default browser. The first build takes several minutes.
- **Project → Scenes and Build** selects the profile and effects and exports the game to `Build/Web`.

Copy the whole export folder to an HTTPS server. Opening `index.html` as a local file does not work. The browser must support WebGPU.

## "WebGPU is not enabled in this browser"

Chrome on Linux can report no WebGPU adapter. Open `chrome://flags/#enable-vulkan`, select **Enabled** and restart Chrome. If that does not help, enable `chrome://flags/#enable-unsafe-webgpu`. Players of an exported game need the same setting on such systems.

To export without the editor:

```sh
python3 Engine/tools/web_export.py /path/to/project --editor /path/to/nyxaith_editor_vulkan
```
