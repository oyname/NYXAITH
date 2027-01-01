"""Local build and acceptance of public artifacts. No downloads or publication."""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

SOURCE = Path(__file__).resolve().parents[1]
WINDOWS = sys.platform == "win32"
EXT = ".exe" if WINDOWS else ""
APIS = ("dx12", "dx11", "vulkan") if WINDOWS else ("vulkan",)


def serial():
    os.environ.update(CMAKE_BUILD_PARALLEL_LEVEL="4", CTEST_PARALLEL_LEVEL="1")
    if WINDOWS:
        k = ctypes.windll.kernel32
        k.GetCurrentProcess.restype = ctypes.c_void_p
        process = ctypes.c_void_p(k.GetCurrentProcess())
        mask, system = ctypes.c_size_t(), ctypes.c_size_t()
        if not k.GetProcessAffinityMask(process, ctypes.byref(mask), ctypes.byref(system)):
            raise ctypes.WinError()
        jobs = sum([1 << i for i in range(64) if mask.value & (1 << i)][:4])
        if not k.SetProcessAffinityMask(process, ctypes.c_size_t(jobs)):
            raise ctypes.WinError()
        os.environ["LINK"] = os.environ.get("LINK", "") + " /CGTHREADS:1"
    elif hasattr(os, "sched_setaffinity"):
        os.sched_setaffinity(0, sorted(os.sched_getaffinity(0))[:4])


def run(*cmd, **kw):
    print("+", *cmd, flush=True)
    subprocess.run(cmd, check=True, **kw)


SAMPLES = ("DemoProject", "WebBounce", "WebGallery", "WebOrbit")


def projects(source):
    result = {}
    for name in SAMPLES:
        config = source.parent / "Examples/projects" / name / "krom-project.json"
        if not config.is_file() or config.resolve() != config.absolute():
            raise ValueError(f"Missing or linked example {config}")
        data = json.loads(config.read_text(encoding="utf-8-sig"))
        scenes = {p.stem for p in (config.parent / "Assets/Scenes").glob("*.json")}
        order = data["sceneOrder"]
        if not scenes or set(order) != scenes or len(order) != len(scenes):
            raise ValueError(f"{config}: sceneOrder does not cover every example exactly once")
        target = data["runtimeTarget"]
        if target != config.parent.name or not re.fullmatch(r"[a-zA-Z0-9_]+", target):
            raise ValueError(f"Unexpected example target {target}")
        result[target] = len(scenes)
    if not result:
        raise ValueError("No example projects")
    return result


def extra_scenes(project):
    # The sample launcher also offers standalone scenes outside sceneOrder.
    folder = project / "Assets/Scenes"
    return sorted(path for path in folder.glob("*.kscene") if not path.with_suffix(".json").exists())


def check_frames(log, count):
    marks = re.findall(r"KROM_SCENE_OK (\d+)/(\d+) frames=(\d+)", log.read_text(errors="replace"))
    if (len(marks) != count or [int(n) for n, _, _ in marks] != list(range(1, count+1)) or
            any(int(total) != count or int(frames) < 1 for _, total, frames in marks)):
        raise ValueError(f"Incomplete scene checks in {log}")


def scenes(source, binary, out, apis):
    examples = projects(source)
    out.mkdir(parents=True)
    for api in apis:
        for name, count in examples.items():
            exe = binary / "bin" / (name + "_" + api + EXT)
            log = out / f"{name}-{api}.log"
            with tempfile.TemporaryDirectory(dir=out) as tmp:
                project = Path(tmp) / name
                shutil.copytree(source.parent / "Examples/projects" / name, project,
                                ignore=shutil.ignore_patterns("shader-bin", "Build", ".*"))
                env = dict(os.environ, APPDATA=tmp, LOCALAPPDATA=tmp, XDG_CONFIG_HOME=tmp,
                           XDG_CACHE_HOME=tmp, TMPDIR=tmp, TMP=tmp, TEMP=tmp)
                with log.open("xb") as stream:
                    run(exe, project / "krom-project.json", "--check-scenes", cwd=exe.parent, env=env,
                        stdout=stream, stderr=subprocess.STDOUT, timeout=3600)
                check_frames(log, count)
                print(f"PASS {api} {name} {count}", flush=True)
                for i, scene in enumerate(extra_scenes(project), start=1):
                    extra = out / f"{name}-{api}-extra-{i}.log"
                    with extra.open("xb") as stream:
                        run(exe, project / "krom-project.json", "--check-scenes", "--scene-file",
                            scene.relative_to(project / "Assets").as_posix(), cwd=exe.parent, env=env,
                            stdout=stream, stderr=subprocess.STDOUT, timeout=3600)
                    check_frames(extra, 1)
                    print(f"PASS {api} {name} {scene.name}", flush=True)


