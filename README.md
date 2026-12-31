[![Build](https://img.shields.io/github/actions/workflow/status/Cheaterdev/Spectrum/build.yml?job=build&label=build)](https://github.com/Cheaterdev/Spectrum/actions/workflows/build.yml)
[![Tests](https://img.shields.io/github/actions/workflow/status/Cheaterdev/Spectrum/build.yml?job=test&label=tests)](https://github.com/Cheaterdev/Spectrum/actions/workflows/build.yml)

# Spectrum


## Features

**Rendering backend**
- DX12
- Vulkan backend (WIP)
- Async Compute
- DX12 Work Graphs
- GPU meshlet generation / mesh shader pipeline
- DirectStorage-accelerated asset streaming

**FrameGraph**
- Automatic resource transitions
- Easy resource binding
- GBuffer deferred rendering pipeline
- GPU Occlusion Culling
- Virtual/tiled texture streaming (sparse-residency GPU virtual texturing)

**Ray tracing & GI**
- DXR
- Raytraced shadows
- Raytraced reflections
- Sparse Voxel GI with "infinite" bounces
- NRD denoising (REBLUR + SIGMA)
- Virtual Shadow Maps (VSM) and cascaded shadow maps (PSSM)

**Upscaling & anti-aliasing**
- DLSS / DLSS Ray Reconstruction (via NVIDIA Streamline)
- AMD FSR upscaling
- SMAA antialiasing

**Assets & content**
- Asset System with hot-reload file watching for shaders/assets
- Assimp mesh import, plus a custom RW4 importer
- Material Graphs with live preview
- Font/text rendering (FreeType-based)

**Tools & engine infrastructure**
- GUI
- Runtime-tunable properties (`Variable<T>`) with an in-app debug panel
- CPU/GPU profiling (scoped `PROFILE`/`PROFILE_GPU` markers)
- FrameGraph live debugger: pass/resource inspector, GPU pass timeline with barrier visualization, and a pannable/zoomable resource preview (2D/array/3D/cube textures and buffers)
- Prism, a declaration language for GPU/CPU structs, bindings, PSOs and FrameGraph passes (the cpp-peglib-driven `prismc` generates HLSL + C++ from `.prism` files), with a Visual Studio extension for highlighting, live diagnostics and navigation

## Build system

- [Sharpmake](https://github.com/ubisoft/Sharpmake) (C#-based) generates Visual Studio 2026 project files from `build/main.sharpmake.cs`
- [vcpkg](https://vcpkg.io) manifest-mode dependency management (`build/vcpkg/vcpkg.json`), with a custom overlay registry
- Debug / Profile / Retail configurations
- CI on GitHub Actions (`windows-2025-vs2026` runners) builds Retail and uploads `workdir` artifacts

## C++

- C++23, built extensively around **C++ modules** (`.ixx` module interfaces) rather than classic headers
- Layered module/include architecture (Modules → Core → HAL → RenderSystem → Spectrum), each layer force-including the one below via a chained `Defines.h`
- Third-party libraries (assimp, cereal, DirectXTex, DirectStorage, freetype, jinja2cpp, ...) wrapped as C++ modules under `sources/Modules/`

## Code generation

Large parts of the engine are generated rather than hand-written. The source of truth is **Prism**, the engine's declaration language: `.prism` files, kept next to the code they describe (`sources/RenderSystem/Environment/sky.prism`), declare GPU/CPU shared structs and their slot bindings, graphics/compute/raytracing/work-graph PSOs, FrameGraph passes and pipelines, enums, constants and HLSL helper functions. The `prismc` compiler (`sources/Prism/`, cpp-peglib grammar `PrismGrammar.h`, Jinja2 templates) validates them and generates, into `autogen/` directories that are checked in but never edited by hand:
- **A C++ module per namespace** (`autogen/` next to the `.prism` file, `import Generated.UI;`): binding tables and slots, PSOs with permutation keys, raytracing PSOs, enums, constants
- **FrameGraph passes and pipelines** (`Generated.UI.Passes`, `Generated.UI.Pipelines`): passes with generated setup (resource creation/needs, enable conditions) and the pipelines that schedule them
- **One module per part of the solution** (`Generated.RenderSystem`, `Generated.Test`): a `.prism` file can be in any project, which compiles what is generated from it and registers its PSOs, slots, passes and resources at startup
- **HLSL** (`workdir/shaders/autogen/`): the matching shader-side structs, raytracing and work-graph node headers

Regenerate after editing a `.prism` file with **Tools → Regenerate Prism code** in Visual Studio, or `cd sources/Prism && ../../bin/profile/prismc.exe`; run `generate_project.bat` when generated files were added or removed. A mistake in a `.prism` file stops generation with `file(line,col): error:` messages and writes nothing.

The Visual Studio extension (`bin/editor/prism.vsix`, built by `sources/Prism/editor/gen_vs_extension.py`) adds highlighting, live errors with quick fixes, go-to-definition, hover, completion, outline and the regenerate command.

Language reference for developers: [`docs/Prism.txt`](docs/Prism.txt).

![img](https://cheater.dev/Spectrum.png)
https://cheater.dev
