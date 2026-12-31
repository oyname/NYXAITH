# Lossless asset packs

Asset packs combine files into indexed archives. [GPU texture compression](GPU_TEXTURES.md) is a separate export setting.

## Export tools

Run these commands from the engine directory with Python 3.11 or later. Give each test export its own empty staging directory.

    python -B tools/web_assets.py ../Examples/projects/DemoProject --web
    python -B tools/asset_pack.py ../Examples/projects/DemoProject --stage out/asset-test/demo --codec zstd --block 262144
    python -B tools/asset_pack.py <archive.pak>
    python -B tools/asset_pack.py ../Examples/projects/DemoProject --stage out/asset-test/loose --loose

1. List dependencies for the web profile. Omit `--web` for Windows.
2. Write `Content/*.pak`, then `asset-report.json` and finally `krom-project.json`. Use `--previous <old-content-directory>` to reuse packs. The exporter checks even cached blocks against every source byte and verifies SHA-256 before publishing the result.
3. Inspect an existing archive.
4. Write loose files from the same selection and generate a comparison report.

Zstd requires the Python `zstandard` package, Python 3.14 with `compression.zstd`, or libzstd on the export machine. Set `KROM_ZSTD_LIBRARY` to an absolute library path if needed. Use `--codec raw` without extra modules. The game runs without Python.

## PAK v1

The format uses little-endian fields without padding. A 40-byte header contains `KROMPAK` followed by version byte 1, block size and file count (u32 each), index position and length (u64 each), block count and CRC32 (u32 each). Compute the zlib CRC32 over the first 36 bytes followed by the index. Consecutive payload blocks start at byte 40. The index ends exactly at the end of the file.

* Each file entry stores a logical offset and length (u64 each), UTF-8 byte count (u16) and slash-separated relative path. Files sorted by path form one contiguous stream. Empty files occupy no payload space.
* Block entries follow. Each contains the absolute offset (u64), stored and decoded sizes, codec (0 raw or 1 Zstd), stored CRC32 and decoded CRC32 (all u32). The exporter uses Zstd level 3 when savings reach 5%. All decoded blocks except the last are 256 KiB or 1 MiB.
* Limits per pack are a 64 MiB index, 500,000 files, 1,024 bytes per path and 2 GiB minus one byte per file. CRC32 detects corruption and provides no authentication. Shared blocks contribute to `exportBytes` in proportion to raw file size. The pack total also includes the header and index.

## Initial tool comparison

A single run on DemoProject at revision `a1c73eb` used the original scene list starting at Room 2. Verification covered all 245 files and 313,713,245 source bytes. CPU time measures decoding in the Python verifier only.

| Codec | KiB | Bytes including index | Export and verification (s) | Decoder CPU (ms) |
|---|---:|---:|---:|---:|
| raw | 256 | 313759443 | 11.39 | 0 |
| raw | 1024 | 313734271 | 11.96 | 0 |
| Zstd | 256 | 263767568 | 16.23 | 469 |
| Zstd | 1024 | 265595861 | 15.78 | 359 |

The 256 KiB Zstd blocks produced the smallest archive in this run and were selected for the initial runtime comparison.

## Editor and Windows

Enable asset packs for Windows and web in the project's build settings and save. `settings.assetPacks` defaults to `false`. Windows loads packs when the exported project contains an `assetPackages` list. Disable the option and export again to return to loose files.

The editor copies the input before building. Packaging reports progress and supports cancellation. After successful warm-up, an earlier export remains in a timestamped `.previous-` directory. A failed export leaves the previous destination intact.

The source tree and installed SDK include the Python scripts under `tools`. The editor searches PATH and then the local Emscripten SDK. The default `--codec auto` logs a warning and writes raw blocks if Zstd is unavailable. `--codec zstd` requires the library. Windows links the [Zstandard 1.5.7 decoder](../licenses/Zstandard.txt) statically.

Only indexed files are visible under `Content`. Other paths use the regular filesystem. The reader uses two job workers for independent blocks, shares pending requests and caches up to 32 MiB of decoded blocks using least recently used eviction. Reads finish before mount replacement. An invalid index blocks a project switch. A damaged block raises an error on access.