def entries(source, kind):
    if kind == "examples":
        yield source / "LICENSE", Path("LICENSE")
        yield source / "licenses" / "NYXAITH-ASSETS.txt", Path("NYXAITH-ASSETS.txt")
        source = source.parent / "Examples"
    paths = subprocess.check_output(["git", "ls-files", "-z", "--", "."], cwd=source)
    for entry in paths.decode("utf-8").split("\0"):
        if not entry or entry.lower().endswith(".de.md"):
            continue
        rel = Path(entry)
        if rel.is_absolute() or any(p.startswith(".") or p.lower() == "private" for p in rel.parts):
            continue
        if kind == "examples":
            if rel.parts[0] == "projects":
                if (len(rel.parts) < 3 or rel.parts[1] not in SAMPLES or
                        (rel.parts[2] != "Assets" and rel.parts[2:] not in {
                            ("krom-project.json",), ("generated", "ScriptBindings.cpp")})):
                    continue
            elif rel.parts[0] not in {"addons", "src", "assets"} and entry != "README.md":
                continue
        elif rel.parts[0] in {"projects", "examples", "assets"}:
            continue
        path = source / rel
        if path.resolve() != path.absolute() or not path.is_file():
            raise ValueError(f"Unexpected public file {path}")
        yield path, Path("Examples") / rel if kind == "examples" else rel


def clean_copy(source, destination):
    destination.mkdir(parents=True)
    for path, rel in entries(source, "source"):
        if rel.as_posix() == "UserAddons.txt":
            continue
        target = destination / rel
        target.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(path, target)
    for path, rel in entries(source, "examples"):
        if rel.parts[0] == "Examples":
            target = destination.parent / rel
            target.parent.mkdir(exist_ok=True, parents=True)
            shutil.copyfile(path, target)
    (destination / "UserAddons.txt").write_bytes(b"")


def sdk_test(binary, sdk, out):
    probe = sdk / "bin/krom_sdk_smoke.exe"
    if probe.exists():
        raise FileExistsError(probe)
    shutil.copyfile(binary / "bin/krom_editor_loading_tests_dx12.exe", probe)
    try:
        def snapshot():
            return {p: (p.stat().st_size, p.stat().st_mtime_ns) for p in sdk.rglob("*") if p.is_file()}
        before = snapshot()
        temp = out / "user"
        temp.mkdir()
        env = dict(os.environ, APPDATA=str(temp), LOCALAPPDATA=str(temp), TMP=str(temp), TEMP=str(temp),
                   VULKAN_SDK="", DXC_PATH="", HTTP_PROXY="http://127.0.0.1:9", HTTPS_PROXY="http://127.0.0.1:9")
        env["PATH"] = os.pathsep.join(p for p in env["PATH"].split(os.pathsep) if "vulkansdk" not in p.lower())
        run(probe, "--sdk-project-flow", env=env, cwd=temp, timeout=900)
        if before != snapshot():
            raise ValueError("SDK changed during project test")
    finally:
        probe.unlink()


def build_source_core(source, out, engine):
    # Source distributions build the core before configuring the standalone editor.
    # An existing editor-only checkout continues to use its tracked core package.
    project = source.parent
    if not (project / "Core/src/ecs/World.cpp").is_file():
        return
    if not WINDOWS and not sys.platform.startswith("linux"):
        raise ValueError("Source release checks support Windows and Linux")
    core = out / "core-build"
    run("cmake", "-S", project, "-B", core, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
        "-DFETCHCONTENT_FULLY_DISCONNECTED=ON")
    run("cmake", "--build", core, "--parallel", "4")
    run("ctest", "--test-dir", core, "-j1", "--output-on-failure")
    run("cmake", "--install", core, "--prefix", engine / "Core" / ("Windows" if WINDOWS else "Linux"))


