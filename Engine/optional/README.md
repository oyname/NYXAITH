# Optional graphics tools

The editor checks the active device and dependencies before showing tools. Open a 3D scene, then use the layers button for rendering tools or **Debugging** for diagnostics. Configure with `-DKROM_OFFLINE_TOOLS=OFF` to disable automatic inclusion.

| Tool | Requirements and limits |
|---|---|
| CPU path tracing | Loaded static meshes. Supports diffuse base color, emission, shadows, point and directional lights and a constant sky. Textures, transparency, area lights and skinning are outside its scope. |
| DXR ray test | Windows, DX12, DXC and DXR tier 1.0 or higher. Captures geometric normals and directional shadows on up to one million static triangles. The driver's DXR tier does not identify dedicated RT cores. |
| Open Image Denoise | OIDN 2 CPU runtime and CMake package. Filters a copy of the path tracer's linear HDR image. |
| FSR 1.0 | Windows, DX12, DXC, FSR 1 headers and the offline path tracer. EASU doubles the offline preview dimensions after tone mapping. Game resolution is unchanged. |
| [RenderDoc](renderdoc/README.md) | Local API header and a session launched through RenderDoc. |

Set `CMAKE_PREFIX_PATH` for OIDN or `FSR_ROOT` for the FSR headers. Supply the corresponding runtime libraries locally and review their licenses separately. Render results go into new numbered folders containing `linear.pfm` and `preview.ppm`. Reconstructed HDR values after FSR are approximate.

To test in an isolated Ninja build with an empty add-on selection, run `python -B tests/test_addon_editor.py build --backend dx12 --offline` from the engine directory. The test deliberately breaks and repairs an extension. A DXR return code of 77 indicates an unavailable device.
