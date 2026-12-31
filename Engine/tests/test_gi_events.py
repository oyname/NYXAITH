"""Capture GI changes in an isolated WebGallery copy. No FPS measurement."""
import argparse
import csv
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def validate(folder, full_budget=False):
    with (folder / "events.csv").open(newline="") as stream:
        rows = [{key: int(value) for key, value in row.items()} for row in csv.DictReader(stream)]
    if len(rows) != 44 or any(row["frame"] != i or row["render"] != rows[0]["render"] + i
                              or not row["resolved"] for i, row in enumerate(rows)):
        raise ValueError(f"{folder}: incomplete GI capture")
    for n in range(44):
        if (folder / f"{n}.rgba").stat().st_size != 960*540*4:
            raise ValueError(f"Bad readback at frame {n}")
    if any(rows[n]["budget"] != 128000 for n in (4, 10, 16, 22, 28, 34, 38)):
        raise ValueError(f"{folder}: missing full update after a change")
    if full_budget:
        if any(row["reduced"] or row["budget"] not in (0, 128000) for row in rows):
            raise ValueError(f"{folder}: unexpected reduction in control run")
    elif not any(0 < row["budget"] < 128000 and row["reduced"] for row in rows[:4]):
        raise ValueError(f"{folder}: no adaptive dispatch in the stable view")
    for n in (4, 10, 16):
        if rows[n]["boxes"] < 2 or not rows[n]["regions"] or not rows[n]["budget"]:
            raise ValueError(f"Missing old/new caster bounds at frame {n}")
    for n, field in ((22, "emissions"), (28, "emissions"), (34, "cuts"), (38, "cuts")):
        if rows[n][field] != rows[n-1][field]+1 or not rows[n]["forced"] or not rows[n]["budget"]:
            raise ValueError(f"{field} did not trigger a full update at frame {n}")
    if any(row["forced"] for n, row in enumerate(rows) if n not in (22, 28, 34, 38)):
        raise ValueError("Unexpected history reset")

    def delta(i, j):
        a = (folder / f"{i}.rgba").read_bytes()
        b = (folder / f"{j}.rgba").read_bytes()
        return sum(abs(x-y) for c in range(3) for x, y in zip(a[c::4], b[c::4])) / (960*540*3)

    result = dict(rest=delta(1, 2), caster_leaves=delta(3, 4), caster_outside=delta(9, 10),
                  caster_returns=delta(15, 16), emission_on=delta(21, 22), emission_off=delta(27, 28),
                  cut=delta(33, 34), return_cut=delta(37, 38), recovered=delta(3, 43),
                  reduced=rows[0]["reduced"])
    if min(result[k] for k in ("caster_leaves", "caster_returns", "emission_on", "emission_off",
                               "cut", "return_cut")) <= result["rest"]:
        raise ValueError(f"Insufficient response to visible changes: {result}")
    if result["recovered"] >= result["return_cut"]:
        raise ValueError("Camera return did not recover")
    return result


def run(binary, out, api, full_budget=False):
    folder = out / api
    folder.mkdir(parents=True)
    source = Path(__file__).resolve().parents[2] / "Examples/projects/WebGallery"
    exe = binary / ("krom_editor_loading_tests" + ("" if api == "vulkan" else "_"+api) + ".exe")
    with tempfile.TemporaryDirectory(dir=folder) as temp:
        project = Path(temp) / "WebGallery"
        shutil.copytree(source, project, ignore=shutil.ignore_patterns(".*", "shader-bin", "Build", "Cache"))
        env = dict(os.environ, KROM_VISIBLE_TEST_CACHE="1", KROM_GI_COMPARE="13" if full_budget else "15", KROM_GI_REPORT="1",
                   APPDATA=temp, LOCALAPPDATA=temp, TEMP=temp, TMP=temp, XDG_CONFIG_HOME=temp)
        with (folder / "editor.log").open("xb") as log:
            subprocess.run([exe, "--gallery", project / "krom-project.json", folder, "--fixed-60hz",
                            "--gi-events"], cwd=binary, stdout=log, stderr=subprocess.STDOUT,
                           env=env, check=True, timeout=600)
    result = validate(folder, full_budget)
    (folder / "result.json").write_text(json.dumps(result, indent=2))
    print("PASS", api, result, flush=True)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--bin", type=Path, required=True)
    cli.add_argument("--out", type=Path, required=True)
    cli.add_argument("--apis", nargs="+", choices=("dx11", "dx12", "vulkan"), default=["dx12", "vulkan", "dx11"])
    cli.add_argument("--full-budget", action="store_true", help="Disable dispatch reduction for comparison")
    args = cli.parse_args()
    for api in args.apis:
        run(args.bin.resolve(), args.out.resolve(), api, args.full_budget)
