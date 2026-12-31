"""Serial opt-in integration test. Use a configured, idle Ninja editor build."""
import argparse
import os
from pathlib import Path
import shutil
import sys
import subprocess

source = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("build", type=Path)
parser.add_argument("--backend", choices=("dx11", "dx12", "vulkan"), default="vulkan")
parser.add_argument("--offline", action="store_true", help="Also test the CPU path tracer and DXR on DX12")
args = parser.parse_args()
if args.offline and sys.platform == "darwin":
    parser.error("The offline extensions currently target Windows and Linux")
binary = args.build.resolve()
cache = (binary / "CMakeCache.txt").read_text(encoding="utf-8").splitlines()


def cached(key):
    return next(row.split("=", 1)[1] for row in cache if row.startswith(key + ":"))


if Path(cached("CMAKE_HOME_DIRECTORY")).resolve() != source or cached("CMAKE_GENERATOR") != "Ninja":
    raise SystemExit("Expected a Ninja build of this editor source tree")
if os.name == "nt":
    import ctypes
    ctypes.windll.kernel32.GetCurrentProcess.restype = ctypes.c_void_p
    process = ctypes.c_void_p(ctypes.windll.kernel32.GetCurrentProcess())
    mask, system = ctypes.c_size_t(), ctypes.c_size_t()
    if not ctypes.windll.kernel32.GetProcessAffinityMask(process, ctypes.byref(mask), ctypes.byref(system)):
        raise ctypes.WinError()
    jobs = sum([1 << i for i in range(64) if mask.value & (1 << i)][:4])
    if not ctypes.windll.kernel32.SetProcessAffinityMask(process, ctypes.c_size_t(jobs)):
        raise ctypes.WinError()
elif hasattr(os, "sched_setaffinity"):
    os.sched_setaffinity(0, sorted(os.sched_getaffinity(0))[:4])
previous = Path(cached("KROM_ADDON_FILE"))
if previous.read_bytes():
    raise SystemExit("Use a test build with an empty selection")
cmake = cached("CMAKE_COMMAND")
target = "krom_editor_" + args.backend
scratch = binary / "catalog-test"
scratch.mkdir()
selection = scratch / "selection.txt"
selection.write_bytes(b"")
env = dict(os.environ, CMAKE_BUILD_PARALLEL_LEVEL="4", CTEST_PARALLEL_LEVEL="1",
           LOCALAPPDATA=str(scratch / "user"), XDG_CONFIG_HOME=str(scratch / "user"),
           TMP=str(scratch), TEMP=str(scratch), TMPDIR=str(scratch))


def run(*cmd):
    subprocess.run(cmd, check=True, env=env, cwd=binary)


def configure(path):
    run(cmake, "-S", source, "-B", binary, "-DKROM_ADDON_FILE:FILEPATH=" + path.as_posix())


def build(*targets):
    run(cmake, "--build", binary, "--parallel", "4", "--target", *targets)


try:
    shutil.copytree(source.parent / "Examples/addons/EditorAddon", scratch / "External example")
    (scratch / "External example/Probe.cpp").rename(scratch / "External example/Probe.cpp.in")
    configure(selection)
    build(target, "krom_addon_selection_tests")
    test = "krom_addon_selection_tests" + (".exe" if os.name == "nt" else "")
    run(binary / "bin" / test, "--integration", binary, target)
    if args.offline:
        modules = ["pathtracer"]
        tests = ["offline_path_tests"]
        if args.backend == "dx12":
            modules.append("dxr")
            tests.append("offline_dxr_tests")
        selection.write_text("".join(f"100|{(source/'optional'/module).as_posix()}\n"
                                     for module in modules), encoding="utf-8")
        configure(selection)
        build(target, *tests)
        exe = Path((binary / (target + ".path")).read_text(encoding="utf-8"))
        run(exe, "--check-addons", "krom.addons", *modules)
        for test_target in tests:
            program = binary / "bin" / (test_target + (".exe" if os.name == "nt" else ""))
            result = subprocess.run([program], env=env, cwd=binary, timeout=180)
            if test_target == "offline_dxr_tests" and result.returncode == 77:
                print("SKIP hardware tracing unavailable", flush=True)
            else:
                result.check_returncode()
finally:
    configure(previous)
    build(target)
    run(Path((binary / (target + ".path")).read_text(encoding="utf-8")), "--check-addons", "krom.addons")
    shutil.rmtree(scratch)
