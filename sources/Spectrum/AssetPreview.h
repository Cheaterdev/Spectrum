#pragma once
import Graphics;
import GUI;
import HAL;
import Core;
import FrameGraph;
import FrameGraphDebug;
import Generated.Editor.Passes;
import TextEngine;

// This frame's asset previews that want a GPU pass, one per claimed
// Passes::Editor::AssetPreview instance slot (ui.prism). AssetPreviewContent::generate()
// appends during create_graph; setup_graph drains the list into the pipeline's
// render_funcs just before add_passes, which then registers exactly the filled
// slots.
//
// A graph context rather than a global: preview widgets only ever drive the UI
// graph, and a context is already per-Graph. Not on GUI::UIContext (where
// pre_draw_infos lives) because ResourcePreview is a FrameGraphDebug type,
// which is above module GUI.
struct AssetPreviewContext
{
	std::vector<Passes::Editor::AssetPreview::render_func_type> renders;
};

// The live value of one node, shown on the node itself.
GUI::Base::ptr create_node_preview(std::shared_ptr<Asset> asset, FlowGraph::Node* node);

// The panel of a material graph's editor dock: a live preview and the generated shader.
GUI::Base::ptr create_material_settings(Materials::UniversalMaterial* material, ::FlowGraph::Graph* graph);

// Any asset, drawn or printed by its type.
GUI::Base::ptr create_asset_preview(std::shared_ptr<Asset> asset);

// Connects the previews above, and the material preview sessions, to the GUI and material modules, which cannot
// name these types. Preview windows open in `window`.
void install_asset_hooks(GUI::UserInterface* window);