In scripts, use `engine::platform::StdFilesystem` or `engine::platform::AssetInput` to open packaged files instead of `std::ifstream`. Keep saves, logs and shader caches outside `Content`.

Windows reports unfamiliar runtime files as `unclassified runtime path`. The web profile follows references in scenes, prefabs, UI, material graphs, controllers, glTF and attached scripts. When it detects dynamic calls it includes the entire resource class. For paths that static analysis cannot discover, add relative patterns such as `["Sprites/runtime/*.png"]` to `web-assets.json` in the project directory. These entries apply to all scenes. Web exports require the default `Assets` directory.

## Web and HTTP

Use a saved test project with current bindings and a configured web toolchain. The web build limits Emscripten and Binaryen to two workers each.

    python -B tools/web_export.py <project> --bindings-refreshed --asset-packs --zip
    python -B tools/web_export.py <project> --bindings-refreshed --no-asset-packs
    node tools/web_host.cjs <project>/Build/Web
    node tools/web_host.cjs <project>/Build/Web --brotli

The project setting applies unless the command line overrides it. Use `--scene <name>` for a single-scene preview. Full exports preserve scene order. Startup loads only groups needed by the first scene. Files used by the same set of scenes share `.data` parts targeting 128 MiB. Individual assets up to 200 MB can remain intact.

