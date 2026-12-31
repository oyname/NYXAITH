"""Compare synchronized Room 2 captures and separate no-readback timing runs."""
import argparse
import csv
import json
from pathlib import Path


def read(folder, name):
    with (folder / name).open() as f:
        rows = list(csv.DictReader(f))
    if len(rows) != 480:
        raise ValueError(f"{folder}: expected 480 frames")
    if any(int(r["frame"]) != i or int(r["render_frame"]) != int(rows[0]["render_frame"])+i
           or not int(r["gi"]) or not int(r["ssr"]) for i,r in enumerate(rows)):
        raise ValueError(f"{folder}: discontinuous frames or disabled effects")
    return rows


def compare(folders, timing):
    import numpy as np
    name = 'timing.csv' if timing else 'frames.csv'
    rows = [read(f, name) for f in folders]
    for run in rows:
        if "sim_frame" not in run[0] or any(int(r["sim_frame"]) != int(run[0]["sim_frame"]) + i
                                            for i, r in enumerate(run)):
            raise ValueError("Expected uninterrupted --fixed-60hz runs")
    if any(rows[0][0][k] != rows[1][0][k] for k in ("sim_frame", "warmup_frames")):
        raise ValueError("Simulation start or warmup differs. Repeat with warm shader caches.")
    for key in ('camera_x','cube_x'):
        if not np.allclose([float(r[key]) for r in rows[0]], [float(r[key]) for r in rows[1]], atol=1e-5, rtol=0):
            raise ValueError(f"Different paths: {key}")
    if not timing:
        frames = [np.memmap(f/'960x540.rgba', mode='r', dtype=np.uint8, shape=(480,540,960,4)) for f in folders]
    report = {}
    for start,phase in zip(range(0,480,120), ('rest','pan','stop','object')):
        if timing:
            report[phase] = []
            for run in rows:
                dt = np.diff([float(r['time_ms']) for r in run[start:start+120]])
                if np.any(dt <= 0):
                    raise ValueError("Check capture clock")
                report[phase].append(dict(fps=1000/float(dt.mean()), median_ms=float(np.median(dt)),
                                          p95_ms=float(np.percentile(dt,95))))
        else:
            changed = total = peak = 0
            first = None
            for i in range(start,start+120):
                d = np.abs(frames[0][i,:,:,:3].astype(np.int16)-frames[1][i,:,:,:3])
                if d.any():
                    if first is None:
                        first = i
                    changed += 1
                    total += int(d.sum())
                    peak = max(peak,int(d.max()))
            report[phase] = dict(changed=changed, first=first, peak=peak, mean_abs=total/(120*540*960*3))
    return report


def sequence(folder):
    import re
    log = (folder / "editor.log").read_text(encoding="utf-8", errors="replace")
    matches = re.findall(r"SEQUENCE index=(\d+) gpu=(\d+) moving=1000 phase=(\d+) pending=0", log)
    if len(matches) != 24 or any(int(i) != n or int(gpu) != int(matches[0][1])+n
                                 for n, (i, gpu, _) in enumerate(matches)):
        raise ValueError(f"{folder}: missing or discontinuous GPU frames")
    if any(f"PERF shaders ready after frame {stage}, pending=0" not in log for stage in (5, 20)):
        raise ValueError(f"{folder}: shader readiness not confirmed")
    for n in range(24):
        for suffix in ("rgba", "motion"):
            if (folder / f"{n}.{suffix}").stat().st_size != 1280*720*4:
                raise ValueError(f"{folder}: wrong buffer size at frame {n}")
    phases = [phase for _, _, phase in matches]
    if "pending=0 jitter=" in log:
        jitter = [int(x) for x in re.findall(r"SEQUENCE [^\n]*pending=0 jitter=(\d+)", log)]
        if len(jitter) != 24 or any(x != (jitter[0]+i) % 8 for i, x in enumerate(jitter)):
            raise ValueError(f"{folder}: missing or discontinuous TAA samples")
        return [f"{phase}/{x}" for phase, x in zip(phases, jitter)]
    return phases


def rgb_distance(a, b, i, j):
    return abs(a[i]-b[j]) + abs(a[i+1]-b[j+1]) + abs(a[i+2]-b[j+2])


