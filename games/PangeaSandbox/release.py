"""Assemble standalone engine distributions without copying proprietary art."""
import hashlib
import argparse
import json
import platform
import shutil
import stat
import tempfile
import zipfile
from pathlib import Path

WEB_SUFFIXES = ("html", "js", "wasm", "data", "host.js", "ui.css")


def executable_path(build, configuration, system):
    name = "PangeaSandbox.exe" if system == "Windows" else "PangeaSandbox"
    for candidate in (build / configuration / name, build / name):
        if candidate.is_file():
            return candidate
    raise FileNotFoundError(f"Build output {name} was not found in {build}")


def copy_licenses(root, destination):
    destination.mkdir()
    licenses = {
        "Nanosaur2.md": root.parent / "Nanosaur2-Android/LICENSE.md",
        "Pomme.md": root.parent / "Nanosaur2-Android/extern/Pomme/LICENSE.md",
        "SDL3.txt": root / "packaging/SDL3-LICENSE.txt",
        "ThirdParty.txt": root / "packaging/ThirdParty.txt",
    }
    for name, source in licenses.items():
        if source.is_file():
            shutil.copy2(source, destination / name)
    (destination / "NOTICE.txt").write_text(
        "PangeaSandbox uses Pangea Software engine code, Pomme (MIT), SDL3 (zlib), "
        "Lua 5.4 (MIT), nlohmann/json (MIT), and stb_easy_font (MIT/public domain).\n"
        "Pangea Software and Jorio retain their existing engine-code copyrights. "
        "The Nanosaur 2-derived code is licensed CC BY-NC-SA 4.0; see Nanosaur2.md. "
        "Original game source and asset copyrights continue to apply. "
        "No stock game art is bundled.\n"
        "Dependency license details: https://www.lua.org/license.html, "
        "https://github.com/nlohmann/json/blob/v3.11.3/LICENSE.MIT, "
        "https://github.com/nothings/stb/blob/master/LICENSE.\n",
        encoding="utf-8",
    )


def write_checksums(directory):
    records = {}
    for file in sorted(directory.rglob("*")):
        if file.is_file():
            records[file.relative_to(directory).as_posix()] = hashlib.sha256(file.read_bytes()).hexdigest()
    (directory / "SHA256SUMS.json").write_text(json.dumps(records, indent=2) + "\n", encoding="utf-8")


def archive_directory(directory, archive):
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as output:
        for file in sorted(directory.rglob("*")):
            if not file.is_file():
                continue
            info = zipfile.ZipInfo((Path(directory.name) / file.relative_to(directory)).as_posix())
            info.create_system = 3
            info.external_attr = file.stat().st_mode << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            output.writestr(info, file.read_bytes())


def copy_runtime_libraries(build, executable, destination):
    directories = [executable.parent]
    cache = build / "CMakeCache.txt"
    if cache.is_file():
        for line in cache.read_text(encoding="utf-8").splitlines():
            if line.startswith("SDL3_DIR:") and "=" in line:
                config = Path(line.split("=", 1)[1])
                directories.extend((config, config.parent, config.parent.parent, config.parent.parent.parent / "bin"))
    for directory in directories:
        for pattern in ("SDL3*.dll", "libSDL3*.dylib", "libSDL3.so*"):
            for library in directory.glob(pattern):
                if library.is_file():
                    shutil.copy2(library, destination / library.name)


def package_build(root, build, output, configuration="Release", wasm=False, system=None, machine=None):
    if not wasm and output.resolve().is_relative_to((root / "Data").resolve()):
        raise ValueError("Release output cannot be placed inside the bundled Data directory")
    system = system or platform.system()
    machine = machine or platform.machine()
    target = "web" if wasm else f"{system.lower()}-{machine.lower()}"
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".sandbox-release-", dir=output) as staging:
        directory = Path(staging) / f"PangeaSandbox-{target}"
        directory.mkdir()
        assemble_distribution(root, build, directory, configuration, wasm, system)
        archive = output / f"{directory.name}.zip"
        staged_archive = Path(staging) / archive.name
        archive_directory(directory, staged_archive)
        published = output / directory.name
        if published.exists():
            shutil.rmtree(published)
        shutil.move(str(directory), published)
        staged_archive.replace(archive)
        return archive


def assemble_distribution(root, build, directory, configuration, wasm, system):
    if wasm:
        for suffix in WEB_SUFFIXES:
            shutil.copy2(build / f"PangeaSandbox.{suffix}", directory)
    else:
        executable = executable_path(build, configuration, system)
        destination = directory / executable.name
        shutil.copy2(executable, destination)
        destination.chmod(destination.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
        copy_runtime_libraries(build, executable, directory)
        shutil.copytree(root / "Data", directory / "Data")
    copy_licenses(root, directory / "licenses")
    (directory / "README.txt").write_text(
        "PangeaSandbox Lua Engine\n\n"
        + ("Serve this directory over HTTP and open PangeaSandbox.html?package=foundation.\n"
           if wasm else "Run PangeaSandbox (PangeaSandbox.exe on Windows). Data must remain beside it.\n"
           "Run with --package /path/to/package.json to play a custom package.\n"
           "Run with --headless --frames 120 for a non-graphical smoke test.\n")
        + "Saves use the platform application-data directory and are separated by package ID.\n",
        encoding="utf-8",
    )
    write_checksums(directory)


def verify_archive(archive):
    with zipfile.ZipFile(archive) as bundle:
        names = bundle.namelist()
        manifests = [name for name in names if name.endswith("/SHA256SUMS.json")]
        if len(manifests) != 1 or len(names) != len(set(names)):
            raise ValueError("Distribution needs exactly one checksum manifest and unique file paths")
        prefix = manifests[0].removesuffix("SHA256SUMS.json")
        records = json.loads(bundle.read(manifests[0]))
        if not isinstance(records, dict) or not records:
            raise ValueError("Invalid distribution checksum manifest")
        expected = {prefix + name for name in records}
        if expected != set(names) - {manifests[0]}:
            raise ValueError("Distribution contents differ from the checksum manifest")
        for name, checksum in records.items():
            if name.startswith("/") or "\\" in name or any(part in ("", ".", "..") for part in name.split("/")):
                raise ValueError("Unsafe distribution path")
            if hashlib.sha256(bundle.read(prefix + name)).hexdigest() != checksum:
                raise ValueError(f"Distribution checksum mismatch: {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify", type=Path, required=True, help="Verify an archive or all ZIPs in a release directory")
    arguments = parser.parse_args()
    archives = list(arguments.verify.glob("*.zip")) if arguments.verify.is_dir() else [arguments.verify]
    if not archives:
        parser.error("No release archives were found")
    for archive in archives:
        verify_archive(archive)
        print(f"Verified: {archive}")


if __name__ == "__main__":
    main()
