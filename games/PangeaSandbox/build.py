#!/usr/bin/env python3
"""Build the Lua engine host with the shared Pangea Ports dependencies."""
import argparse
import os
import shutil
import subprocess
from pathlib import Path

from release import package_build
from dependencies import sdl_source

ROOT = Path(__file__).resolve().parent
PORTS = ROOT.parents[1]


def run(command, cwd=ROOT):
    print("+", " ".join(map(str, command)), flush=True)
    subprocess.run(list(map(str, command)), cwd=cwd, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--emscripten", action="store_true")
    parser.add_argument("--configure", action="store_true")
    parser.add_argument("--build", action="store_true")
    parser.add_argument("--test", action="store_true")
    parser.add_argument("--dependencies", action="store_true")
    parser.add_argument("--fresh-dependencies", action="store_true", help="Use the pinned downloaded SDL source instead of another game's local source")
    parser.add_argument("--sdl3-dir", type=Path)
    parser.add_argument("--lua-source", type=Path, help="Reuse an existing Lua 5.4 source tree for offline builds")
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument("--data-root", type=Path)
    parser.add_argument("--configuration", choices=("Debug", "Release", "RelWithDebInfo"), default="Debug")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--package", action="store_true", help="Stage and archive a relocatable distribution")
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be a positive integer")
    if args.fresh_dependencies and not args.dependencies:
        parser.error("--fresh-dependencies requires --dependencies")
    if args.fresh_dependencies and args.sdl3_dir:
        parser.error("--fresh-dependencies cannot reuse --sdl3-dir")
    if args.lua_source and not (args.lua_source / "src/lua.h").is_file():
        parser.error("--lua-source must contain src/lua.h")
    if args.test and args.emscripten:
        parser.error("Use the editor runtime browser tests for WebAssembly.")
    build = (args.build_dir or ROOT / ("build-wasm" if args.emscripten else "build")).resolve()
    environment_sdl = os.environ.get("SDL3_DIR") if not args.fresh_dependencies else None
    sdl_config = args.sdl3_dir or (Path(environment_sdl) if environment_sdl else None)
    emcmake = shutil.which("emcmake")
    if args.emscripten and not emcmake:
        emcmake = str(PORTS / ".emsdk/upstream/emscripten/emcmake")
        if not Path(emcmake).is_file():
            parser.error("Install/activate the Pangea Ports emsdk before building WebAssembly.")
    if args.dependencies and not sdl_config:
        source = sdl_source(PORTS, build, prefer_local=not args.fresh_dependencies)
        prefix = build / "dependencies/SDL3-install"
        dependency = build / "dependencies/SDL3-build"
        configure = ["cmake", "-S", source, "-B", dependency, f"-DCMAKE_BUILD_TYPE={args.configuration}", f"-DCMAKE_INSTALL_PREFIX={prefix}", "-DSDL_SHARED=OFF", "-DSDL_STATIC=ON", "-DSDL_TESTS=OFF", "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded$<$<CONFIG:Debug>:Debug>"]
        run(([emcmake] if args.emscripten else []) + configure)
        run(["cmake", "--build", dependency, "--config", args.configuration, "--parallel", str(args.jobs)])
        run(["cmake", "--install", dependency, "--config", args.configuration])
        sdl_config = prefix / "lib/cmake/SDL3"
    configure = ["cmake", "-S", ROOT, "-B", build, f"-DCMAKE_BUILD_TYPE={args.configuration}"]
    configure.append("-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded$<$<CONFIG:Debug>:Debug>")
    if sdl_config:
        configure.append(f"-DSDL3_DIR={sdl_config.resolve()}")
    if args.data_root:
        configure.append(f"-DPANGEA_SANDBOX_TEST_DATA_ROOT={args.data_root.resolve()}")
    if args.lua_source:
        configure.append(f"-DFETCHCONTENT_SOURCE_DIR_PANGEA_LUA={args.lua_source.resolve()}")
    if args.emscripten:
        configure.append("-DBUILD_TESTING=OFF")
    if args.configure or not (build / "CMakeCache.txt").is_file():
        run(([emcmake] if args.emscripten else []) + configure)
    if args.build or not args.configure:
        run(["cmake", "--build", build, "--config", args.configuration, "--parallel", str(args.jobs)])
    if args.test:
        run(["ctest", "--test-dir", build, "-C", args.configuration, "--output-on-failure"])
    if args.package:
        output = (args.output_dir or ROOT / "dist").resolve()
        archive = package_build(ROOT, build, output, args.configuration, args.emscripten)
        print(f"Distribution: {archive}", flush=True)


if __name__ == "__main__":
    main()
