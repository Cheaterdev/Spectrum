#include "Viewport.h"
#include "SavedFiles.h"

void load_scene(Scene& scene)
{
	auto f = FileSystem::get().get_file(to_path(L"scene.dat"))->load_all();
	Serializer::deserialize(f, scene);
}

void save_scene(Scene& scene)
{
	auto data = Serializer::serialize(scene);
	FileSystem::get().save_data(to_path(L"scene.dat"), data);
}

::FlowGraph::graph::ptr load_flow_graph()
{
	auto f = FileSystem::get().get_file(to_path("graph.flg"));

	if (f)
		return Serializer::deserialize<::FlowGraph::graph>(f->load_all());

	return nullptr;
}