The exporter checks for a root `index.html`, 500 MB unpacked, 200 MB per file, 1,000 files and paths up to 240 characters. Check the [hosting requirements](https://itch.io/docs/creators/html5#zip-file-requirements) before upload. `--zip` additionally writes `Build/Web.zip` for upload.

`LoadScene` and `LoadSceneAdditive` return a pending handle for missing packs. Activation follows on the next frame after download. `LoadSceneAsync` preloads data. `IsSceneReady` and `ActivateScene` remain available. On a network error the active scene keeps running. Retry or cancel in the UI. The HTML integration exposes `Module.kromPacks.preload(name)`, `progress(name)`, `retry(name)` and `cancel(name)`. Progress counts uncompressed bytes. Mounted groups remain available until page navigation.

The local server prints its URL. Unversioned files support `ETag` and `If-None-Match`, with HTTP 304 for unchanged content. Repeat both profiles after changing servers. With `--brotli` the server negotiates `Accept-Encoding` and returns `Content-Encoding: br` and `Vary: Accept-Encoding` for suitable files. Browsers handle decoding. Use the plain static export when server headers cannot be configured.

### HTTP data test

A temporary DemoProject sequence used DetriZ, Scene 2D and Room 2, the Emscripten file packager and a local HTTP server. The counts cover new response bodies including project configuration and exclude headers, player and IBL bake. All four files passed SHA-256 verification after HTTP decoding. Browser startup was outside this test.

| Scene | Uncompressed (bytes) | Brotli (bytes) |
|---|---:|---:|
| DetriZ | 738371 | 13954 |
| Scene 2D | 3306625 | 3306638 |
| Room 2 | 79134368 | 67797860 |
| Total | 83179364 | 71118452 |

### WebGPU browser test

Headless Chrome ran at 720 × 450 on a local static server without Brotli or browser caching. A script switched scenes in a DemoProject copy. The quality profile enabled shadows, SSR and GI with prepared IBL. Counts include HTML and player response bodies and exclude headers. Five cold and warm starts still need timing.

| Request | Original export (bytes) | Scene packs (bytes) |
|---|---:|---:|
| DetriZ startup | 103554792 | 7333709 |
| First switch to Scene 2D | 0 | 3302478 |
| First switch to Room 2 | 0 | 92915008 |
| Eight more switches | 0 | 0 |
| Total | 103554792 | 103551195 |

The first scene transferred 92.9% fewer bytes. Totals across the three scenes were nearly identical. A second test forced two HTTP 503 responses for a subsequent pack. DetriZ continued rendering. Cancelling preserved the scene. Retrying loaded Scene 2D, followed by Room 2 and a return to DetriZ. All 23 ZIP entries matched the export byte for byte. Embedded hosting browsers still need testing.

## Benchmarks and tests

Use isolated exports with at least two playable scenes and a camera. Place the desktop runtime, shaders, licenses and DLLs beside `krom-project.json` and `Content`. Install the matching shader tool on the target machine. Disable other scene drivers and test scripts.

    python -B tools/asset_benchmark.py <Export>/DemoProject_vulkan.exe out/results/vulkan.json --profile vulkan-pak --device "<GPU>" --driver "<Version>" --commit <Commit>
    python -B tools/asset_benchmark.py <Export>/DemoProject_dx11.exe out/results/dx11.json --profile dx11-pak --device "<GPU>" --driver "<Version>" --commit <Commit>
    node tests/asset_web_benchmark.cjs <URL> out/results/web.json <Commit> "<GPU>" "<Version>"
    python -B tools/asset_benchmark.py --summarize out/results/web.json

The desktop driver uses five fresh copies without engine shader or IBL caches and repeats each launch in the same copy. OS file and driver caches stay intact. A single `<EXE> <path-to-krom-project.json> --asset-benchmark` run writes `asset-measurements.json` in the working directory. It uses a hidden 960 × 540 window with audio disabled and uncapped presentation. Each run switches scenes ten times in project order. Each switch records 120 frame times after five quiet frames with no shader jobs pending.

The report measures time to first presentation and shader readiness. `readMs` covers binary `StdFilesystem::ReadFile` calls. `GetThreadTimes` limits the precision of Zstd CPU measurements. `textureUploadBytes` and `peakTexturePayloadBytes` track uploads and loaded texture data in the asset pipeline. `sampledLocalVideoBytes` samples per-process local DXGI usage across adapters at scene starts and includes other GPU resources. The OS reports `peakWorkingSetBytes`.

The browser driver requires Node, Playwright and Chrome with WebGPU. It uses five fresh browser contexts with a repeat launch in each. It records Navigation and Resource Timing `transferSize` at the first submitted frame and overall, individual requests and `.data` request durations. Browsers estimate header bytes. Texture estimates cover known WebGPU formats with COPY_DST and TEXTURE_BINDING. `peakJsHeapBytes` covers the JS heap only. Unavailable measurements such as physical WebGPU allocation remain null. Compare results separately by backend, driver, project and profile. Release review requires image sequences and independent runtime measurements.

    python -B -m unittest discover -s tests -p "test_asset_*.py"
    python -B tests/test_web_export.py
    python -B tests/test_web_delivery.py
    cmake --build out/desktop --target krom_asset_reader_tests -j4
    ctest --test-dir out/desktop -R "^asset_packages$" --output-on-failure

Use disposable project copies with scripts for editor integration tests. The desktop driver creates a temporary project. The web export updates bindings in the supplied copy. Repeat with the matching DX11 test executable.

    out/desktop/bin/krom_editor_loading_tests.exe --external-export-only <test-copy> --asset-packs
    out/desktop/bin/krom_editor_loading_tests.exe --web-export <test-copy>/krom-project.json --asset-packs --quality

The reader test is configured on Windows with Python 3.11 or newer. Set `_CL_=/MP1` for MSVC and run one build at a time.

## Previous results

An independent C++ reader verified 245 files in raw 256 KiB archives and both Zstd sizes, including concurrent reads and 30 remounts in total. The first three-scene shader warm-up with packed content took 75.145 s on Vulkan and 405.084 s on DX11. The loose files already contained a missing prefab reference to `Models/cubue.glb` and the invalid particle shader `kaputt.ps.hlsl`.

Loose runs took 60.139 s and 326.228 s respectively. The packed runs took about 25% and 24% longer. Both outputs had 636 shader files of equal total size. Concurrent build activity, test order and differences in the older loose file selection limit this comparison. Repeat with identical assets and no competing build before enabling packs by default. These figures measure shader warm-up only. Image quality still needs verification.
