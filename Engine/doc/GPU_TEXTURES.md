# GPU textures in exported games

## Enable or revert compression

The editor has two independent build options. Both `settings.gpuTextures` and `settings.assetPacks` default to disabled for new and existing projects. GPU texture compression applies to desktop builds and WebGPU quality mode. Turn it off and export again to restore the original textures.

Use a separate empty staging directory for each comparison. The command-line tool prepares the content trees. The editor adds the runtime, shaders and licenses.

    cmake --build out/desktop --target krom_texture_encoder -j4
    python -B tools/asset_pack.py <test-copy> --stage out/reference --loose --no-gpu-textures
    python -B tools/asset_pack.py <test-copy> --stage out/packed --no-gpu-textures
    python -B tools/asset_pack.py <test-copy> --stage out/gpu --loose --gpu-textures
    python -B tools/asset_pack.py <test-copy> --stage out/both --gpu-textures
    python -B tools/web_export.py <test-copy> --bindings-refreshed --quality --gpu-textures --asset-packs

On Windows set `_CL_=/MP1` and run one build at a time with up to four jobs. Use two workers each for Emscripten and Binaryen. The Windows editor build includes the encoder. Set `--texture-encoder <EXE>` or `KROM_TEXTURE_ENCODER` for a custom path.

The export cache lives under `%LOCALAPPDATA%/KROM/texture-cache` or `KROM_TEXTURE_CACHE`. The cache key includes the source hash, role, tool hashes, profile, mip policy and quality. The exporter checks the header, length and CRC on cache hits.

## Texture selection

Material slots, material graphs and external glTF images determine roles. The optional project file `texture-import.json` maps relative asset paths to `original`, `color`, `linear` or `normal`. To keep an image lossless, use an override like this.

    {"Textures/logo.png":"original"}

| Role | GPU format | Processing |
|---|---|---|
| Color and emission | BC7 sRGB | Generate color mips in linear space |
| Linear material data | BC7 UNORM | Preserve channel positions |
| Tangent-space normals | BC5 UNORM | Store linear XY, reconstruct Z, renormalize mips and preserve the sign of normal strength |
| Transparency, UI, fonts, sprites, HDR/IBL and unknown roles | Original | Keep the source image |

A single partially transparent texel disables compression. Masked and transparent materials retain original color images even for opaque sources. BC7 can round alpha 255 to 254, which changes an alpha test at a threshold of 1.

Normals require nonnegative Z and squared length between 0.94 and 1.06 at every texel. Composite normal graphs, embedded images and unsupported formats retain their source data. Desktop builds can create multiple variants of one path. Web builds retain the original for ambiguous paths. Use `original` explicitly for precision data or dynamically addressed images shared with UI.

`asset-report.json` records the selection, exceptions, source file, format, mip count, `sourceGpuBytes` and `gpuBytes` for each image. GPU byte counts measure individual mip chains. Track reuse, actual residency, CPU data, HTTP traffic and pack sizes separately.

## Encoding and loading

The offline C++ encoder uses [bc7enc and rgbcx](../third_party/bc/README.md) under the [MIT option](../licenses/BC7Enc.txt). It requires no ISPC compiler. BC7 uses up to 32 partitions with color or linear weights. BC5 uses the high-quality variant. The engine importer processes the image first. The encoder repeats the last valid texel at block edges and stores mip levels from level 0 down to 1 × 1. Each mip uses `ceil(width/4) × ceil(height/4) × 16` bytes.

The 48-byte little-endian `.kbc` v1 header starts with `KROMBC` followed by bytes 1 and 0. Six 32-bit values store the role (1 color, 2 linear, 3 normal), width, height, mip count, RGBA base-image CRC32 and payload CRC32. Four floats store the linear mean computed before compression for web GI.

### Windows

Exports keep source images for CPU queries, GI and fallback. The asset pipeline verifies the role, dimensions, mips, source, payload and device support before creating a GPU texture. On failure it retains the RGBA chain. The actual GPU handle determines BC5 shader selection. DX11 uses the original when either base dimension is indivisible by four. Vulkan enables available BC support and checks sampling, filtering and transfers. Desktop compression reduces GPU payload while increasing distribution size and retaining a CPU copy.

### WebGPU

The web exporter prepares separate packs for BC data and corresponding originals. An adapter query selects one set before startup. Without asset packs all scenes preload the selected variant. Quality mode requests BC only on compatible devices. Prepared mips go directly to the queue. A software decoder supplies the base level for CPU queries.