def verify(source, out, apis):
    # Rebuild from a detached copy without Git metadata or core sources in the editor directory.
    # Record the checked-in source identity for the packaging stage.
    out.mkdir(parents=True)
    revision = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=source, text=True).strip()
    copy = out / "Engine"
    binary = out / "build"
    clean_copy(source, copy)
    build_source_core(source, out, copy)
    assert not (out / "Core").exists()
    config = ["-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DFETCHCONTENT_FULLY_DISCONNECTED=ON",
              "-DKROM_BUILD_VULKAN=ON", "-DKROM_USE_GLFW=" + ("OFF" if WINDOWS else "ON")]
    if WINDOWS:
        config.append("-DKROM_BUILD_SDK=ON")
    for lib in ("JoltPhysics", "miniaudio"):
        dep = copy / "third_party" / lib
        if not dep.is_dir():
            raise ValueError(f"Missing local dependency {dep}")
        config.append(f"-DFETCHCONTENT_SOURCE_DIR_{lib.upper()}={dep.as_posix()}")
    run("cmake", "-S", copy, "-B", binary, *config)
    samples = projects(copy) if (copy.parent / "Examples/projects").is_dir() else {}
    targets = ["krom_addon_tests", "krom_addon_selection_tests", "krom_package_tests", "krom_engine_paths_tests"]
    if samples:
        targets.extend(["krom_gi_demand_tests", "krom_tests"])
    if WINDOWS:
        targets.extend(["krom_sdk", "krom_editor_loading_tests_dx12"])
    for api in apis:
        targets.append("krom_editor_" + api)
        targets.extend(f"krom_runtime_{name}_{api}" for name in samples)
    run("cmake", "--build", binary, "--parallel", "4", "--target", *targets)
    run(sys.executable, "-B", copy / "tests/test_release.py", cwd=binary)
    locale_args = ["--binary", binary / "bin/krom_editor_loading_tests_dx12.exe"] if WINDOWS else []
    run(sys.executable, "-B", copy / "tests/test_locales.py", *locale_args, cwd=binary)
    run("ctest", "--test-dir", binary, "-j1", "-R", "^(addon_|render_diagnostics|engine_paths)", "--output-on-failure")
    if samples:
        run(binary / "bin" / ("krom_tests" + EXT), "--renderer", cwd=binary / "bin")
    else:
        run(sys.executable, "-B", copy / "tests/test_render_diagnostics.py", cwd=binary)
    run(sys.executable, "-B", copy / "tests/test_addon_editor.py", binary, "--backend", apis[0])
    if samples:
        scenes(copy, binary, out / "scenes", apis)
    if WINDOWS:
        sdk = out / "installed"
        run("cmake", "--build", binary, "--parallel", "4", "--target", "krom_sdk", "krom_editor_loading_tests_dx12")
        run("cmake", "--install", binary, "--config", "Release", "--prefix", sdk)
        run(sys.executable, "-B", copy / "tests/test_sdk_addon.py", "--sdk", sdk, "--out", out / "Developer")
        sdk_test(binary, sdk, out)
    (out / "verified.json").write_text(json.dumps(dict(commit=revision, backends=apis,
        examples=samples, system=sys.platform), indent=2), encoding="utf-8")


