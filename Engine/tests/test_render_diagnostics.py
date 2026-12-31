"""Fast checks of the performance and sequence validators, no GPU required."""
import tempfile
import unittest
from pathlib import Path
import sys
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from renderer_benchmark import pass_summary, copy_project, restore_sample
from verify_gi_runs import check_stress
from compare_rendering import sequence, sequence_metrics, sequence_pair, sustained_response


class Diagnostics(unittest.TestCase):
    def test_stress_response(self):
        with tempfile.TemporaryDirectory() as tmp:
            log = Path(tmp) / "editor.log"
            light = "LIGHT after=7 sources=1 factor=3\n"
            view = ("GI_VIEW target=4 grid=393 input=4000 boxes=2 grouped=1 "
                    "overflows=384 peak=4000 budget=128000 measured=119808 light=2\n")
            frame = "SEQUENCE index=8 gpu=427 moving=1000 phase=11 pending=0\n"
            log.write_text(light+view+frame)
            self.assertEqual(check_stress(log, True)["max_regions"], 2)
            for bad in (view+light+frame, light+frame+view, light+view.replace("light=2", "light=0")+frame,
                        light+view.replace("boxes=2", "boxes=65")+frame, light+view.replace("4000", "64")+frame):
                log.write_text(bad)
                with self.assertRaises(ValueError):
                    check_stress(log, True)

    @patch("renderer_benchmark.pass_summary", return_value=[{}])
    @patch("renderer_benchmark.sample", return_value={})
    def test_restore_capture(self, sample, _):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            previous = root / "old"
            previous.mkdir()
            files = [root / ("gi-base-1."+ext) for ext in ("log", "rgba", "tsv")]
            saved = [previous / p.name for p in files]
            label = "DX12 | GI base 1/2"

            def restore(text):
                return restore_sample(previous, "gi-base", text, files, ())

            self.assertFalse(restore(label))
            saved[0].write_text("PERF window="+label+"\n")
            with saved[1].open("wb") as stream:
                stream.truncate(1280*720*4)
            saved[2].write_text("timestamps")
            self.assertFalse(restore(label))
            saved[0].write_text("PERF window="+label+"\nPASS: editor loop completed without crash\n")
            self.assertFalse(restore("other label"))
            sample.side_effect = ValueError()
            self.assertFalse(restore(label))
            sample.side_effect = None
            self.assertTrue(restore(label))
            self.assertEqual(saved[0].read_text(), files[0].read_text())

    def test_project_isolation(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source, cache = root/"source", root/"cache-bin"
            (source/"shader-bin").mkdir(parents=True)
            (source/"shader-bin"/"old.bin").write_bytes(b"old")
            (source/"scene.json").write_text("original")
            compiled = copy_project(source, root/"first", cache)
            (root/"first"/"scene.json").write_text("changed")
            (compiled/"old.bin").write_bytes(b"new")
            compiled.rename(cache)
            second = copy_project(source, root/"second", cache)
            self.assertEqual((root/"second"/"scene.json").read_text(), "original")
            self.assertEqual((second/"old.bin").read_bytes(), b"new")
            self.assertEqual((source/"shader-bin"/"old.bin").read_bytes(), b"old")

    def test_sustained_response(self):
        def delay(series):
            return sustained_response(series)["signed_delay_frames"]
        self.assertEqual(delay([0.0]*8 + [.01]*16), 0)
        self.assertEqual(delay([1.0]*8 + [2.0, 1.0, 1.0] + [1.01]*13), 3)
        self.assertIsNone(delay([-.1, .1]*4 + [.09]*16))
        self.assertIsNone(delay([0.0]*22 + [1.0, 1.0]))
        self.assertIsNone(delay([1.0]*8 + [.9]*16))
        with self.assertRaises(ValueError):
            delay([0.0]*23)
        with self.assertRaises(ValueError):
            delay([0.0]*23 + [float("nan")])

    def test_timestamps(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "samples.tsv"
            def read(rows):
                path.write_text("gpu_frame\tpass\tms\n" +
                                "".join(f"{frame}\tMainOpaquePass\t{ms}\n" for frame, ms in rows))
                return list(pass_summary(path))[0]
            result = read([(11, 3), (13, 1)])
            self.assertEqual((result["median_ms"], result["p95_ms"], result["gaps"]), (2, 3, 1))
            for bad in ([], [(1, 0), (1, 1)], [(1, -1)], [(0, "nan")], [(2, 1), (1, 2)]):
                with self.assertRaises(ValueError):
                    read(bad)

    def test_frames(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for i in range(24):
                for ext in ("rgba", "motion"):
                    with (folder / f"{i}.{ext}").open("xb") as f:
                        f.truncate(1280*720*4)
            log = folder / "editor.log"
            data = "".join(f"PERF shaders ready after frame {frame}, pending=0\n" for frame in (5, 20))
            data += "".join(f"SEQUENCE index={i} gpu={i+100} moving=1000 phase={i} pending=0\n"
                            for i in range(24))
            log.write_text(data)
            self.assertEqual(len(sequence(folder)), 24)
            aligned = "".join(f"SEQUENCE index={i} gpu={i+100} moving=1000 phase={i} pending=0 jitter={i%8}\n"
                              for i in range(24))
            aligned = data[:data.index("SEQUENCE")] + aligned
            log.write_text(aligned)
            self.assertEqual(sequence(folder)[9], "9/1")
            log.write_text(aligned.replace("jitter=1", "jitter=4", 1))
            with self.assertRaises(ValueError):
                sequence(folder)
            for token in ("moving=1000", "gpu=114", "pending=0", "frame 20"):
                log.write_text(data.replace(token, "bad", 1))
                with self.assertRaises(ValueError):
                    sequence(folder)
            log.write_text(data)
            with self.assertRaises(ValueError):
                sequence_metrics(folder, step=600)
            with self.assertRaises(ValueError):
                sequence_pair(folder, folder, light=True, step=600)
            (folder / "12.motion").write_bytes(b"")
            with self.assertRaises(ValueError):
                sequence(folder)

    @patch("compare_rendering.sequence", return_value=["same"])
    def test_signed_step(self, _):
        with tempfile.TemporaryDirectory() as tmp:
            a = Path(tmp) / "base"
            b = Path(tmp) / "step"
            a.mkdir()
            b.mkdir()
            (b / "editor.log").write_text("LIGHT after=7 sources=1 factor=3")
            # With step 1000 only the centre (500,500) is sampled.
            for frame in range(24):
                for folder, value in ((a, 30), (b, 30 if frame < 8 else 36)):
                    with (folder / f"{frame}.rgba").open("xb") as f:
                        f.seek((500*1280+500)*4)
                        f.write(bytes([value]*3+[0]))
            stats = sequence_pair(a, b, True, step=1000)
            self.assertEqual(stats["signed_rgb"], [0]*8 + [6]*16)
            self.assertEqual(stats["delay_frames"], 0)
            self.assertIsNone(sequence_pair(b, b, True, step=1000)["delay_frames"])

    @patch("compare_rendering.sequence", side_effect=[["1"], ["2"]])
    def test_phase(self, _):
        with self.assertRaises(ValueError):
            sequence_pair(Path("first"), Path("second"))


if __name__ == "__main__":
    unittest.main()
