module Graphics:PreSceneSystem;
import RenderSystem;

import :Scene;
import :RTX;
import :MeshAsset;
import :FrameGraphContext;
import FrameGraph;
import Generated.Meshes.Passes;

using namespace FrameGraph;

// setup() is fully generated (scene.prism's own [RunAlways]).

extern "C++" void PassDefault<Passes::Meshes::PreScene>::pre_setup(FrameGraph::Graph& graph)
{
	if (RenderSystem::get().get_device().is_ray_query_supported())
	{
		auto& scene = *graph.get_context<SceneInfo>().scene;
		scene.begin_raytracing_frame();
	}
}

extern "C++" void PassDefault<Passes::Meshes::PreScene>::render(
	Passes::Meshes::PreScene::Context& data, FrameGraph::FrameContext& context)
{
	auto& command_list = context.get_list();
	auto& scene = *context.graph->get_context<SceneInfo>().scene;

	SceneFrameManager::get().prepare(command_list, scene);

	// The TLAS serves inline ray queries too; the RTX singleton's shader tables
	// only ray tracing pipelines.
	if (RenderSystem::get().get_device().is_ray_query_supported())
		scene.update_raytracing(command_list);
	if (RenderSystem::get().get_device().is_rtx_supported())
		RTX::get().prepare(command_list);
}