If the second adapter or device request fails, BC support is missing or BC data is corrupt, the page reloads once with original textures. Other URL options survive and the game restarts. Further errors in original mode appear directly. Set `?originalTextures=1` to force originals at startup. WebGPU Basic retains source images. The measurement tool records creation and upload bytes by format. It cannot observe garbage collection without explicit `destroy()` when estimating peak usage.

ASTC and ETC2 require separate encoder profiles and device tests. A shared KTX2/Basis transport would require a browser transcoder, processing time and temporary memory. Until these costs are measured, devices without BC use original textures. Android and iOS remain unverified.

## Verification

    python -B tests/test_asset_gpu.py
    python -B tests/asset_texture_quality.py <test-copy> out/gpu
    python -B tests/test_web_delivery.py
    node tests/asset_web_variants.cjs <URL>
    python -B tests/capture_gallery.py out/gallery-both --masks 7 --ibl --fixed-60hz --asset-export out/both
    python -B tests/capture_gallery.py out/room-both --room <room-copy> --fixed-60hz --asset-export out/room-export

The optional texture comparison requires Pillow and NumPy. It verifies source and output hashes and decodes the base level independently. For packed exports add `--cache <KROM_TEXTURE_CACHE>`. Each image contributes up to 65,536 reproducibly selected texels. Results report 8-bit channel errors and normal angle deviations in degrees.

The browser test requires Playwright, Chrome with BC support and a quality export using at least one BC texture. It checks scene order, GPU uploads, original mode and simulated adapter, device and download failures.

Use matching test projects and exports for each capture. Run each backend separately.

    krom_editor_loading_tests.exe --gallery <test-copy>/krom-project.json <image-folder> --fixed-60hz --asset-export <staging-folder>
    krom_editor_loading_tests_dx11.exe --gallery <test-copy>/krom-project.json <image-folder> --fixed-60hz --asset-export <staging-folder>

For repeatable comparisons use `--fixed-60hz` in every variant including the reference. Each frame advances shaders, simulation, GI, exposure, sprites and UI by 1/60 s. Presentation remains uncapped and `time_ms` records elapsed wall time. Without this option, capture uses 30 warm-up frames and real-time updates.

After shaders are ready, fixed mode resets active GI. From warm-up frame 300 it checks the mean brightness of each 60 × 60 pixel tile every 30 frames. Two consecutive intervals must have a mean absolute change of at most 0.35 levels and no tile above 2.0 levels, using 8-bit RGB weights of 0.2126, 0.7152 and 0.0722. Capture begins at frame 360 or later. Warm-up continues in 60-frame batches and stops with an error at 900 frames without convergence.

Use a static scene for this check. Compare `sim_frame`, `render_frame` and `warmup_frames` in `frames.csv` and establish variation between two identical reference runs first. Check real-time runs for jumps after long frame intervals.

The editor uses the test copy's scene, scripts and camera path. The asset pipeline resolves available export files including mounted packs. Confirm successful uploads in `KROM GPU:` logs. Also launch the full game without the source project. Compare 120 frames each at rest, in motion, immediately after stopping and during object movement. See [asset pack benchmarks](ASSET_PACKS.md) for the procedure and its limits.

## Previous measurements

In an isolated DemoProject export with the full scene list, 17 variants used 520,084,604 bytes of RGBA mips and 130,038,928 bytes of BC mips. Zstd export with verification took about 177 seconds under concurrent build load. The seven-mip WebGallery grid texture shrank from 21,844 to 5,488 bytes. Its unencoded Emscripten response grew from 209 bytes for PNG to 5,536 bytes for BC7 including the header. Total GPU usage, image stability and release readiness require separate checks.

### Independent decoding comparison

Pillow 11.3.0 decoded the base level with random seed 42. All 4,096 WebGallery grid RGBA texels matched exactly after BC7. The first DemoProject export contributed 65,536 texels each from 16 BC7 variants and one BC5 variant. The highest 95th percentile of absolute RGB channel error was 4 out of 255. The largest individual error was 49 out of 255 in `Textures/color2.png`. Inspect those edges closely. Alpha differed by up to 1. For the BC5 variant `apache15_3.png`, mean angular error was about 0.003 degrees and the maximum was 0.65 degrees. Use rendered sequences to judge mip transitions, specular edges and temporal stability.
