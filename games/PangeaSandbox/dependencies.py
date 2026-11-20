"""Pinned SDL bootstrap for a clean checkout, without modifying other games."""
import hashlib
import shutil
import tarfile
import tempfile
import urllib.request
from pathlib import Path

SDL_VERSION = "3.2.8"
SDL_SHA256 = "13388fabb361de768ecdf2b65e52bb27d1054cae6ccb6942ba926e378e00db03"


def sdl_source(ports, build, prefer_local=True):
    existing = ports / f"games/Nanosaur-android/extern/SDL3-{SDL_VERSION}"
    if prefer_local and (existing / "CMakeLists.txt").is_file():
        return existing
    dependencies = build / "dependencies"
    destination = dependencies / f"SDL3-{SDL_VERSION}"
    if (destination / "CMakeLists.txt").is_file():
        return destination
    dependencies.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="sdl-source-", dir=dependencies) as temporary:
        archive = Path(temporary) / "sdl.tar.gz"
        digest = hashlib.sha256()
        with urllib.request.urlopen(f"https://libsdl.org/release/SDL3-{SDL_VERSION}.tar.gz", timeout=120) as response:
            with archive.open("wb") as output:
                total = 0
                while chunk := response.read(1024 * 1024):
                    total += len(chunk)
                    if total > 64 * 1024 * 1024:
                        raise ValueError("SDL3 source archive exceeds the download limit")
                    digest.update(chunk)
                    output.write(chunk)
        if digest.hexdigest() != SDL_SHA256:
            raise ValueError("SDL3 source archive checksum did not match the pinned release")
        with tarfile.open(archive) as contents:
            contents.extractall(temporary, filter="data")
        source = Path(temporary) / f"SDL3-{SDL_VERSION}"
        if not (source / "CMakeLists.txt").is_file():
            raise ValueError("SDL3 archive does not contain the expected source directory")
        shutil.move(str(source), destination)
    return destination
