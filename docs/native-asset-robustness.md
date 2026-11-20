# Native asset robustness checks

These corpus tests execute the port loaders with real bundled assets,
damaged/truncated variants, and valid retries after rejection. ASan, UBSan and
leak detection check the exercised paths. They complement editor validation;
they do not establish safety for every possible file.

| Target | Actual implementation exercised | Test boundaries |
| --- | --- | --- |
| `BillyBG3DCorpusTest` | BG3D tag and geometry import, custom-import bridge | In-memory file, model allocation and graphics boundaries |
| `BillyScriptSkeletonResourcesTest` | Resource validation, skeleton file reading and bone priming | Decoded AppleDouble resource backend and reference geometry |
| `nanosaur_3dmf_corpus_test` | Port envelope checks and the real Pomme 3DMF parser | Native files; parser and resource cleanup run normally |
| `MikeShapesCorpusTests` | Packed Shapes decoding and native shape-table loading | File bytes supplied through the file-loading boundary |

The skeleton suite uses all ten bundled Billy skeletons, the 3DMF suite uses
six bundled Nanosaur models, and Shapes checks also support the other bundled
shape banks. Fixtures cover structural fields, resource sizes, counts, index
ranges and partial payloads. The Shapes runner accepts a second argument for
a larger deterministic mutation count. Reproduction does not require a
graphics context. Pomme source is kept unchanged; port-owned wrappers and
loader checks handle failures before or around that boundary.

## Run locally

Use a native SDL3 CMake package, supplying its absolute directory as
`-DSDL3_DIR=/path/to/SDL3` to each configure command if it is not already
discoverable. These commands are run from the repository root:

```sh
cmake -S games/pangea-ports/games/BillyFrontier-Android -B build/corpus-billy -DPANGEA_ENABLE_SCRIPTING=ON -DBUILD_TESTING=ON -DPANGEA_SANITIZE_BG3D_CORPUS=ON -DPANGEA_SANITIZE_SKELETON_CORPUS=ON
cmake --build build/corpus-billy --target BillyBG3DCorpusTest BillyScriptSkeletonResourcesTest --parallel 2
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/corpus-billy -R '^BillyBG3DCorpus$|^BillyScriptSkeletonResources' --output-on-failure

cmake -S games/pangea-ports/games/Nanosaur-android -B build/corpus-3dmf -DPANGEA_ENABLE_SCRIPTING=ON -DPANGEA_BUILD_NATIVE_SCRIPT_TESTS=ON -DSANITIZE=ON
cmake --build build/corpus-3dmf --target nanosaur_3dmf_corpus_test --parallel 2
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/corpus-3dmf -R '^nanosaur_3dmf_corpus_' --output-on-failure

cmake -S games/pangea-ports/games/MightyMike-Android -B build/corpus-shapes -DPANGEA_GAME_TESTS=ON -DSANITIZE=ON
cmake --build build/corpus-shapes --target MikeShapesCorpusTests --parallel 2
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/corpus-shapes -R '^mike_shapes_corpus$' --output-on-failure
```

The root `native-asset-robustness.yml` workflow builds SDL3 and these targets
on relevant changes. The corpus jobs retain CTest logs on failure. Rebuild
the affected game runtimes after changing a loader; a passing isolated test
does not prove that every asset in every level still loads.
