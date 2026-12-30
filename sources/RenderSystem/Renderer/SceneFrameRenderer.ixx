export module Graphics:SceneFrameRenderer;

import Core;
import HAL;
import FrameGraph;

import :Camera;
import :Scene;
import :FrameGraphContext;
import :MeshAsset;
import :MeshRenderer;
import :VSM;
import :Sky;
import :SMAA;
import :BlueNoise;
import :VoxelGI;
import Generated.Renderer.Pipelines;

// What a scene frame depends on from outside: the editor viewport fills it
// from its widget, camera and wall clock; tests fix it for reproducible frames.
export struct SceneFrameParams
{
	Camera* cam = nullptr;
	float   dt = 0;
	ivec2   output_size = { 64, 64 };
	bool    upscale = true;   // render below output_size and upscale (upscaler_type)
	bool    jitter = true;    // sub-pixel camera jitter for the temporal upscalers
};

// Builds the main scene frame (Pipelines::Renderer::MainPipeline) for a Scene: owns
// the pipeline and the systems wired into it (VSM, sky, blue noise, SMAA, voxel
// GI, DDGI) and the scene renderers.
//
// A frame is two calls, with the caller's own per-frame work in between:
//   begin_frame  -- contexts, viewport, camera jitter, each system's update_frame
//   (caller)     -- e.g. StencilRenderer / DebugView update_frame: they must see
//                   this frame's selectors and run before the passes are added
//   end_frame    -- add_passes, the [PreSetup] hooks, pass_data, slot generators
export class SceneFrameRenderer : public VariableContext
{
	// Declaration order is construction order: the systems below register their
	// passes into the pipeline, and VoxelGI needs VSM.
	Pipelines::Renderer::MainPipeline pipeline;
	VSM        vsm;
	SkyRender  sky;
	BlueNoise  blue_noise;
	SMAA       smaa;

	// Grouping contexts for the MeshRenderer instances below -- MeshRenderer
	// always names itself "mesh_renderer" (see MeshRenderer.cpp), so without
	// these every instance across the app would be an identically-named
	// sibling in the Properties tree.
	std::unique_ptr<VariableContext> forward_context = VariableContext::create(L"Main View / Forward");   // ctor is protected: use create()
	std::unique_ptr<VariableContext> gpu_context = VariableContext::create(L"Main View / GPU");

	Scene::ptr          scene;
	MainRenderer::ptr  forward_renderer;
	MainRenderer::ptr  gpu_renderer;
	MeshRenderer::ptr  forward_meshes;
	// The main view's GBuffer MeshRenderer, whose draws walk the LOD hierarchy.
	MeshRenderer::ptr  main_view_meshes;
	VoxelGI::ptr        voxel_gi;

	SceneFrameParams params;
	uint64 frame = 0;   // TimeInfo::frame of the next begin_frame
	// FrameInfo::lodThreshold for this frame.
	float lod_threshold = 0;

	ivec2 last_logged_frame_size   = { -1, -1 };
	ivec2 last_logged_upscale_size = { -1, -1 };

public:
	Variable<bool>  cluster_lod      = { true, "Cluster LOD", this };
	Variable<float> lod_error_pixels = { 1.0f, "LOD error (px)", this, 0.25f, 16.0f };

	explicit SceneFrameRenderer(Scene::ptr scene);
	~SceneFrameRenderer();

	Pipelines::Renderer::MainPipeline& get_pipeline() { return pipeline; }
	Scene::ptr get_scene() const { return scene; }
	VSM& get_vsm() { return vsm; }
	MeshRenderer::ptr main_view_mesh_renderer() const { return main_view_meshes; }
	float get_lod_threshold() const { return lod_threshold; }

	// Sun direction (towards the sun); VSM owns it, the sky reads it from there.
	void set_sun_direction(float3 dir) { vsm.set_position(dir); }

	void begin_frame(FrameGraph::Graph& graph, const SceneFrameParams& params);
	void end_frame(FrameGraph::Graph& graph);
};
