# NYXAITH-Editor

**Version 0.9.0 · In development**

NYXAITH-Editor is a C++20 development environment for 2D and 3D games. Create a scene, attach C++ scripts and test it in the game view. The engine stores objects and their components in an entity component system (ECS). Its render graph tracks how passes share resources across native DirectX 11, DirectX 12 and Vulkan backends.

[Editor guide](Engine/README.md) · [SDK](Engine/doc/SDK_DISTRIBUTION.md) · [Third-party libraries](#third-party-libraries) · [License](#license)

## Editor overview

| Task | Where to start |
|---|---|
| Build a scene | Arrange objects in the viewport, organize the hierarchy and edit properties in the **Components** panel. |
| Reuse assets | Import glTF or GLB models, edit materials and turn groups of objects into prefabs. |
| Create 2D gameplay | Use the sprite, animation and UI editors. |
| Inspect rendering | Open **Debugging → Profiler** for GPU timings and render graph dependencies. Press **F1** in the scene view to return to normal shading. |
| Extend the editor | Manage packages in **Tools → Add-ons** or [build a native or script add-on](Engine/doc/EDITOR_PACKAGES.md). |
| Export a game | Choose the start scene and build order in **Project → Scenes and Build**. |

This source distribution includes the engine, editor, SDK build tools and developer add-ons.
It omits example projects and media. Start with an empty project and import your own assets.
The editor has no bundled sky, logo, bitmap icons or 3D gizmo models in this build.
Use the Components panel to edit transforms. FXAA replaces SMAA when lookup data is absent.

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

Linux uses `sh build-linux.sh` with C++20, CMake, Ninja, GLFW, Vulkan and shader tools. macOS uses `sh build-macos.sh` with Vulkan and MoltenVK. Both paths require validation on their target systems. The packaged SDK targets Windows x64 Release.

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
