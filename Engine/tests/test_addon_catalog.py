"""Exercise profile selection without compiling dependencies or running user scripts."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
cmake = sys.argv[1] if len(sys.argv) > 1 else "cmake"


def check(directory):
    source = directory / "source"
    source.mkdir()
    for folder in (root / "addons").iterdir():
        if not (folder / "CMakeLists.txt").exists():
            continue
        manifest = folder / "addon.manifest"
        assert manifest.read_text(encoding="utf-8").split("|")[0] == folder.name
        (source / "addons" / folder.name).mkdir(parents=True)
        shutil.copy(manifest, source / "addons" / folder.name)
    (source / "CMakeLists.txt").write_text("""
cmake_minimum_required(VERSION 3.22)
project(Catalog NONE)
foreach(feature AUDIO PHYSICS 2D PARTICLES UI SHADOWS SCENE_BVH GTAO HIZ SSR CONTACT_SHADOWS PROBES SURFACE_CACHE RADIANCE_CASCADES)
    set(KROM_WITH_${feature} ON)
endforeach()
if(TEST_PLATFORM)
    set(CMAKE_SYSTEM_NAME "${TEST_PLATFORM}")
endif()
include("${CATALOG}")
foreach(dir IN LISTS paths)
    add_subdirectory("${dir}" external)
endforeach()
file(WRITE "${CMAKE_BINARY_DIR}/result" "${KROM_WITH_AUDIO}|${paths}")
""", encoding="utf-8")
    external = directory / "sample addon"
    external.mkdir()
    marker = directory / "executed"
    (external / "CMakeLists.txt").write_text(f'file(WRITE "{marker.as_posix()}" "ran")')
    selection = source / "UserAddons.txt"
    sample = "example|Example|1.0|Demo|Runtime|1|*|camera|-"
    build = directory / "build"

    def run(profile, lines, manifest=sample, error=None, platform=""):
        (external / "addon.manifest").write_text(manifest, encoding="utf-8")
        selection.write_text(lines.replace("PATH", external.as_posix()), encoding="utf-8")
        marker.unlink(missing_ok=True)
        result = subprocess.run([cmake, "-G", "Ninja", "-S", source, "-B", build,
                                 "-DCMAKE_MAKE_PROGRAM=" + os.environ.get("KROM_TEST_NINJA", shutil.which("ninja") or "ninja"),
                                 f"-DCATALOG={root.as_posix()}/cmake/AddonCatalog.cmake",
                                 f"-DKROM_ADDON_PROFILE={profile}", f"-DTEST_PLATFORM={platform}",
                                 "-DKROM_BUILD_EDITOR=" + ("ON" if profile == "Editor" else "OFF")],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if error:
            assert result.returncode and error in result.stdout and not marker.exists(), result.stdout
        else:
            assert result.returncode == 0, result.stdout
            return (build / "result").read_text(encoding="utf-8")

    assert run("Editor", "PATH").endswith(external.as_posix()) and marker.exists()
    for index, profile in enumerate(("Editor", "Game", "Export")):
        result = run(profile, "101|:audio\n010|PATH\n")
        assert result.startswith("101"[index] + "|") and marker.exists() == (index == 1)
    run("Editor", "PATH", sample.replace("camera", "unknown"), "requires unknown")
    run("Editor", "PATH", sample.replace("camera", "example"), "dependency cycle")
    run("Editor", "PATH", sample.replace("|1|*", "|2|*"), "Incompatible")
    run("Editor", "PATH", sample.replace("|*|", "|Other|"), "Incompatible")
    run("Editor", "PATH", sample.replace("example", "camera"), "duplicate")
    run("Editor", "PATH", "bad", "nine fields")
    run("Editor", "011|:ui", error="requires ui")
    run("Game", "PATH", sample.replace("Runtime", "Editor"), "Incompatible")
    run("Export", "110|:scene_bvh", error="requires scene_bvh")
    run("Editor", "", platform="Darwin")
    run("Editor", "PATH", sample.replace("|*|", "|Windows|"), "Incompatible", platform="Darwin")
    print("Add-on manifests, profiles and preflight checks passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
        check(Path(temp))
