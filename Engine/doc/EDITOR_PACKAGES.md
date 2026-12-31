# Distributing an editor package

Users install packages from **Tools → Add-ons → Packages**. Only the developer needs the compiler. The SceneMeter sample uses the public `EditorAddon.h` header without linking engine libraries.

## Build a native package

Copy the installed SDK's `Examples/addons/SceneMeter` to an empty working directory. Run these commands there from a developer shell with a compatible 64-bit C++ compiler, CMake and Ninja. Substitute the absolute path of your unpacked SDK.

```sh
cmake -S SceneMeter -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DEDITOR_SDK="D:/My SDK"
cmake --build build --parallel 4
cmake --install build --prefix Package
```

Distribute the whole `Package/SceneMeter` folder, including its manifest and library. Windows uses a DLL, Linux a shared object and macOS a dylib. Only Windows x64 has a tested binary SDK. Dependencies must be available on the target system.

The `EditorAddonV1` entry point returns a descriptor and strings that remain valid until process exit. The host checks a module with an empty scene. Avoid side effects during this probe. Return a null-terminated UTF-8 command list of at most 4,095 bytes. A nonzero return code signals failure. A separate process isolates native crashes and runs with the user's permissions.

## Manifest and script

The UTF-8 manifest uses nine fields on one line. They specify ID, display name, semantic version, description, Native or Script, API version, platforms, dependencies and entry file stem. Native descriptor IDs and versions must match the manifest.

```text
scene_meter|Scene statistics|1.0.0|Report selection percentage.|Native|1|Windows,Linux,Darwin|-|SceneMeter
```

Separate dependency IDs with commas. A dash means no dependencies. Supply each dependency under `dependencies/ID` or use an installed or built-in package. Check every included module before confirming trust.

The `ViewTools` example uses a UTF-8 script. Each line contains a command such as `toggle grid`, `toggle overlay`, `open profiler` or `message Text`. Message parameters include `{objects}`, `{selected}`, `{setting}`, `{grid}` and the localized labels `{objects_label}`, `{selected_label}` and `{grid_label}`. Lines starting with # are comments. Native packages return the same command format. Validation runs before any action.

## Test in the editor

1. Choose **Install** for a bundled package or **Choose folder** for your own. Review the source and dependencies. Confirm trust and choose **Check and install**.
2. Select some scene objects and use **Run**. Change the label under **Settings** and select **Save**. Toggle **Active** to disable or enable the installed package.
3. For an update, increase the version in the manifest and native descriptor. Choose the new folder, confirm trust and click **Update**. The previous installation remains available if validation fails.
4. Use **Uninstall** to remove a package. **Undo** restores the last state across a restart. The original source folder stays intact. Use **Diagnostics** to remove a broken package.

Static C++ extensions with engine access use **Engine and development** and require rebuilding the editor.