def check_notices(source, sdk):
    notices = source / "licenses"
    for name, origin in (("DearImGui.txt", "imgui/LICENSE.txt"),
                         ("meshoptimizer.txt", "meshoptimizer/LICENSE.md")):
        if (notices / name).read_text(encoding="utf-8") != (source / "third_party" / origin).read_text(encoding="utf-8"):
            raise ValueError(f"License mismatch: {name}")
    if (sdk / "LICENSE").read_bytes() != (source / "LICENSE").read_bytes():
        raise ValueError("Incorrect package license")
    for name in ("README.txt", "NYXAITH-ASSETS.txt", "KROM-LICENSE.txt", "DearImGui.txt", "meshoptimizer.txt",
                 "Apache-2.0.txt", "JoltPhysics.txt", "Zstandard.txt", "BC7Enc.txt",
                 "cgltf.txt", "DejaVuSans.txt", "DirectXShaderCompiler.txt", "Lucide.txt",
                 "miniaudio.txt", "SMAA.txt", "stb.txt"):
        expected = source / "LICENSE" if name == "KROM-LICENSE.txt" else notices / name
        actual = sdk / "bin" / "licenses" / name
        if not actual.is_file() or not actual.stat().st_size or actual.read_bytes() != expected.read_bytes():
            raise ValueError(f"Missing or outdated notice: {name}")


def check_package_file(path, rel):
    # The only bundled media permitted in the distribution are the UI fonts and
    # the editor's own files, unchanged from the source tree.
    if rel.as_posix() == "bin/editor/fonts/lucide.ttf":
        if hashlib.sha256(path.read_bytes()).hexdigest() != "55e868f053500d4e4298fac5515f2d4f63a10aa7b263b022ff96c126cd9e95dc":
            raise ValueError(f"Unrecognized font: {rel}")
        return
    if rel.parts[:2] == ("bin", "editor") and len(rel.parts) == 3 and rel.suffix in {".png", ".glb", ".mat", ".hdr", ".json"}:
        original = SOURCE / "editor" / rel.name
        if not original.is_file() or original.read_bytes() != path.read_bytes():
            raise ValueError(f"Media or unexpected package file: {rel}")
        return
    if rel.as_posix() == "krom-sdk.json":
        fields = json.loads(path.read_text(encoding="utf-8-sig"))
        if any(key in fields for key in ("entities", "meshes", "scenes", "sceneOrder", "animations")):
            raise ValueError("Unexpected content in SDK metadata")
        return
    if rel.as_posix() == "LICENSE":
        return
    if rel.suffix.lower() not in {
            ".exe", ".dll", ".lib", ".h", ".hpp", ".inl", ".c", ".cpp", ".cmake",
            ".py", ".hlsl", ".wgsl", ".manifest", ".kas", ".txt", ".md", ".cppm"}:
        raise ValueError(f"Media or unexpected package file: {rel}")
    if rel.suffix.lower() not in {".exe", ".dll", ".lib"}:
        data = path.read_bytes()
        if (b"\x00" in data or data.startswith((b"#?RADIANCE", b"glTF", b"DDS ", b"\x89PNG"))
                or rel.name.lower() == "smaalookuptextures.inl"
                or (data.lstrip().startswith((b"{", b"[")) and
                    re.search(rb'"(?:entities|meshes|sceneOrder|scenes|animations)"\\s*:', data))):
            raise ValueError(f"Media or unexpected package file: {rel}")


