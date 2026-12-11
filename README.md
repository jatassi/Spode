# Spode

An open-source reimplementation of Spore (2008), licensed under GPL-3.0.

The original game executable and EA game data are not included in this repository, and the pull request guard rejects them.

## Build

Needs CMake 3.25 or newer, Ninja and a C++20 compiler. zlib is used from the system if it is installed, and downloaded and built otherwise. Dawn (WebGPU) is downloaded as the static library the Dawn project publishes, for Linux on x86-64; on other platforms install Dawn and set `Dawn_DIR`. SDL3 is used from the system if it is installed, and downloaded and built otherwise; for a window on Linux it needs the X11 development files (on Ubuntu, `libx11-dev` and `libxext-dev`, and optionally the other `libx*-dev` extension packages). The render tests need a software Vulkan driver (on Ubuntu, the `mesa-vulkan-drivers` package), and the window test needs `xvfb-run`.

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

Presets: `debug`, `release`, and `ci` (release with warnings as errors).

## Layout

| Path | Contents |
| --- | --- |
| `src/spode/` | The engine library, `spode_core`, and the WebGPU layer, `spode_gpu` |
| `apps/spode/` | The game executable: for now a window that is cleared each frame (`--software` renders on the CPU) |
| `apps/dbpf-roundtrip/` | `spode-dbpf-roundtrip`, which checks that game packages read and write back unchanged |
| `apps/prop-roundtrip/` | `spode-prop-roundtrip`, which checks that the PROP files in game packages read and write back unchanged |
| `apps/creation-roundtrip/` | `spode-creation-roundtrip`, which checks that creation PNGs decode and encode back unchanged |
| `apps/smt-roundtrip/` | `spode-smt-roundtrip`, which checks that shader packages, shader fragments and material links read and write back unchanged, and can extract shader bytecode to a folder outside this repository |
| `harness/tape/` | Reader and writer for input tapes ([format](docs/tape-format-v0.md)) |
| `harness/golden/` | Reader and writer for goldens ([format](docs/golden-format-v0.md)) |
| `harness/judge/` | `spode-judge`, which compares a candidate run with a golden and names the first tick and function that differ ([readme](harness/judge/README.md)) |
| `harness/nulld3d9/` | A Direct3D 9 that renders nothing, for oracle runs with rendering off ([readme](harness/nulld3d9/README.md)) |
| `tests/` | Tests run by `ctest`, including a test that the guard rejects EA files |
| `tools/workgraph/` | Headless Ghidra pipeline that exports the private work-graph database ([note](docs/research/ghidra-export.md)) |
| `tools/mutation/` | `run.sh`, which measures the mutation-kill rate of a target's tests with Mull ([note](docs/harness/mutation-testing.md)) |
| `tools/guard/` | The pull request guard |

Agent rules are in [AGENTS.md](AGENTS.md).
