"""Verify isolated editor captures. Pass folders in DX11, DX12, Vulkan order."""
import argparse
import csv
import json
from pathlib import Path
import re
from itertools import combinations

from compare_rendering import sequence, sequence_pair
from test_gi_events import validate

APIS = ("dx11", "dx12", "vulkan")


def prefix(api):
    return "" if api == "dx12" else api + "-"


def check_stress(log, light=False):
    data = log.read_text(encoding="utf-8", errors="replace")
    matches = re.findall(r"GI_VIEW target=(\d+) grid=(\d+) input=4000 boxes=([1-4]) "
                         r"grouped=[01] overflows=([1-9]\d*) peak=4000 budget=128000 measured=([1-9]\d*)", data)
    if not matches:
        raise ValueError(f"{log}: missing 4,000-box update at full budget")
    if light:
        # The first render submission after the edit must invalidate GI history.
        after = data.split("LIGHT after=7 ", 1)
        if len(after) < 2 or "SEQUENCE index=8 " not in after[1]:
            raise ValueError(f"{log}: missing light event")
        first = after[1].split("SEQUENCE index=8 ", 1)[0]
        if not re.search(rf"GI_VIEW target={matches[-1][0]} .*budget=128000 .*light=2\b", first):
            raise ValueError(f"{log}: delayed or missing relight")
    return dict(max_regions=max(int(x[2]) for x in matches),
                overflows=max(int(x[3]) for x in matches), last_measured_rays=int(matches[-1][4]))


def matched_motion(a, b):
    # Equal simulation phases can still have different pixel coverage, e.g.
    # when TAA starts on a different frame during shader warm-up.
    return sum((a / f"{n}.motion").read_bytes() == (b / f"{n}.motion").read_bytes() for n in range(24))


def quality(folders, indirect):
    paths, report = {}, {}
    for api, root in zip(APIS, folders):
        case = prefix(api) + "gi-all"
        base = prefix(api) + "gi-base"
        summaries = json.loads((root / "quality.json").read_text(encoding="utf-8"))
        for key in (case, base):
            row = summaries[key]
            if (row["indirect"] != indirect or row["reference"] != base or
                    row["metrics"]["valid"] <= 0 or row["metrics"]["clipped"]):
                raise ValueError(f"{root}: invalid motion or comparison for {key}")
        paths[api] = root / case
        report[api] = check_stress(root / (case + "-light") / "editor.log", True)
        report[api]["error_vs_base"] = sequence_pair(root / base, paths[api])["mean_mae"]
        report[api]["same_motion_frames"] = matched_motion(root / base, paths[api])
        for key in (case, base):
            control, light = root / key, root / (key + "-light")
            count = matched_motion(control, light)
            report[api][key + "_matching_light_frames"] = count
            if count != 24 or sequence(control) != sequence(light):
                raise ValueError(f"{root}: motion or sampling changed during the {key} light test")
        if report[api]["same_motion_frames"] != 24:
            raise ValueError(f"{root}: unmatched motion buffers, check TAA alignment")
    for a, b in combinations(APIS, 2):
        report[a + "_" + b] = sequence_pair(paths[a], paths[b])["mean_mae"]
    return report


def performance(folders):
    result = {}
    scene = None
    for api, folder in zip(APIS, folders):
        with (folder / "samples.csv").open(newline="", encoding="utf-8") as stream:
            rows = list(csv.DictReader(stream))
        order = ["base", "regions", "budget", "lights", "views", "all"]
        if len(rows) != len(order)*2:
            raise ValueError(f"{folder}: incomplete run")
        stats = {}
        for i, (row, key) in enumerate(zip(rows, order + order[::-1])):
            scene = scene or row["scene"]
            if (row["case"] != prefix(api) + "gi-" + key or int(row["iteration"]) != 1+i//6 or
                    row["scene"] != scene or row["moving"] != "1000" or row["gtao"] != "on" or
                    row["fixed_poses"] != "False"):
                raise ValueError(f"{folder}: workload mismatch in {row}")
            log = folder / f"{row['case']}-{row['iteration']}.log"
            stress = check_stress(log)
            stats.setdefault(key, []).append(dict(fps=float(row["fps"]), p95=float(row["p95_ms"]), **stress))
        result[api] = stats
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("indirect", "color", "perf", "events", "full"):
        parser.add_argument("--"+key, nargs=3, type=Path, metavar=("DX11", "DX12", "VULKAN"))
    args = parser.parse_args()
    if not any(vars(args).values()):
        parser.error("Choose at least one series")
    report = {}
    for key in ("indirect", "color", "perf", "events", "full"):
        folders = getattr(args, key)
        if not folders:
            continue
        if key in ("color", "indirect"):
            report[key] = quality(folders, key == "indirect")
        elif key == "perf":
            report[key] = performance(folders)
        else:
            report[key] = {api: validate(folder, key == "full") for api, folder in zip(APIS, folders)}
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
