"""Build the example from an installed SDK, outside the engine source tree."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile


def run(*args, cwd):
    print("+", *args, flush=True)
    subprocess.run(args, cwd=cwd, check=True, timeout=180)


def developer(sdk, out):
    if out.exists() or sdk in out.parents:
        raise ValueError("Choose a fresh workspace outside the SDK")
    out.mkdir(parents=True)
    # Copy just the public contract and example into a stand-alone work area.
    contract = out / "kit/include"
    contract.mkdir(parents=True)
    shutil.copyfile(sdk / "include/EditorAddon.h", contract / "EditorAddon.h")
    shutil.copyfile(sdk / "Examples/addons/EDITOR_PACKAGES.md", out / "README.md")
    template = sdk / "Examples/addons/SceneMeter"
    for release, ver in (("V1", "1.0.0"), ("V2", "1.1.0")):
        src = out / release / "src"
        src.mkdir(parents=True)
        cmake = (template / "CMakeLists.txt").read_text(encoding="utf-8")
        (src / "CMakeLists.txt").write_text(cmake.replace("SceneMeter", "SelectionReport"), encoding="utf-8")
        declaration = (template / "SceneMeter.cpp").read_text(encoding="utf-8")
        entry = declaration[declaration.index('extern "C"'):]
        entry = entry.replace("scene_meter", "selection_report").replace("1.0.0", ver)
        code = '''#include <EditorAddon.h>
#include <cstdio>

static int measure(const EditorInputV1* data, char* out, uint32_t size) {
    if (!data || data->api != 1 || data->size < sizeof(EditorInputV1) || data->selected > data->objects)
        return 1;
    unsigned remaining = data->objects - data->selected;
    int n = std::snprintf(out, size, "message %s | Noch %u Objekte frei", data->setting, remaining);
    return n < 0 || uint32_t(n) >= size;
}
'''
        if release == "V2":
            code = code.replace('frei", data->setting, remaining', 'frei | Auswahl %u von %u", data->setting, remaining, data->selected, data->objects')
        (src / "SelectionReport.cpp").write_text(code + entry, encoding="utf-8")
        (src / "addon.manifest").write_text(
            f"selection_report|Auswahlhilfe|{ver}|Zählt die noch nicht ausgewählten Objekte.|Native|1|Windows,Linux,Darwin|-|SelectionReport\n",
            encoding="utf-8")
        work = src.parent
        run("cmake", "-S", "src", "-B", "build", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
            "-DEDITOR_SDK:PATH=" + (out / "kit").as_posix(), cwd=work)
        run("cmake", "--build", "build", "--parallel", "4", cwd=work)
        run("cmake", "--install", "build", "--prefix", work / "package", cwd=work)
        pkg = work / "package/SelectionReport"
        library = "SelectionReport" + (".dll" if os.name == "nt" else ".dylib" if sys.platform == "darwin" else ".so")
        host = sdk / "bin" / ("krom_addon_host.exe" if os.name == "nt" else "krom_addon_host")
        result = subprocess.check_output([host, pkg / library, "selection_report", ver, "12", "5", "Kontrolle"],
                                         cwd=work, text=True, timeout=10)
        expected = "message Kontrolle | Noch 7 Objekte frei" + (" | Auswahl 5 von 12" if release == "V2" else "")
        if result != expected:
            raise RuntimeError(result)
        print(f"PASS SDK {ver} {result}", flush=True)
        zip_path = out / ("SelectionReport-" + ver + ".zip")
        with zipfile.ZipFile(zip_path, "x", zipfile.ZIP_DEFLATED) as z:
            for name in (library, "addon.manifest"):
                z.write(pkg / name, "SelectionReport/" + name)
        with zipfile.ZipFile(zip_path) as z:
            if z.testzip():
                raise RuntimeError("Bad archive")
            z.extractall(out / ("Test" + release))
    bad = out / "Bad"
    shutil.copytree(out / "TestV2/SelectionReport", bad)
    f = bad / "addon.manifest"
    f.write_text(f.read_text(encoding="utf-8").replace("|Native|1|", "|Native|9|"), encoding="utf-8")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--sdk", type=Path, required=True)
    cli.add_argument("--out", type=Path, required=True)
    args = cli.parse_args()
    developer(args.sdk.resolve(), args.out.resolve())