def pack(source, out, kind, sdk):
    version = re.search(r"project\(\w+ VERSION ([0-9.]+)", (source / "CMakeLists.txt").read_text())[1]
    if kind == "examples":
        raise ValueError("Example archives are disabled for the source-only release")
    if kind in {"editor", "sdk"}:
        if sdk is None:
            raise ValueError("Provide the installed SDK directory")
        sdk = sdk.resolve()
        check_notices(source, sdk)
        manifest = json.loads((sdk / "krom-sdk.json").read_text(encoding="utf-8-sig"))
        if (manifest.get("version") != version or manifest["schemaVersion"] != 2 or not re.fullmatch("[a-f0-9]{64}", manifest["sdkBuildId"])
                or manifest["system"] != "Windows" or manifest["architecture"] != "x64"):
            raise ValueError("Unsupported SDK")
        version += "-" + manifest["sdkBuildId"][:12]
        platform = "windows-x64"
        files = []
        for p in sorted(sdk.rglob("*")):
            rel = p.relative_to(sdk)
            if (p.resolve() != p.absolute() or any(s.startswith(".") or s.lower() == "private" for s in rel.parts)
                    or rel.parts[0] not in {"bin", "include", "lib", "cmake", "tools", "templates",
                                            "licenses", "LICENSE", "krom-sdk.json", "sources", "Examples"}
                    or rel.parts[:2] == ("bin", "assets")
                    or (rel.parts[0] == "Examples" and len(rel.parts) > 1 and rel.parts[1] != "addons")
                    or p.suffix.lower() in {".pdb", ".obj", ".log", ".ini"}
                    or (p.suffix.lower() == ".cpp" and rel.as_posix() not in {
                        "sources/addons/script/ScriptModuleEntry.cpp", "sources/app/editor_scene_runtime.cpp",
                        "Examples/addons/SceneMeter/SceneMeter.cpp"})):
                raise ValueError(f"Unexpected package entry {p}")
            if not p.is_file() or p.name == "krom_sdk_smoke.exe" or p.name.lower().endswith(".de.md"):
                continue
            if kind == "editor" and rel.parts[0] == "Examples":
                continue
            if (kind == "sdk" and re.fullmatch(r"(krom|nyxaith)_editor_(dx11|dx12|vulkan)\.exe", p.name)):
                continue
            check_package_file(p, rel)
            files.append((p, rel))
        names = {rel.as_posix() for _, rel in files}
        required = {"bin/KromCore.dll", "cmake/KromConfig.cmake", "bin/tools/dxc.exe", "LICENSE",
                    "include/EditorAddon.h", "sources/app/editor_scene_runtime.cpp",
                    "bin/krom_addon_host.exe", "bin/Addons/SceneMeter/SceneMeter.dll", "bin/Addons/SceneMeter/addon.manifest",
                    "bin/Addons/ViewTools/addon.manifest", "bin/Addons/ViewTools/ViewTools.kas"}
        if kind == "sdk":
            required.update({"Examples/addons/SceneMeter/SceneMeter.cpp", "Examples/addons/EDITOR_PACKAGES.md"})
        if kind == "editor":
            # The editor requires the SDK to build and export projects.
            required.update(f"bin/nyxaith_editor_{api}.exe" for api in ("dx11", "dx12", "vulkan"))
        if required - names:
            raise ValueError(f"Incomplete package: {required-names}")
    else:
        raise ValueError(f"Unknown package type: {kind}")
    out.mkdir(parents=True, exist_ok=True)
    name = f"{kind}-{platform}-{version}"
    path = out / (name + ".zip")
    if (out / (name + ".sha256")).exists():
        raise FileExistsError(name)
    with zipfile.ZipFile(path, "x", zipfile.ZIP_DEFLATED) as archive:
        for p, rel in files:
            archive.write(p, name + "/" + rel.as_posix())
    with zipfile.ZipFile(path) as archive:
        if archive.testzip() is not None:
            raise ValueError(f"Corrupt archive {path}")
    with path.open("rb") as stream, (out / (name + ".sha256")).open("x") as checksum:
        digest = hashlib.sha256()
        for block in iter(lambda: stream.read(1024*1024), b""):
            digest.update(block)
        checksum.write(digest.hexdigest() + "  " + path.name + "\n")
    print(path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("task", choices=("verify", "scenes", "examples", "editor", "sdk"))
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--build", type=Path)
    parser.add_argument("--sdk", type=Path)
    parser.add_argument("--apis", nargs="+", choices=APIS, default=APIS)
    args = parser.parse_args()
    serial()
    output = args.out.resolve()
    if args.sdk and (output == args.sdk.resolve() or args.sdk.resolve() in output.parents):
        parser.error("Keep the installed SDK immutable")
    if any(output == d or d in output.parents for d in (SOURCE, SOURCE.parent / "Examples")):
        parser.error("Use a separate output directory outside the engine and examples")
    if args.task == "verify":
        if output.exists():
            parser.error("Use a new validation directory")
        verify(SOURCE, output, args.apis)
    elif args.task == "scenes":
        if not args.build:
            parser.error("Provide the configured --build directory")
        scenes(SOURCE, args.build.resolve(), output, args.apis)
    else:
        pack(SOURCE, output, args.task, args.sdk)
