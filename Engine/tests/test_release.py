"""Packaging tests with throwaway fixtures, no compiler or network required."""
import json
import shutil
from pathlib import Path
import sys
import tempfile
import unittest
import zipfile
import hashlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import release


class Packages(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(dir=Path.cwd())
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.sdk = self.root / "installed"
        self.out = self.root / "packages"
        (self.root / "CMakeLists.txt").write_text("project(Test VERSION 1.2.3)")
        for name in ["bin/tools/dxc.exe", "bin/KromCore.dll", "cmake/KromConfig.cmake", "LICENSE",
                     "include/EditorAddon.h", "sources/app/editor_scene_runtime.cpp", "Examples/addons/SceneMeter/SceneMeter.cpp", "Examples/addons/EDITOR_PACKAGES.md",
                     "bin/krom_addon_host.exe", "bin/Addons/SceneMeter/SceneMeter.dll", "bin/Addons/SceneMeter/addon.manifest",
                     "bin/Addons/ViewTools/addon.manifest", "bin/Addons/ViewTools/ViewTools.kas",
                     "bin/nyxaith_editor_dx11.exe", "bin/nyxaith_editor_dx12.exe", "bin/nyxaith_editor_vulkan.exe"]:
            p = self.sdk / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(b"fixture")
        shutil.copytree(release.SOURCE / "licenses", self.root / "licenses")
        shutil.copytree(self.root / "licenses", self.sdk / "bin/licenses")
        shutil.copyfile(release.SOURCE / "LICENSE", self.root / "LICENSE")
        shutil.copyfile(self.root / "LICENSE", self.sdk / "LICENSE")
        shutil.copyfile(self.root / "LICENSE", self.sdk / "bin/licenses/KROM-LICENSE.txt")
        for rel in ("imgui/LICENSE.txt", "meshoptimizer/LICENSE.md"):
            target = self.root / "third_party" / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(release.SOURCE / "third_party" / rel, target)
        (self.sdk / "krom-sdk.json").write_text(json.dumps(dict(version="1.2.3", schemaVersion=2,
                    sdkBuildId="b"*64, system="Windows", architecture="x64")))

    def test_stale_localized_guide(self):
        (self.sdk / "Examples/addons/EDITOR_PAKETE.de.md").write_text("stale")
        release.pack(self.root, self.out, "sdk", self.sdk)
        with zipfile.ZipFile(next(self.out.glob("sdk-*.zip"))) as archive:
            self.assertTrue(any(name.endswith("/EDITOR_PACKAGES.md") for name in archive.namelist()))
            self.assertFalse(any(name.endswith(".de.md") for name in archive.namelist()))

    def test_components(self):
        for kind in ("sdk", "editor"):
            release.pack(self.root, self.out, kind, self.sdk)
            path = next(self.out.glob(kind + "-*.zip"))
            with zipfile.ZipFile(path) as archive:
                self.assertEqual(any("/Examples/" in s for s in archive.namelist()), kind == "sdk")
                self.assertEqual(sum("nyxaith_editor_" in s for s in archive.namelist()), 3 if kind == "editor" else 0)
            self.assertEqual(path.with_suffix(".sha256").read_text().split()[0],
                             hashlib.sha256(path.read_bytes()).hexdigest())
            with self.assertRaises(FileExistsError):
                release.pack(self.root, self.out, kind, self.sdk)

    def test_reject(self):
        (self.sdk / "Private").mkdir()
        with self.assertRaises(ValueError):
            release.pack(self.root, self.out, "editor", self.sdk)
        (self.sdk / "Private").rmdir()
        (self.sdk / "bin/nyxaith_editor_dx11.exe").unlink()
        with self.assertRaises(ValueError):
            release.pack(self.root, self.out, "editor", self.sdk)

    def test_notices(self):
        for name in ("DearImGui.txt", "meshoptimizer.txt", "Apache-2.0.txt", "KROM-LICENSE.txt", "NYXAITH-ASSETS.txt"):
            notice = self.sdk / "bin/licenses" / name
            original = notice.read_bytes()
            notice.unlink()
            with self.assertRaisesRegex(ValueError, "Missing or outdated notice"):
                release.pack(self.root, self.out, "editor", self.sdk)
            notice.write_bytes(b"outdated")
            with self.assertRaisesRegex(ValueError, "Missing or outdated notice"):
                release.pack(self.root, self.out, "sdk", self.sdk)
            notice.write_bytes(original)

    def test_root_license(self):
        (self.sdk / "LICENSE").write_text("wrong")
        with self.assertRaisesRegex(ValueError, "Incorrect package license"):
            release.pack(self.root, self.out, "editor", self.sdk)

    def test_extra_scenes(self):
        folder = self.root / "Assets/Scenes"
        folder.mkdir(parents=True)
        for name in ("Game.json", "Game.kscene", "Another level.kscene"):
            (folder / name).touch()
        self.assertEqual(release.extra_scenes(self.root), [folder / "Another level.kscene"])

    def test_frames(self):
        log = self.root / "test.log"
        for frames, valid in (([1, 2], True), ([1], False), ([1, 1], False), ([2, 1], False)):
            log.write_text("".join(f"KROM_SCENE_OK {n}/2 frames=3\n" for n in frames))
            if valid:
                release.check_frames(log, 2)
            else:
                with self.assertRaises(ValueError):
                    release.check_frames(log, 2)
        log.write_text("KROM_SCENE_OK 1/1 frames=0")
        with self.assertRaises(ValueError):
            release.check_frames(log, 1)

    def test_reject_project_and_old_asset_trees(self):
        for name in ("bin/assets/examples", "Examples/projects", "projects"):
            p = self.sdk / name
            p.mkdir(parents=True)
            with self.assertRaisesRegex(ValueError, "Unexpected package entry"):
                release.pack(self.root, self.out, "editor", self.sdk)
            p.rmdir()
            if name == "bin/assets/examples":
                p.parent.rmdir()

    def test_editor_files(self):
        folder = self.sdk / "bin/editor"
        folder.mkdir(parents=True)
        for name in ("arrow.glb", "folder.png", "sky.hdr", "dpad_rot.mat", "editor_scene.json"):
            shutil.copyfile(release.SOURCE / "editor" / name, folder / name)
        release.pack(self.root, self.out, "editor", self.sdk)
        with zipfile.ZipFile(next(self.out.glob("editor-*.zip"))) as archive:
            self.assertTrue(any(name.endswith("bin/editor/arrow.glb") for name in archive.namelist()))
        for name in ("arrow.glb", "unknown.png"):
            (folder / name).write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "Media or unexpected"):
                release.pack(self.root, self.out, "sdk", self.sdk)
            (folder / name).unlink()

    def test_no_media_archives(self):
        with self.assertRaisesRegex(ValueError, "Example archives are disabled"):
            release.pack(self.root, self.out, "examples", None)
        for name in ("scene.json", "data.ktx2", "model.GLB", "sky.hdr", "room.kscene",
                     "image.png", "take.anim", "pack.zip", "renamed.txt"):
            file = self.sdk / "bin" / name
            file.write_bytes(b"glTF\\x00")
            for kind in ("sdk", "editor"):
                with self.assertRaisesRegex(ValueError, "Media or unexpected"):
                    release.pack(self.root, self.out, kind, self.sdk)
            file.unlink()

    @unittest.skipUnless((release.SOURCE.parent / "Examples/assets").is_dir(), "Local media only")
    def test_example_asset_notices(self):
        files = {rel.as_posix(): src for src, rel in release.entries(release.SOURCE, "examples")}
        self.assertEqual(files["NYXAITH-ASSETS.txt"].read_bytes(),
                         (release.SOURCE / "licenses/NYXAITH-ASSETS.txt").read_bytes())
        readme = files["Examples/README.md"].read_text(encoding="utf-8")
        notice = files["NYXAITH-ASSETS.txt"].read_text(encoding="utf-8")
        terms = " ".join(notice.splitlines()[3:])
        self.assertIn("freely use", terms)
        self.assertIn(terms, readme)
        self.assertTrue(any(path.startswith("Examples/assets/") for path in files))

    def test_examples(self):
        if (release.SOURCE.parent / "Examples/projects").is_dir():
            expected = release.projects(release.SOURCE)
            self.assertGreaterEqual(sum(expected.values()), 20)
        p = self.root / "Examples/projects/DemoProject"
        (p / "Assets/Scenes").mkdir(parents=True)
        (p / "Assets/Scenes/One.json").write_text("{}")
        (p / "krom-project.json").write_text(json.dumps(dict(runtimeTarget="DemoProject", sceneOrder=["Other"])))
        with self.assertRaisesRegex(ValueError, "sceneOrder"):
            release.projects(self.root / "Engine")


if __name__ == "__main__":
    unittest.main()
