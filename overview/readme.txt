================================================================================
  SPECTRUM — PROJECT OVERVIEW
  (compiled from active development context)
================================================================================


--------------------------------------------------------------------------------
  HIGH-LEVEL ARCHITECTURE
--------------------------------------------------------------------------------

Spectrum is a C++20 real-time rendering engine built on top of Direct3D 12.
It is structured as several layers:

  HAL/          — Hardware Abstraction Layer over D3D12 (command lists, PSOs,
                  resources, ray tracing acceleration structures, work graphs)

  RenderSystem/ — The engine's rendering module (C++20 module: "Graphics").
                  Contains the frame graph, scene management, effects, assets,
                  materials, and all render pass logic.

  Prism/        — The Prism declaration language and its compiler (prismc):
                  reads .prism files and generates C++ and HLSL (structs and
                  slot bindings, PSOs, pass structs and setups, pipeline
                  classes). See overview/Prism.txt.

  Spectrum/     — The application layer (main.cpp and friends). Wires the
                  engine together, owns the window/swap chain, and hosts any
                  pass implementations that are too app-specific for RenderSystem.


--------------------------------------------------------------------------------
  C++20 MODULE STRUCTURE
--------------------------------------------------------------------------------

The rendering module is named "Graphics" and is composed of many interface
partitions (export module Graphics:Foo) aggregated in Graphics.ixx.

Convention observed in the project:
  - .ixx files are exported interface partitions (export module Graphics:Foo)
  - Implementation bodies for a partition live either in a matching .cpp
    (module Graphics:Foo) or inline in the .ixx itself.
  - A handful of "system" partitions (e.g. RTXPassSystem, SceneSystem,
    PreSceneSystem) exist solely to provide PassDefault<> implementations
    and are exported so the linker sees them.

Key partitions:
  :FrameGraphContext  — shared per-frame context structs (see below)
  :Context            — MeshRenderContext, RenderType
  :MeshRenderer       — GBuffer, GBufferViewDesc, MeshRenderContext
  :Scene              — Scene, SceneObject
  :RTX                — RTX singleton (ray tracing dispatch helpers)
  :PSSM               — Parallel-split shadow maps
  :VoxelGI            — Voxel global illumination
  :Sky / :BRDF / :SMAA / :FSR / :BlueNoise / :ShadowDenoiser /
  :ReflectionDenoiser — individual effect systems


--------------------------------------------------------------------------------
  FRAME GRAPH SYSTEM  (module: FrameGraph)
--------------------------------------------------------------------------------

The frame graph is a task-based, resource-managed render graph.

Graph::setup()  — all registered passes run their setup() callback; resources
                  are declared (builder.create / builder.need); inactive passes
                  return false and are culled.

Graph::render() — surviving passes run their render() callback in order;
                  resources are in their declared states.

Key types:
  TaskBuilder     — passed to setup(); used to declare resource dependencies.
  FrameContext    — passed to render(); provides get_list(), access to graph
                    contexts, pass->GetPassIndex().
  Pass            — base for all passes; carries pass_index (slot index for
                    multi-instance passes), GetPassIndex().
  Graph::get_context<T>()  — type-keyed store for per-frame shared data;
                              lives for the duration of one graph execution.

Pass registration:
  graph.add_library_pass<T>(setup, render, flags)          — single pass
  graph.add_library_pass<T>(index, setup, render, flags)   — indexed slot
    The indexed overload resolves T::Names[index] as the pass name and stamps
    pass->pass_index = index.

PassFlags:  General | Compute | Required


--------------------------------------------------------------------------------
  PRISM FILES AND CODE GENERATION
--------------------------------------------------------------------------------

Full reference: overview/Prism.txt (every declaration, option, generated file,
check and editor feature).

.prism files, next to the code they describe, declare GPU/CPU shared structs and their
slot bindings, root layouts, graphics/compute/raytracing/work-graph PSOs,
FrameGraph passes, pipelines, enums, constants and HLSL helper functions.
prismc (sources/Prism/) validates them and generates C++ and HLSL through
Jinja2 templates:

  struct Foo { ... }          — Table::Foo + Slots::Foo (with [Bind]) and the
                                matching HLSL struct.
  ComputePSO / GraphicsPSO / WorkgraphPSO / RaytracePSO — PSOS:: entries with
                                permutation keys from their `define`s.
  PassNode Foo { ... }        — Passes::Foo with a Context handle per resource
                                field and a generated setup (need/create per
                                field options).
  Pipeline Foo { ... }        — Pipelines::Foo with add_passes(Graph&).

Main pass options: [Static] (render is PassDefault<T>::render), [Multiple=N]
(N instances, data.pass_index), [SetupCondition]/[RenderCondition]/
[RunAlways] (setup generated), [Compute] (+ [Async] on
the pipeline entry), [Required], [PreSetup].

