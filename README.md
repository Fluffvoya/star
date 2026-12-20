# Star Engine 1.0

Star Engine is a C++23 game engine with a scene editor, native game modules, asset cooking and standalone
game packaging. Start with the [hands-on tutorials](docs/tutorials.md), consult the
[engine manual](docs/engine-guide.md), or follow the [full build guide](docs/build.md).
The Windows x64 development kit includes a starter project, the SDK, and two playable Shipping samples.

- Open the extracted kit with `start.cmd` to edit the starter scene on D3D11 Basic.
- For source builds, use Development `full` for the editor and Shipping `game` for standalone games.
  See the [dependency bootstrap guide](docs/architecture/dependency-bootstrap.md) for locked tools and presets.
- Release on Windows x64 with MSVC: `pwsh -File tools/build_windows_engine.ps1`.
  macOS arm64 is a full target pending hardware validation. Future versions drop Linux support
  and defer Vulkan. The graphics targets are D3D12 and D3D11 on Windows and Metal on macOS.
- Follow the [C++ engine and game development roadmap](docs/architecture/design-reference.md#roadmap)
  for proposed milestones after 1.0. See the [implementation plan](docs/architecture/implementation-plan.md) and
  [architecture decisions](docs/adr/README.md) for the design baseline.

## Manual configuration

The following notes cover individual targets and local development without the full bootstrap workflow.

### Prerequisites

- CMake 3.28 or newer
- Ninja
- A C++23 compiler and a C compiler
- SDL3 3.2 or newer
- xxHash 0.8 or newer
- fastgltf for source asset tools (from the vcpkg manifest)
- zstd, LZ4 and xxHash for Pak archives (from the vcpkg manifest)

Reflection generation uses libclang 18 or newer and its matching Clang driver. CMake skips
StarHeaderTool when libclang is unavailable. The `generated-reflection` and
`generated-reflection-incremental` tests verify the generator when it is built.

Initialize the pinned EnTT 3.14.0 (MIT) and rapidyaml dependencies after cloning the repository.

```sh
git submodule update --init --recursive
```

Configure Shipping and Profile builds with the vcpkg toolchain on the target host.
Windows presets select that toolchain from `VCPKG_ROOT`.

Set `-DSTAR_BUILD_ASSET_PIPELINE=OFF` to configure a build without the source asset
importers or the forward rendering import sample. The Renderer module consumes derived model and
texture assets. With the vcpkg toolchain, CMake selects the `asset-pipeline` manifest feature when
the source asset tools are enabled.

Runtime modules keep public headers under `include/<module>/` and implementation files under `src/`.

On Windows, use the [MSVC release guide](docs/build.md). The [legacy MinGW checks](docs/windows-build.md) are optional.

`star-hello-window` opens an SDL3 window and prints frame timings. For local automated validation, set
`SDL_VIDEODRIVER=dummy` and run it with `--frames=3`.
