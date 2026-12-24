module Graphics:Materials.UniversalMaterial;
import Core;
import HAL;

static id_generator ids;
using namespace HAL;

// ---------------------------------------------------------------------------
// Trivial accessors
// ---------------------------------------------------------------------------

size_t materials::universal_material::get_id()
{
	return pipeline->get_id(); ///TODO: change for graph id
}

MaterialGraph::ptr materials::universal_material::get_graph()
{
	auto g = graph.get();
	if (g) g->preview_material = this; // ensure the editor's graph can build a live preview
	return g;
}

void materials::universal_material::test()
{
	graph.test();
}


// ---------------------------------------------------------------- -----------
// Default constructor (serialization / asset-system path)
// ---------------------------------------------------------------------------

materials::universal_material::universal_material() : include_file(this), include_file_raytacing(this)
{
	wshader_name = std::wstring(L"material_") + std::to_wstring(ids.get());
	// Runs when the graph is first built from its saved data, which happens during compile() on a load. The
	// material only starts listening: that is not a change, and flagging it would regenerate every loaded material.
	graph.on_create = [this](MaterialGraph::ptr g)
	{
		g->add_listener(this, false);
	};
}


// ---------------------------------------------------------------------------
// Change notifications
// ---------------------------------------------------------------------------

void materials::universal_material::on_graph_changed()
{
	need_regenerate_material = true;
}

void materials::universal_material::on_asset_change(std::shared_ptr<Asset> asset)
{
	if (asset == *include_file || asset == *include_file_raytacing)
		on_graph_changed();

	if (asset->get_type() == Asset_Type::TEXTURE)
		on_graph_changed();
}


// ---------------------------------------------------------------------------
// FlowGraph callbacks — all delegate to on_graph_changed()
// ---------------------------------------------------------------------------

void materials::universal_material::on_register(::FlowGraph::Window*)
{
	on_graph_changed();
}

void materials::universal_material::on_remove(::FlowGraph::Window*)
{
	on_graph_changed();
}

void materials::universal_material::on_add_input(::FlowGraph::Parameter*)
{
	on_graph_changed();
}

void materials::universal_material::on_remove_input(::FlowGraph::Parameter*)
{
	on_graph_changed();
}

void materials::universal_material::on_add_output(::FlowGraph::Parameter*)
{
	on_graph_changed();
}

void materials::universal_material::on_remove_output(::FlowGraph::Parameter*)
{
	on_graph_changed();
}

void materials::universal_material::on_link(::FlowGraph::Parameter*, ::FlowGraph::Parameter*)
{
	on_graph_changed();
}

void materials::universal_material::on_unlink(::FlowGraph::Parameter*, ::FlowGraph::Parameter*)
{
	on_graph_changed();
}
