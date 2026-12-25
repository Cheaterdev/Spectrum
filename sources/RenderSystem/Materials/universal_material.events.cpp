module Graphics:Materials.UniversalMaterial;
import Core;
import HAL;

static id_generator ids;
using namespace HAL;

// ---------------------------------------------------------------------------
// Trivial accessors
// ---------------------------------------------------------------------------

size_t Materials::UniversalMaterial::get_id()
{
	return pipeline->get_id(); ///TODO: change for graph id
}

MaterialGraph::ptr Materials::UniversalMaterial::get_graph()
{
	auto g = graph.get();
	if (g) g->preview_material = this; // ensure the editor's graph can build a live preview
	return g;
}

void Materials::UniversalMaterial::test()
{
	graph.test();
}


// ---------------------------------------------------------------- -----------
// Default constructor (serialization / asset-system path)
// ---------------------------------------------------------------------------

Materials::UniversalMaterial::UniversalMaterial() : include_file(this), include_file_raytacing(this)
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

void Materials::UniversalMaterial::on_graph_changed()
{
	need_regenerate_material = true;
}

void Materials::UniversalMaterial::on_asset_change(std::shared_ptr<Asset> asset)
{
	if (asset == *include_file || asset == *include_file_raytacing)
		on_graph_changed();

	if (asset->get_type() == AssetType::Texture)
		on_graph_changed();
}


// ---------------------------------------------------------------------------
// FlowGraph callbacks — all delegate to on_graph_changed()
// ---------------------------------------------------------------------------

void Materials::UniversalMaterial::on_register(::FlowGraph::Window*)
{
	on_graph_changed();
}

void Materials::UniversalMaterial::on_remove(::FlowGraph::Window*)
{
	on_graph_changed();
}

void Materials::UniversalMaterial::on_add_input(::FlowGraph::Parameter*)
{
	on_graph_changed();
}

void Materials::UniversalMaterial::on_remove_input(::FlowGraph::Parameter*)
{
	on_graph_changed();
}

void Materials::UniversalMaterial::on_add_output(::FlowGraph::Parameter*)
{
	on_graph_changed();
}

void Materials::UniversalMaterial::on_remove_output(::FlowGraph::Parameter*)
{
	on_graph_changed();
}

void Materials::UniversalMaterial::on_link(::FlowGraph::Parameter*, ::FlowGraph::Parameter*)
{
	on_graph_changed();
}

void Materials::UniversalMaterial::on_unlink(::FlowGraph::Parameter*, ::FlowGraph::Parameter*)
{
	on_graph_changed();
}
