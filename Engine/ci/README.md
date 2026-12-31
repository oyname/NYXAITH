# Release checks

Run these commands at the repository root in a clean checkout. Use a fresh output directory for each validation and one build at a time. The scripts limit compilation to four jobs and run tests serially.

```sh
python -B Engine/tools/release.py verify --out build/validation-01
```

The Windows x64 build requires Visual Studio 2022 (MSVC v143), the Windows SDK and redistributables, Vulkan SDK with DXC, CMake, Ninja, Git, Python 3.11+ and a GPU session. Linux requires C++20, GLFW, Vulkan, the shader tools and a graphical session. Native Linux validation and macOS coverage are pending.

This checkout has no project content. Verification checks the engine, editor and developer add-ons. Scene tests require separate local projects. No job publishes artifacts.