Regenerate: Tools > Regenerate Prism code in Visual Studio, or
`cd sources/Prism && ../../bin/profile/prismc.exe`; run generate_project.bat
when generated files were added or removed.


--------------------------------------------------------------------------------
  PASSDEFAULT PATTERN
--------------------------------------------------------------------------------

PassDefault<T> is a traits struct specialized in the generated Passes modules
(Generated.<namespace>.Passes); its functions are written by hand in a .cpp, as
extern "C++" void PassDefault<Passes::Foo>::render(...).

  template<> struct PassDefault<Passes::Foo>
  {
      static constexpr bool enabled = true;
      static constexpr FrameGraph::PassFlags flags = ...;
      static bool setup(Passes::Foo::Context&, TaskBuilder&);
      static void render(Passes::Foo::Context&, FrameContext&);
  };

Rules:
  - setup() returns false to cull the pass for this frame.
  - render() is only called if setup() returned true.
  - Both functions access shared data exclusively through graph contexts
    (get_context<T>()); no captured state, no 'this'.
  - The pipeline class calls these directly; no lambda wiring in main.cpp.

Implementation file locations:
  PreSceneSystem.ixx   → PassDefault<Passes::PreScene>
  SceneSystem.ixx      → PassDefault<Passes::Scene>
  RTXPassSystem.ixx    → PassDefault<Passes::RTXPass>
  UI/Base.cpp          → PassDefault<Passes::UI_Render>
  main.cpp             → PassDefault<Passes::ResultCreation>,
                          PassDefault<Passes::CopyPrev>,
                          PassDefault<Passes::Profiler>
  (FSR, CubeMapDownsample, CubeMapEnviromentProcessor live in their
   respective effect files)


--------------------------------------------------------------------------------
  PER-FRAME GRAPH CONTEXTS
--------------------------------------------------------------------------------

Populated once per frame before graph setup, consumed by any pass:

  ViewportInfo     { ivec2 frame_size; ivec2 upscale_size; }
  TimeInfo         { float time; float totalTime; }
  SkyInfo          { float3 sunDir; }
  SceneInfo        { main_renderer::ptr renderer; Scene::ptr scene; }
  CameraInfo       { camera* cam; }
  UIContext        { vector<draw_info> draw_infos; uint32_t setup_counter;
                     float dt; vec2 scaled_size;
                     Handlers::Texture result_texture_handler; }


--------------------------------------------------------------------------------
  MAIN PIPELINE  (Pipelines::MainPipeline)
--------------------------------------------------------------------------------

Defined in main_pipeline.prism, generated into MainPipeline.pipeline.h.
Pass execution order (from main_pipeline.prism comments):

  PreScene                          [Static]
  BlueNoise
  Voxelize
  PSSM_Global, PSSM_Cascade[N]
  CubeSky
  CubeMapDownsample                 [Static]
  CubeMapEnviromentProcessor        [Static]
  Lighting
  Mipmapping
  Scene                             [Static]
  RTXPass                           [Static, Compute]
  ResultCreation                    [Static]
  PSSM_GenerateMask, PSSM_Combine
  VoxelScreen, VoxelCombine
  ScreenReflection
  ReflectionDenoiser_Reproject
  ReflCombine
  VoxelDebug
  Sky
  stencil_renderer_before/after
  SMAA
  FSR                               [Static, Compute]
  CopyPrev                          [Static, Compute]
  Profiler                          [Static, Required]
  UI_Render[16]                     [Static, Multiple=16]


--------------------------------------------------------------------------------
  UI_RENDER PASS  (multi-slot static)
--------------------------------------------------------------------------------

UI_Render is [Static] + [Multiple=16]; up to 16 slots render draw_info batches
in parallel.

Slot assignment uses a deterministic formula:
  per_thread = max(64, (draw_infos.size() + 7) / 8)
  slot k handles draw_infos[ k*per_thread .. min((k+1)*per_thread, size) )

setup() uses UIContext::setup_counter (incremented each call, reset each frame)
to know which slot it is; returns false when slot*per_thread >= size (culls
remaining slots).

render() uses context.pass->GetPassIndex() to recover the slot index without
parsing the pass name.


--------------------------------------------------------------------------------
  RTX / RAY TRACING
--------------------------------------------------------------------------------

RTX class (singleton) wraps the ray tracing PSO (MainRTX) and dispatches
raygen shaders (Shadow, Reflection, Indirect via ShadowPass, ColorPass).

RTXPass (static, compute) runs a work-graph-based screen-space shadow pass
(Bend Screen Space Shadows library). It reads:
  - GBuffer (albedo, normals, depth, specular, speed, prev depth)
  - SceneInfo.scene->raytrace_scene->raytracing_handle
  - SkyInfo.sunDir  (sun direction, normalized)
  - CameraInfo.cam->get_view_proj()

The TLAS (raytrace_scene) is updated each frame in PassDefault<PreScene>::render
via scene.raytrace_scene->update(...), followed by RTX::get().prepare().

================================================================================
