import hashlib
import io
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import dependencies


class DependencyTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def archive(self, name="SDL3-3.2.8/CMakeLists.txt"):
        buffer = io.BytesIO()
        with tarfile.open(fileobj=buffer, mode="w:gz") as archive:
            member = tarfile.TarInfo(name)
            contents = b"project(SDL3)\n"
            member.size = len(contents)
            archive.addfile(member, io.BytesIO(contents))
        return buffer.getvalue()

    def test_download_verifies_archive_and_reuses_extraction(self):
        data = self.archive()
        with patch.object(dependencies, "SDL_SHA256", hashlib.sha256(data).hexdigest()):
            with patch("dependencies.urllib.request.urlopen", return_value=io.BytesIO(data)) as download:
                source = dependencies.sdl_source(self.root / "ports", self.root / "build")
                self.assertTrue((source / "CMakeLists.txt").is_file())
                self.assertEqual(dependencies.sdl_source(self.root / "ports", self.root / "build"), source)
                self.assertEqual(download.call_count, 1)

    def test_bad_checksum_does_not_publish_source(self):
        with patch("dependencies.urllib.request.urlopen", return_value=io.BytesIO(self.archive())):
            with self.assertRaisesRegex(ValueError, "checksum"):
                dependencies.sdl_source(self.root / "ports", self.root / "build")
        self.assertFalse((self.root / "build/dependencies/SDL3-3.2.8").exists())
        self.assertEqual(list((self.root / "build/dependencies").iterdir()), [])

    def test_archive_cannot_escape_staging_directory(self):
        data = self.archive("../../escape")
        with patch.object(dependencies, "SDL_SHA256", hashlib.sha256(data).hexdigest()):
            with patch("dependencies.urllib.request.urlopen", return_value=io.BytesIO(data)):
                with self.assertRaises(tarfile.OutsideDestinationError):
                    dependencies.sdl_source(self.root / "ports", self.root / "build")
        self.assertFalse((self.root / "build/escape").exists())


if __name__ == "__main__":
    unittest.main()
