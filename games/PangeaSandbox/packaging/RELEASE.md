# Release builds

From the ports checkout, build SDL3 statically, compile the engine, run its
native regression suite, and assemble a distribution:

```sh
python3 games/PangeaSandbox/build.py --dependencies --configure --build --test \
  --configuration Release --package --output-dir dist-sandbox
```

Use Python 3.12 or newer (`python` on Windows). CMake must be installed, with Xcode Command Line Tools
on macOS or Visual Studio's Desktop development with C++ workload on Windows.
Linux needs OpenGL and SDL platform development libraries; the CI workflow
records the Ubuntu packages. Set `--jobs 2` on memory-constrained machines.
Clean checkouts download SDL 3.2.8 into the build directory and verify its pinned
SHA-256 checksum before extracting it; existing local SDL sources are reused.
Add `--fresh-dependencies` to force the pinned source path even when another
game has a local SDL source tree; release CI uses this option.
`--sdl3-dir` reuses an existing SDL3 CMake package instead of rebuilding SDL.
`--lua-source /path/to/lua-5.4.6` reuses an existing source tree for offline
builds; otherwise CMake fetches the hash-pinned Lua archive.
Visual Studio generators receive `--config Release` for dependency compilation,
installation, engine compilation and CTest. The helper requests the static MSVC
runtime for both SDL and the engine.

The output directory contains a platform/architecture directory and matching
ZIP archive. The native executable and `Data` directory stay together. Launching
from another working directory still opens Workshop. `--package` explicitly
selects another manifest. Saves are outside the distribution, under the platform
application-data directory, and `--user-data` supplies an isolated test directory.

All bundled files have a SHA-256 record in `SHA256SUMS.json`. ZIP entries use
fixed timestamps and preserve Unix executable permissions. A failed assembly
keeps the previous successful distribution. Stock game art is not copied.
Dependency licenses and the Nanosaur 2-derived code's CC BY-NC-SA license ship
inside `licenses`; existing notices continue to apply.
Verify a completed archive with
`python3 games/PangeaSandbox/release.py --verify dist-sandbox`.

For the web bundle, activate Emscripten first and add `--emscripten` while
omitting `--test`. The archive includes all six loader/runtime files. Serve the
extracted directory over HTTP and visit
`PangeaSandbox.html?package=workshop`. Native presets are also available through
`cmake --preset native-debug` and `cmake --preset native-release`; point
`SDL3_DIR` at an installation before configuring. Those Ninja presets need Ninja
on PATH and, on Windows, a Visual Studio Developer PowerShell with `cl` on PATH;
the Python helper can instead use CMake's default Visual Studio generator.

`.github/workflows/sandbox-release.yml` builds and tests native releases on
Linux, Windows and macOS, launches the staged executable from an unrelated
directory, and uploads the native archives. Its separate pinned-Emscripten job
produces the web archive. Defining that matrix does not establish that an
unexecuted Windows/macOS workflow has passed, nor does it provide signing or
notarization. Browser/Electron graphical integration tests live in the editor
repository and run against its staged WASM runtime.

Release-helper and browser import lifecycle tests can run without compiling:

```sh
python3 -m unittest discover -s games/PangeaSandbox/Tests -p test_release.py -v
node --test games/PangeaSandbox/Tests/test_host_import.cjs
```
