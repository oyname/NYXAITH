# NYXAITH 3D Engine

This directory contains the editor, renderer, runtime and add-ons. Build from the repository root first to generate a matching core package. The compiler, C++ standard library and runtime settings must agree with the core binaries. Rebuild project modules after changing the core package.

## Editor menus

| Menu | Purpose |
|---|---|
| View | Show panels or reset the layout |
| Edit | Undo, redo, 2D settings and editor preferences |
| Tools | Animation, controllers, UI, particles, sprites, assistant, add-ons and the project's own tools |
| Debugging | Normal view (F1), profiler, GPU diagnostics and FPS statistics |
| Layers button in the viewport | Shading, overlays, bookmarks, previews, on-demand rendering and supported rendering tools |

Select the interface language in the launcher or under **Edit → Editor Settings → General → Interface Language**. The catalogs are [en.json](addons/editor/locales/en.json) and [de.json](addons/editor/locales/de.json). CMake embeds them in the editor. After editing a catalog, run `python -B tests/test_locales.py` and rebuild.

## Editor tools

A project can extend the editor with its own windows, menus and inspector sections, for example a terrain editor. The editor itself is not rebuilt.

1. Choose **Tools → Project Tools → New Tool (C++)**. The editor creates `Assets/Editor/MyTool.cpp`.
2. Switch it on in the **Manage Tools** window and open it with **Tools → Project Tools → MyTool**.
3. Change the file and save it. The editor compiles and reloads the tools, open windows stay open. Compiler errors appear in the console and the previous version keeps running.

Every new project contains the terrain editor in `Assets/Editor` and two scripts in `Assets/Scripts`: `WalkController` for a figure and `CarController` for a vehicle. Change these files as you like. All tools are under **Tools → Project Tools**; **Manage Tools…** there lists all of them and switches them on and off. Only tools that are on are in the menu, new ones start switched off.

```cpp
#include "nyx_editor.h"

class Hello final : public Nyx::Editor::Window
{
    void OnGui(Nyx::Editor::IEditor& editor, Nyx::Editor::IGui& gui) override
    {
        if (gui.Button("Create an object"))
            editor.Create("Object", {0.f, 1.f, 0.f});
    }
};
NYX_EDITOR_WINDOW(Hello, "My Tools/Hello")
```

[nyx_editor.h](include/nyx_editor.h) describes all functions: widgets, mouse and helper lines in the scene, objects, components, project files, meshes and undo. Exported games do not contain the tools. Opening a project runs its tools, so open only projects you trust.

## Add-ons

**Tools → Add-ons → Packages** installs native and script packages without rebuilding the editor. The public header is [EditorAddon.h](include/EditorAddon.h), examples are in [Examples/addons](../Examples/addons).

**Tools → Add-ons → Engine and development** controls compiled modules. The catalog shows build status, live usage and planned profiles. Hover over names for details. Diagnostics list unavailable modules. Installed SDKs expose a read-only build configuration.

1. Choose **Install from folder** or enter the path. Reload to discover direct children of `UserAddons/`. The initial scan reads metadata.
2. Select Editor, Game and Export independently. Play uses the running editor modules. Resolve dependency warnings before building.
3. Review the source and build scripts. Native code and CMake run with your permissions. Confirm trust, stop Play and any other build, then select **Apply and build editor**.
4. If registration checks pass, save your scene and open the new executable. A failed build restores the previous selection and launch path when no external change intervened.

### Static extension example

[EditorAddon](../Examples/addons/EditorAddon) contains a CMake project and a UTF-8 `addon.manifest`. The nine fields are ID, display name, version, description, type, API, platform list, dependency IDs and registration name. Use commas for lists, `*` for all platforms and `-` for no dependencies or registration.

```text
catalog.example|Example tool|1.0.0|Display a custom editor window|Editor|1|Windows,Linux|editor|catalog.example
```

```cmake
if(KROM_BUILD_EDITOR)
    add_library(catalog_example STATIC Probe.cpp)
    target_link_libraries(catalog_example PRIVATE engine_editor engine_core)
    krom_editor_extension(catalog_example RegisterCatalogExample)
endif()
```

The registration name must match `IEditorExtension::Name()`. `EditorWindowEntry::menu` selects a menu and `only3D` hides a window in 2D. Runtime modules use `krom_runtime_addon(target)`. For serializable components, see [camera serialization](addons/camera/CameraSerialization.hpp) and `krom_scene_addon`.

`UserAddons.txt` is local. Prefixes such as `100|` enable a module for editor, game and export in that order. Use the manager to make changes. A manually entered path is trusted by the build. Use separate build directories with `-DKROM_BUILD_EDITOR=OFF` and `-DKROM_ADDON_PROFILE=Game` or `Export` when configuring another profile.

## Verification

Run the following from this directory after installing the core. Use a fresh build directory. The extra integration test in `tests/test_addon_editor.py` deliberately fails a build, restores the configuration and checks a repaired add-on in an isolated Ninja build.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DKROM_BUILD_VULKAN=ON -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build build --parallel 4 --target krom_editor_vulkan krom_addon_tests krom_addon_selection_tests krom_package_tests
ctest --test-dir build -R "^addon_" --output-on-failure -j1
```

The editor argument `--check-addons krom.addons 2d` checks registration without a graphics device. Omit `2d` if disabled.

[Optional graphics tools](optional/README.md) · [Release checks](ci/README.md) · [MPL 2.0](LICENSE) · [Graphics and model rights](licenses/NYXAITH-ASSETS.txt) · [Third-party notices](licenses/README.txt)
