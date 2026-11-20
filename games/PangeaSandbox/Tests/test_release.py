"""Release layout tests, independent of a compiler or installed SDL."""
import hashlib
import json
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from release import WEB_SUFFIXES, executable_path, package_build, verify_archive


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.folder = Path(self.temporary.name)
        self.source = self.folder / "games" / "PangeaSandbox"
        (self.source / "Data/Packages/Workshop").mkdir(parents=True)
        (self.source / "Data/Packages/Workshop/package.json").write_text('{"version":1}', encoding="utf-8")
        self.build = self.folder / "build"
        self.build.mkdir()
        self.output = self.folder / "dist"

    def verify_archive(self, archive):
        verify_archive(archive)
        with zipfile.ZipFile(archive) as bundle:
            checksums_path = next(name for name in bundle.namelist() if name.endswith("/SHA256SUMS.json"))
            prefix = checksums_path.removesuffix("SHA256SUMS.json")
            checksums = json.loads(bundle.read(checksums_path))
            self.assertGreater(len(checksums), 2)
            for name, expected in checksums.items():
                self.assertEqual(hashlib.sha256(bundle.read(prefix + name)).hexdigest(), expected)
            return bundle.namelist()

    def test_native_release_contains_data_and_executable_mode(self):
        (self.build / "PangeaSandbox").write_bytes(b"native")
        archive = package_build(self.source, self.build, self.output, system="Linux", machine="x86_64")
        names = self.verify_archive(archive)
        self.assertIn("PangeaSandbox-linux-x86_64/Data/Packages/Workshop/package.json", names)
        with zipfile.ZipFile(archive) as bundle:
            info = bundle.getinfo("PangeaSandbox-linux-x86_64/PangeaSandbox")
            self.assertTrue((info.external_attr >> 16) & stat.S_IXUSR)
        original = archive.read_bytes()
        package_build(self.source, self.build, self.output, system="Linux", machine="x86_64")
        self.assertEqual(archive.read_bytes(), original)

    def test_windows_multiconfiguration_release_copies_runtime(self):
        (self.build / "Release").mkdir()
        (self.build / "Release/PangeaSandbox.exe").write_bytes(b"native")
        (self.build / "Release/SDL3.dll").write_bytes(b"sdl")
        archive = package_build(self.source, self.build, self.output, system="Windows", machine="AMD64")
        names = self.verify_archive(archive)
        self.assertIn("PangeaSandbox-windows-amd64/SDL3.dll", names)
        self.assertIn("PangeaSandbox-windows-amd64/PangeaSandbox.exe", names)

    def test_shared_sdl_from_cmake_package_is_bundled(self):
        config = self.folder / "sdl/lib/cmake/SDL3"
        config.mkdir(parents=True)
        (config.parent.parent / "libSDL3.so.0").write_bytes(b"SDL3")
        (self.build / "PangeaSandbox").write_bytes(b"native")
        (self.build / "CMakeCache.txt").write_text(f"SDL3_DIR:UNINITIALIZED={config}\n", encoding="utf-8")
        archive = package_build(self.source, self.build, self.output, system="Linux", machine="x86_64")
        self.assertIn("PangeaSandbox-linux-x86_64/libSDL3.so.0", self.verify_archive(archive))

    def test_web_requires_all_six_runtime_outputs(self):
        for suffix in WEB_SUFFIXES:
            (self.build / f"PangeaSandbox.{suffix}").write_text(suffix, encoding="utf-8")
        archive = package_build(self.source, self.build, self.output, wasm=True)
        names = self.verify_archive(archive)
        for suffix in WEB_SUFFIXES:
            self.assertIn(f"PangeaSandbox-web/PangeaSandbox.{suffix}", names)
        (self.build / "PangeaSandbox.data").unlink()
        previous = archive.read_bytes()
        with self.assertRaises(FileNotFoundError):
            package_build(self.source, self.build, self.output, wasm=True)
        self.assertEqual(archive.read_bytes(), previous)
        self.assertTrue((archive.parent / "PangeaSandbox-web/PangeaSandbox.data").exists())

    def test_missing_native_executable_is_an_error(self):
        with self.assertRaises(FileNotFoundError):
            executable_path(self.build, "Release", "Linux")

    def test_output_cannot_recursively_include_itself(self):
        with self.assertRaisesRegex(ValueError, "inside the bundled Data"):
            package_build(self.source, self.build, self.source / "Data/dist")

    def test_verification_rejects_tampered_contents(self):
        archive = self.folder / "tampered.zip"
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr("engine/SHA256SUMS.json", json.dumps({"binary": "incorrect"}))
            bundle.writestr("engine/binary", b"changed")
        with self.assertRaisesRegex(ValueError, "checksum mismatch"):
            verify_archive(archive)

    def test_invalid_arguments_fail_before_configuring(self):
        for arguments in (("--jobs", "0"), ("--emscripten", "--test"), ("--fresh-dependencies",), ("--dependencies", "--fresh-dependencies", "--sdl3-dir", "/unused")):
            completed = subprocess.run([sys.executable, ROOT / "build.py", *arguments], capture_output=True, text=True)
            self.assertEqual(completed.returncode, 2)
            self.assertNotIn("+ cmake", completed.stdout)


if __name__ == "__main__":
    unittest.main()