def sequence_metrics(folder, step=6):
    """Sample pixel centres on a fixed grid. Residuals are indicators, not ground truth."""
    sequence(folder)
    still = flicker = trails = trail_error = moving = clipped = visible = invalid = 0
    stationary_error = warped_error = 0
    before = previous = old = None
    for frame in range(24):
        color = (folder / f"{frame}.rgba").read_bytes()
        motion = (folder / f"{frame}.motion").read_bytes()
        if previous is not None:
            for y in range(step//2, 720, step):
                for x in range(step//2, 1280, step):
                    i = (y*1280+x)*4
                    if motion[i+3] & 128:
                        moving += 1
                        if motion[i] in (0, 255) or motion[i+1] in (0, 255):
                            clipped += 1
                            continue
                        u, v = x-round((motion[i]-128)/8), y-round((motion[i+1]-128)/8)
                        if not (0 <= u < 1280 and 0 <= v < 720):
                            invalid += 1
                            continue
                        j = (v*1280+u)*4
                        z = motion[i+2] + ((motion[i+3] & 127) << 8)
                        last_z = old[j+2] + ((old[j+3] & 127) << 8)
                        # ~5% mismatch in reversed depth flags disocclusions and edges.
                        if not z or not last_z or abs(z-last_z) > 96:
                            invalid += 1
                            continue
                        visible += 1
                        stationary_error += rgb_distance(color, previous, i, i)
                        warped_error += rgb_distance(color, previous, i, j)
                    elif before is not None and not old[i+3] & 128:
                        if older[i+3] & 128:
                            # Newly revealed background, first versus second exposed frame.
                            trails += 1
                            trail_error += rgb_distance(color, previous, i, i)
                        else:
                            still += 1
                            flicker += sum(abs(color[j] - 2*previous[j] + before[j]) for j in (i, i+1, i+2))
        before, previous, older, old = previous, color, old, motion
    if not moving or not visible:
        raise ValueError(f"{folder}: no usable motion vectors")
    return dict(moving_samples=moving, clipped=clipped, inconsistent_or_outside=invalid, valid=visible,
                unwarped_mae=stationary_error/(3*visible), reprojected_mae=warped_error/(3*visible),
                still_samples=still, static_second_difference=flicker/(3*still) if still else None,
                revealed_samples=trails, reveal_residual=trail_error/(3*trails) if trails else None)


def sustained_response(brightness):
    """First sustained brightening after frame 7, relative to a matched control."""
    import math
    import statistics
    if len(brightness) != 24 or not all(math.isfinite(x) for x in brightness):
        raise ValueError("Expected 24 finite paired RGB means")
    baseline = brightness[:8]
    offset = statistics.mean(baseline)
    noise = max(4 * statistics.stdev(baseline), max(abs(x-offset) for x in baseline))
    # Three consecutive frames reject isolated bright outliers. This is a
    # measurement of a signed mean, separate from the absolute-error criterion.
    values = [x-offset for x in brightness[8:]]
    delay = next((i for i in range(len(values)-2)
                  if min(values[i:i+3]) > noise), None)
    return dict(signed_baseline=offset, signed_threshold=noise, signed_delay_frames=delay,
                signed_first=values[0], signed_last=values[-1])


def sequence_pair(reference, candidate, light=False, step=6):
    if sequence(reference) != sequence(candidate):
        raise ValueError("Rotation phases or TAA samples differ, repeat after shader warm-up")
    import re
    if light and not re.search(r"LIGHT after=7 sources=[1-9]\d* factor=3",
                               (candidate / "editor.log").read_text(errors="replace")):
        raise ValueError("No verified light change")
    # Per-channel 8-bit RGB. Ignore alpha and compare the same pixel grid throughout.
    errors, brightness = [], []
    for frame in range(24):
        a = (reference / f"{frame}.rgba").read_bytes()
        b = (candidate / f"{frame}.rgba").read_bytes()
        sample = range(step//2, 720, step)
        columns = range(step//2, 1280, step)
        errors.append(sum(rgb_distance(a, b, i, i) for y in sample for x in columns
                          for i in ((1280*y+x)*4,)) / (3*len(sample)*len(columns)))
        if light:
            # Signed change distinguishes a brighter image from a large unsigned
            # residual caused by temporal noise. Keep the original delay criterion.
            brightness.append(sum(b[i] - a[i] + b[i+1] - a[i+1] + b[i+2] - a[i+2]
                                  for y in sample for x in columns for i in ((1280*y+x)*4,))
                              / (3*len(sample)*len(columns)))
    result = dict(mean_mae=sum(errors)/len(errors), peak_mae=max(errors), frame_mae=errors)
    if light:
        threshold = max(errors[:8]) + 0.5
        result.update(sustained_response(brightness))
        result.update(threshold=threshold, signed_rgb=brightness,
                      delay_frames=next((i for i, err in enumerate(errors[8:]) if err > threshold), None))
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folders', nargs=2, type=Path, help='Reference and candidate backend folders')
    parser.add_argument('--timing', action='store_true')
    parser.add_argument("--sequence", action="store_true", help="Compare fixed-step level 3 sequences")
    args = parser.parse_args()
    print(json.dumps(sequence_pair(*args.folders) if args.sequence else compare(args.folders,args.timing),indent=2))
