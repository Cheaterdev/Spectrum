#include "Viewport.h"
#include "SavedFiles.h"

void load_scene(Scene& scene)
{
	auto f = FileSystem::get().get_file(to_path(L"scene.dat"))->load_all();
	serializer::deserialize(f, scene);
}

void save_scene(Scene& scene)
{
	auto data = serializer::serialize(scene);
	FileSystem::get().save_data(to_path(L"scene.dat"), data);
}

::FlowGraph::Graph::ptr load_flow_graph()
{
	auto f = FileSystem::get().get_file(to_path("graph.flg"));

	if (f)
		return serializer::deserialize<::FlowGraph::Graph>(f->load_all());

	return nullptr;
}
