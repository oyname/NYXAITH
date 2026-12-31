"""Run level 3 in the real editor loop, comparing DX12 variants and backends."""
import argparse
import csv
import math
import statistics
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

GI = {"gi-base": 0, "gi-regions": 1, "gi-budget": 2, "gi-lights": 4, "gi-views": 8, "gi-all": 15}
CASES = {
    "control": ("dx12", ["NO_BINDLESS", "NO_TABLE_CACHE"]),
    "tables": ("dx12", ["NO_BINDLESS"]),
    "indexed": ("dx12", ["NO_TABLE_CACHE"]),
    "bindings": ("dx12", []),
    "prepass": ("dx12", []),
    "cascades": ("dx12", []),
    "dx12": ("dx12", []),
    "vulkan": ("vulkan", []),
    "dx11": ("dx11", []),
}

LABELS = {
    "control": "Kontrolle",
    "tables": "Tabellen-Cache",
    "indexed": "Bindless",
    "bindings": "Cache + Bindless",
    "prepass": "TAA im Tiefenpass",
    "cascades": "Voller BVH-Stack",
    "dx12": "Optimiert",
    "vulkan": "Standard",
    "dx11": "Standard",
}


DEFAULT_CASES = list(CASES)
for key, mask in list(GI.items()):
    CASES[key] = ("dx12", [])
    LABELS[key] = "GI " + key[3:]
    for backend in ("dx11", "vulkan"):
        variant = backend + "-" + key
        GI[variant] = mask
        CASES[variant] = (backend, [])
        LABELS[variant] = LABELS[key]


def pass_summary(path):
    """Report only completed timestamp frames. Missing frames are never zeroes."""
    times = {}
    frames = set()
    previous = -1
    with path.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream, delimiter="\t"):
            frame = int(row["gpu_frame"])
            value = float(row["ms"])
            name = row["pass"]
            if frame < previous or not name or not math.isfinite(value) or value < 0:
                raise ValueError(f"{path}: invalid timestamp sample")
            previous = frame
            frames.add(frame)
            samples = times.setdefault(name, {})
            if frame in samples:
                raise ValueError(f"{path}: duplicate {name} in frame {frame}")
            samples[frame] = value
    if not frames or "MainOpaquePass" not in times:
        raise ValueError(f"{path}: no completed opaque pass")
    for name, samples in times.items():
        ordered = sorted(samples.values())
        yield dict(pass_name=name, samples=len(ordered), first_id=min(samples), last_id=max(samples),
                   gaps=max(samples)-min(samples)+1-len(samples), part="." in name,
                   median_ms=statistics.median(ordered), p95_ms=ordered[math.ceil(.95*len(ordered))-1])


def sample(log, case):
    text = log.read_text(encoding="utf-8", errors="replace")

    def get(pattern, cast=float):
        match = re.search(pattern, text)
        if not match:
            raise ValueError(f"{log}: missing {pattern}")
        return cast(match[1])

    if ("PERF rotation key=2 frame=396 moving=1000" not in text or
            "PERF rotation key=2 frame=1600 moving=1000" not in text or
            "PERF shaders ready after frame 5, pending=0" not in text or
            "PERF shaders ready after frame 20, pending=0" not in text or
            "PERF capture=1280x720" not in text or "PERF targets game=1280x720 scene=0x0" not in text or
            not re.search(r"PERF samples=1200 .* pending=0", text) or
            re.search(r"^FAIL|D3D12 error|DX12 [^\n]* failed", text, re.M)):
        raise ValueError(f"Invalid editor run, inspect {log}")
    text = "\n".join(line for line in text.splitlines() if line.startswith("PERF "))
    # A cached depth-only pipeline must not hide a pending motion shader.
    prepass = "TaaPass.ResolvePrepass=" in text
    if prepass != ((case in GI and CASES[case][0] != "dx11") or case in ("prepass", "cascades", "dx12", "vulkan")) or (not prepass and "TaaPass.SeparateMotion=" not in text):
        raise ValueError(f"Unexpected motion-vector path in {log}")
    scene = get(r"PERF scene (.*) uploaded=", str)
    if get(r"entities=(\d+)", int) < 2000 or get(r"visible=(\d+)", int) < 2000:
        raise ValueError(f"StressSpawner workload missing in {log}")
    return dict(fps=get(r"\(([\d.]+) FPS\)"), frame_ms=get(r"PERF frame=([\d.]+)"),
                median_ms=get(r"median=([\d.]+)"), p95_ms=get(r"p95=([\d.]+)"),
                p99_ms=get(r"p99=([\d.]+)"), gpu_ms=max(0., get(r" gpu=([-\d.]+)")) or None,
                record_ms=get(r" record=([\d.]+)"), updates=get(r"descriptorUpdates/frame=([\d.]+)"),
                binds=get(r"descriptorBinds/frame=([\d.]+)"), passes=get(r" passes=(\d+)", int),
                scene=scene, prepass_motion=prepass, gtao=get(r" gtao=(\w+)", str))


