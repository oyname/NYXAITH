# NYXAITH 3D Engine

**Version 0.9.0 · In development**

NYXAITH is an open-source C++ game engine with a full editor and real-time global illumination powered by Split Radiance Cascades. No baking. No ray tracing hardware. Runs on DirectX 11/12 and Vulkan.

It is a C++20 development environment for 2D and 3D games. You can work with it in two ways:

- **With the editor:** create a scene, attach C++ scripts and test it in the game view.
- **In C++ only:** write the whole game in code through the `Nyx::` wrapper. The editor is optional.

The engine stores objects and their components in an entity component system (ECS). Its render graph tracks how passes share resources across native DirectX 11, DirectX 12 and Vulkan backends.

[Editor guide](Engine/README.md) · [Third-party libraries](#third-party-libraries) · [License](#license)

## Global illumination

Indirect light follows moving lights and objects while the game runs. Compute shaders trace the rays, so the graphics card needs no ray tracing cores. Split Radiance Cascades is the default method.

GI is off in new projects. Turn it on in the project settings under **Rendering → Global illumination (GI)**.

## Editor overview

| Task | Where to start |
|---|---|
| Build a scene | Arrange objects in the viewport, organize the hierarchy and edit properties in the **Components** panel. |
| Reuse assets | Import glTF or GLB models, edit materials and turn groups of objects into prefabs. |
| Create 2D gameplay | Use the sprite, animation and UI editors. |
| Inspect rendering | Open **Debugging → Profiler** for GPU timings and render graph dependencies. Press **F1** in the scene view to return to normal shading. |
| Extend the editor | Write your own windows and menu entries in C++ inside the project: [editor tools](Engine/README.md#editor-tools). Manage packages in **Tools → Add-ons** or start from the examples in [`Examples/addons`](Examples/addons). |
| Export a game | Choose the start scene and build order in **Project → Scenes and Build**. |

This source distribution includes the engine, editor, SDK build tools and developer add-ons.
It omits example projects and media. Start with an empty project and import your own assets.
The icons, gizmo models and default sky of the editor are in `Engine/editor/`.

## Use the engine from C++

The wrapper in [`nyx.h`](Engine/include/nyx.h) opens the window, creates the scene and runs the main loop. `KROM` remains the internal name of the engine.

```cpp
#include "nyx.h"

int main()
{
    Nyx::SetAssetRoot("assets");   // required, even without your own assets
    if (!Nyx::Graphics(Nyx::Renderer::Vulkan, 1280, 720, "My game"))
        return 1;

    Nyx::CreateCamera("Camera", {0.f, 0.f, 4.f}, 60.f, true);
    LPENTITY light = Nyx::CreateDirectionalLight();
    Nyx::SetRotationEulerDeg(light, -45.f, -30.f, 0.f);

    LPENTITY triangle = Nyx::CreateMesh("Triangle");
    LPSURFACE surface = Nyx::CreateSurface(triangle);
    const int a = Nyx::AddVertex(surface,  0.f,  1.f, 0.f, 0.5f, 0.f, 0.f, 0.f, 1.f);
    const int b = Nyx::AddVertex(surface, -1.f, -1.f, 0.f, 0.f,  1.f, 0.f, 0.f, 1.f);
    const int c = Nyx::AddVertex(surface,  1.f, -1.f, 0.f, 1.f,  1.f, 0.f, 0.f, 1.f);
    Nyx::AddTriangle(surface, a, b, c);
    Nyx::SetPBR(triangle, Nyx::PBR{.color = Nyx::Color(1.f, 0.4f, 0.1f)});

    return Nyx::Run([](float)
    {
        if (Nyx::KeyHit(Nyx::Key::Escape))
            Nyx::Quit();
    });
}
```

Link the program to `engine_krom_wrapper_win32` on Windows or `engine_krom_wrapper_glfw` on Linux, add the graphics backend with `krom_link_self_registering_addon(<target> engine_vulkan)` and stage the engine shaders with `krom_copy_assets(<target>)`. Start the program from its output folder, because it loads the shaders from there. The functions are declared in [`nyx.h`](Engine/include/nyx.h) and [`nyx2d.h`](Engine/include/nyx2d.h).

## Build and run on Windows

Install Visual Studio 2022 with the C++ desktop workload, Windows SDK and CMake tools, Python 3.11 or newer, and the Vulkan SDK with DXC. Use an x64 machine with a driver for your chosen graphics API.

Run these commands from a Windows command prompt in the repository root. Start the editor after the build succeeds.

| Backend | Build | Start |
|---|---|---|
| Vulkan | `Build-Windows.cmd vulkan` | `Editor.cmd` |
| DirectX 11 | `Build-Windows.cmd dx11` | `Editor.cmd dx11` |
| DirectX 12 | `Build-Windows.cmd dx12` | `Editor.cmd dx12` |

Build one backend at a time. The scripts use up to four jobs and run tests serially.

## First project

Choose **New Project** and **Empty project**. Pick a name and a folder outside the source tree.
Use **Open Project** to load an existing project. Change the interface language in the launcher or in **Edit → Editor Settings → General**.

## Run a game in the browser

The WebGPU export (beta) needs extra tools. Install them once from the repository root with `bash Engine/tools/setup_webgpu.sh` on Linux or `Engine/tools/setup_webgpu.ps1` on Windows. They use about 1.2 GB. Then choose **Project → Test Scene in Browser (WebGPU Beta)**. If Chrome on Linux reports that WebGPU is not enabled, enable `chrome://flags/#enable-vulkan` and restart it.

## Source layout

| Directory | Contents |
|---|---|
| `Core/src/` | Core implementation, including ECS, jobs, transforms, serialization and collision |
| `Engine/Core/` | Platform-specific core libraries and headers used by the editor build |
| `Engine/src/`, `Engine/include/` | Renderer, runtime and C++ API |
| `Engine/app/`, `Engine/addons/`, `Engine/optional/` | Editor, built-in modules and optional tools |
| `Examples/addons/` | Source code for developer add-ons |
| `checks/`, `Engine/tests/` | Core and engine tests |

Existing project, CMake and executable identifiers retain their original spelling for compatibility. Build products and per-user settings stay local.

## Other platforms

Linux uses `sh build-linux.sh` with C++20, CMake, Ninja, GLFW, Vulkan and shader tools. The Vulkan headers must be version 1.3.226 or newer. Ubuntu 22.04 ships 1.3.204. Download newer [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) and pass their location:

```sh
sh build-linux.sh -DVulkan_INCLUDE_DIR=/path/to/Vulkan-Headers/include
```

Start the editor with `sh Editor.sh`. The built program is `build/editor-linux/bin/nyxaith_editor_vulkan`.

The editor opens the file dialogs of the desktop through `kdialog` or `zenity`. Without them you type paths by hand.

The `krom_tests` target needs DXC in `PATH`. Tests that depend on omitted media report `SKIP`.

macOS uses `sh build-macos.sh` with Vulkan and MoltenVK. Both paths require validation on their target systems. The packaged SDK targets Windows x64 Release.

## Third-party libraries

The components included in a build depend on the platform and graphics backend. The [full notices](Engine/licenses/README.txt) also cover Microsoft runtime files. The repository includes the Jolt Physics and miniaudio sources.

| Component | Used for | License and notices |
|---|---|---|
| Dear ImGui | Editor panels and docking | [MIT](Engine/licenses/DearImGui.txt) |
| Lucide | Editor icons | [ISC / Feather MIT](Engine/licenses/Lucide.txt) |
| cgltf / jsmn | glTF and GLB import | [MIT](Engine/licenses/cgltf.txt) |
| stb_image / stb_truetype | Images, HDR textures and fonts | [MIT or public domain](Engine/licenses/stb.txt) |
| meshoptimizer | Mesh processing | [MIT](Engine/licenses/meshoptimizer.txt) |
| Jolt Physics | Physics and collision detection | [MIT](Engine/licenses/JoltPhysics.txt) |
| miniaudio | Audio playback | [Public domain or MIT-0](Engine/licenses/miniaudio.txt) |
| Zstandard | Asset package decompression | [BSD-3-Clause](Engine/licenses/Zstandard.txt) |
| bc7enc / rgbcx | BC7 and BC5 texture encoding | [MIT option](Engine/licenses/BC7Enc.txt) |
| SMAA | Anti-aliasing shaders and lookup textures | [MIT](Engine/licenses/SMAA.txt) |
| Vulkan headers | Vulkan API declarations | [Apache-2.0](Engine/licenses/Apache-2.0.txt) |
| DirectX Shader Compiler | Shader compilation for DX12 and Vulkan | [UIUC/NCSA and bundled notices](Engine/licenses/DirectXShaderCompiler.txt) |
| DejaVu Sans | Web font | [Bitstream Vera / Arev](Engine/licenses/DejaVuSans.txt) |

## Shipping a game

When you export a desktop game through **Project → Scenes and Build**, the editor copies `licenses/` next to the executable. Keep that folder in the package and add any notices required by your own dependencies and assets.

If you distribute MPL-covered binaries, make the corresponding source for the covered files available and tell recipients how to obtain it. Use the source revision that matches the build. See [MPL 2.0, section 3.2](https://www.mozilla.org/en-US/MPL/2.0/).

## License

The engine and editor code use the [Mozilla Public License 2.0](LICENSE). You can build and sell games with your own assets under the applicable software licenses.
