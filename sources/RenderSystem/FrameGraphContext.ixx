export module Graphics:FrameGraphContext;

export import FrameGraph;
import HAL;
import Core;

export
{
	class camera;
	class main_renderer;
	class Scene;

	// ViewportInfo itself (frame_size/upscale_size, inherited from the
	// SIG-declared Table::Frame::ViewportContext) lives in FrameGraph:ViewportContext,
	// not here -- the generated create_always()/need_always() calls resolving
	// [Size=ViewportContext::frame_size] are compiled as part of the FrameGraph
	// module and need the context_type_for redirect visible at that point, which
	// a declaration up here in Graphics could never provide. Re-exported
	// transitively via `import FrameGraph;` above.

	struct TimeInfo
	{
		float time;
		float totalTime = 0;
		// This graph's frame number, the one clock for everything per-frame:
		// noise sequences (blue noise, jitter), staggered updates and temporal
		// history, whose owners reset when it isn't consecutive (a new graph).
		// Not the device's frame counter, which every graph on the device
		// advances, nor a counter of the owner's own, which outlives the graph.
		uint64 frame = 0;
	};

	struct SkyInfo
	{
		float3 sunDir;
		// 1 replaces the atmosphere with the studio environment (sky/studio.hlsl); the
		// material preview's glass, metal and coat need something with contrast to reflect.
		float studio = 0;
		float studio_fill = 1;
	};
	struct SceneInfo
	{
		std::shared_ptr<main_renderer> renderer;
		std::shared_ptr<Scene>         scene;
	};

	struct CameraInfo
	{
		camera* cam;
	};

}