def restore_sample(previous, case, label, files, inputs):
    """Reuse only finished windowed runs. Recompute summaries from the raw captures."""
    if previous is None:
        return False
    saved = [previous / p.name for p in files]
    if not all(p.is_file() for p in saved):
        return False
    log, pixels, timestamps = saved
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines()
    if ("PERF window=" + label not in lines or "PASS: editor loop completed without crash" not in lines
            or pixels.stat().st_size != 1280 * 720 * 4
            or any(p.stat().st_mtime_ns > log.stat().st_mtime_ns for p in inputs)):
        return False
    try:
        sample(log, case)
        list(pass_summary(timestamps))
    except (ValueError, KeyError, TypeError):
        return False
    for src, dst in zip(saved, files):
        shutil.copy2(src, dst)
    return True


def copy_project(source, project, shader_bin):
    shutil.copytree(source, project, ignore=shutil.ignore_patterns(".*", "Build", "Cache", "shader-bin"))
    compiled = project / "shader-bin"
    if shader_bin.exists():
        shader_bin.rename(compiled)
    elif (source / "shader-bin").is_dir():
        shutil.copytree(source / "shader-bin", compiled, ignore=shutil.ignore_patterns(".*"))
    return compiled


def capture_sequences(folder, source, module, out, exes, shader_bin, indirect=False):
    import json
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests"))
    from compare_rendering import sequence_metrics, sequence_pair
    report = {}
    reference = None
    for case, exe in exes.items():
        normal = out / case
        light = out / (case + "-light")
        for destination in (normal, light):
            destination.mkdir()
            env = {k: v for k, v in os.environ.items()
                   if not k.startswith(("KROM_PERF_", "KROM_DX12_", "KROM_VALIDATION",
                                        "KROM_TAA_", "KROM_RC_", "KROM_SC_", "KROM_OPT_"))}
            env.update(KROM_PERF_EXTENDED="1", KROM_PERF_SCENE="level 3", KROM_PERF_PLAY="1",
                       KROM_PERF_ROTATE="1", KROM_PERF_FIXED_60HZ="1", KROM_PERF_GAME_HEIGHT="720",
                       KROM_PERF_SOURCE_PROJECT=str(source), KROM_PERF_SCRIPT_MODULE=str(module),
                       KROM_PERF_GPU_PASSES="1", KROM_PERF_SEQUENCE=str(destination))
            env["KROM_GI_COMPARE"] = str(GI.get(case, 15))
            env["KROM_GI_REPORT"] = "1"
            env["KROM_VISIBLE_TEST_CACHE"] = "1"
            if indirect:
                env["KROM_PERF_INDIRECT"] = "1"
            if destination == light:
                env["KROM_PERF_LIGHT_STEP"] = "1"
            with tempfile.TemporaryDirectory(dir=out) as tmp, (destination / "editor.log").open("xb") as log:
                project = Path(tmp) / source.name
                compiled = copy_project(source, project, shader_bin)
                env["APPDATA"] = env["LOCALAPPDATA"] = tmp
                subprocess.run([exe, "--perf", project / "krom-project.json"], cwd=folder, env=env,
                               stdout=log, stderr=subprocess.STDOUT, timeout=600, check=True)
                if compiled.is_dir():
                    compiled.rename(shader_bin)
            if indirect:
                data = (destination / "editor.log").read_text(errors="replace")
                if re.findall(r"GI_INDIRECT index=(\d+) resolved=[1-9]\d*", data) != list(map(str, range(24))):
                    raise ValueError(f"No complete indirect lighting capture in {destination}")
        reference = reference or normal
        report[case] = dict(indirect=indirect, metrics=sequence_metrics(normal), light=sequence_pair(normal, light, True),
                            reference=reference.name, comparison=sequence_pair(reference, normal))
        (out / "quality.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
        delay = report[case]['light']['delay_frames']
        response = f"{delay} frames" if delay is not None else "below threshold"
        signed = report[case]["light"]["signed_delay_frames"]
        sustained = f"{signed} frames" if signed is not None else "below threshold"
        print(f"{case}: {report[case]['metrics']['valid']} motion samples, "
              f"light response {response}, sustained brightening {sustained}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True, help="directory with the editor loading tests")
    parser.add_argument("--out", type=Path, required=True, help="new directory for CSV, logs and RGBA")
    parser.add_argument("--windowed", action="store_true")
    parser.add_argument("--resume-from", type=Path,
                        help="Reuse complete windowed captures from an interrupted run with the same project and build")
    parser.add_argument("--fixed-poses", action="store_true", help="use 60 Hz simulation for image comparison")
    parser.add_argument("--cases", nargs="+", choices=CASES, default=DEFAULT_CASES)
    parser.add_argument("--sequences", action="store_true", help="Fixed-step motion and light comparison, no FPS")
    parser.add_argument("--indirect", action="store_true", help="Capture shaded indirect diffuse lighting in --sequences")
    args = parser.parse_args()
    if args.resume_from and (not args.resume_from.is_dir() or not args.windowed or args.fixed_poses or args.sequences):
        parser.error("--resume-from requires a previous directory and a real-time --windowed run")
    if args.indirect and not args.sequences:
        parser.error("--indirect needs --sequences")
    if args.sequences:
        if args.windowed or args.fixed_poses:
            parser.error("--sequences is a separate fixed-step diagnostic")
        if args.cases == DEFAULT_CASES:
            args.cases = ["dx12", "vulkan", "dx11"]
        if not set(args.cases) <= {"dx12", "vulkan", "dx11", *GI}:
            parser.error("Choose backend names or GI comparisons for sequences")
    source = Path(__file__).resolve().parents[2] / "Examples/projects" / "DemoProject"
    folder = args.bin.resolve()
    module = folder / "krom_scripts_DemoProject.dll"
    out = args.out.resolve()
    if source in out.parents or len(set(args.cases)) != len(args.cases):
        parser.error("Use a separate output directory and unique cases")
    exes = {}
    for case in args.cases:
        api = CASES[case][0]
        suffix = "" if api == "vulkan" else "_" + api
        exe = folder / ("krom_editor_loading_tests" + suffix + ".exe")
        if not exe.is_file() or not module.is_file():
            parser.error(f"Build {exe.name} and {module.name} first")
        exes[case] = exe
    out.mkdir(parents=True, exist_ok=False)
    if args.sequences:
        with tempfile.TemporaryDirectory(dir=out) as scratch:
            return capture_sequences(folder, source, module, out, exes, Path(scratch) / "shader-bin", args.indirect)
    reference = None
    with ((out / "samples.csv").open("x", newline="", encoding="utf-8") as results,
          (out / "passes.csv").open("x", newline="", encoding="utf-8") as passes,
          tempfile.TemporaryDirectory(dir=out) as scratch):
        # Keep compiled shaders across repetitions only. The editor can write
        # scenes and preferences on exit, so always restore a fresh project.
        shader_bin = Path(scratch) / "shader-bin"
        pass_writer = None
        for iteration, order in enumerate((args.cases, reversed(args.cases)), 1):
            for case in order:
                name = f"{case}-{iteration}"
                log = out / (name + ".log")
                pixels = out / (name + ".rgba")
                pass_file = out / (name + ".tsv")
                env = {k: v for k, v in os.environ.items()
                       if not k.startswith(("KROM_PERF_", "KROM_DX12_", "KROM_VALIDATION", "KROM_TAA_", "KROM_RC_", "KROM_SC_", "KROM_OPT_"))}
                env.update(KROM_PERF_EXTENDED="1", KROM_PERF_SCENE="level 3", KROM_PERF_PLAY="1",
                           KROM_PERF_ROTATE="1",
                           KROM_PERF_GAME_HEIGHT="720", KROM_PERF_GPU_PASSES="1", KROM_PERF_OVERLAY="1",
                           KROM_PERF_SOURCE_PROJECT=str(source), KROM_PERF_SCRIPT_MODULE=str(module),
                           KROM_PERF_CAPTURE=str(pixels), KROM_PERF_PASS_FILE=str(pass_file))
                env["KROM_GI_COMPARE"] = str(GI.get(case, 15))
                env["KROM_GI_REPORT"] = "1"
                env["KROM_VISIBLE_TEST_CACHE"] = "1"
                if args.fixed_poses:
                    env["KROM_PERF_FIXED_60HZ"] = "1"
                if args.windowed:
                    env["KROM_PERF_WINDOWED"] = "1"
                    api = CASES[case][0].upper()
                    env["KROM_PERF_LABEL"] = f"{api} | {LABELS[case]} {iteration}/2"
                if case in ("control", "tables", "indexed", "bindings", "prepass", "cascades"):
                    env["KROM_SC_FULL_STACK"] = "1"
                if case in ("control", "tables", "indexed", "bindings", "prepass"):
                    env["KROM_OPT_RC_BATCH"] = "0"
                if case in ("control", "tables", "indexed", "bindings"):
                    env["KROM_TAA_PREPASS"] = "0"
                for flag in CASES[case][1]:
                    env["KROM_DX12_" + flag] = "1"
                inputs = (exes[case], module, source / "Assets/Scenes/level 3.json")
                if restore_sample(args.resume_from, case, env.get("KROM_PERF_LABEL"),
                                  (log, pixels, pass_file), inputs):
                    print(f"{name}: verified capture from {args.resume_from}", flush=True)
                else:
                    with tempfile.TemporaryDirectory(dir=out) as tmp, log.open("xb") as stream:
                        project = Path(tmp) / source.name
                        compiled = copy_project(source, project, shader_bin)
                        env["APPDATA"] = env["LOCALAPPDATA"] = tmp
                        subprocess.run([exes[case], "--perf", project / "krom-project.json"],
                                       cwd=folder, env=env, stdout=stream, stderr=subprocess.STDOUT,
                                       timeout=900, check=True)
                        if compiled.is_dir():
                            compiled.rename(shader_bin)
                row = dict(case=case, iteration=iteration, fixed_poses=args.fixed_poses, moving=1000, **sample(log, case))
                work = row["scene"], row["passes"], row["gtao"]
                if reference is None:
                    reference = work
                    writer = csv.DictWriter(results, fieldnames=row)
                    writer.writeheader()
                if work != reference or pixels.stat().st_size != 1280 * 720 * 4:
                    raise ValueError(f"Workload or image mismatch in {log}")
                for summary in pass_summary(pass_file):
                    record = dict(case=case, iteration=iteration, **summary)
                    if pass_writer is None:
                        pass_writer = csv.DictWriter(passes, fieldnames=record)
                        pass_writer.writeheader()
                    pass_writer.writerow(record)
                passes.flush()
                writer.writerow(row)
                results.flush()
                print(f"{name}: {row['fps']} FPS, p95 {row['p95_ms']} ms", flush=True)


if __name__ == "__main__":
    main()
