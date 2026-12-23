#include "AssetPreview.h"

void install_asset_hooks(GUI::user_interface* window)
{
	// Texture assets dragged from the explorer into a multiline
	// edit_text become block images. Lives here because the asset
	// types sit above the GUI module.
	GUI::Elements::edit_text::image_from_package = [](const GUI::drag_n_drop_package::ptr& package, GUI::Elements::edit_text::Image& image)
	{
		if (package->name != "asset") return false;

		auto item = std::dynamic_pointer_cast<GUI::Elements::asset_item>(package->element.lock());
		auto asset = item && item->asset ? item->asset->get_asset() : nullptr;
		auto texture_asset = asset ? asset->get_ptr<TextureAsset>() : nullptr;
		auto texture = texture_asset ? texture_asset->get_texture() : nullptr;
		if (!texture) return false;

		const auto dimensions = texture->get_desc().as_texture().Dimensions;
		image.view  = texture->texture_2d();
		image.owner = texture_asset;
		image.size  = vec2(float(dimensions.x), float(dimensions.y));
		return true;
	};

	// Open a texture asset in a preview window ("Preview" in the
	// asset context menu). Lives here (above the Graphics module) so
	// it can use resource_preview.
	GUI::Elements::asset_item::on_open_preview = [window](std::shared_ptr<Asset> a)
	{
		if (!a) return;
		auto wnd     = std::make_shared<GUI::Elements::window>();
		auto content = create_asset_preview(a);
		wnd->add_child(content);
		wnd->pos  = { 250, 250 };
		wnd->size = { 520, 560 };
		if (auto ui = window->get_user_ui()) ui->add_child(wnd);
	};

	// Live material preview embedded in the material graph's output node.
	MaterialGraph::create_preview_hook = [](std::shared_ptr<Asset> a) -> GUI::base::ptr
	{
		if (!a) return nullptr;
		auto box         = std::make_shared<GUI::base>();
		box->width_size  = GUI::size_type::FIXED;
		box->height_size = GUI::size_type::FIXED;
		box->size        = { 160, 160 };
		box->add_child(create_asset_preview(a));
		return box;
	};

	// Per-node live-value thumbnail.
	MaterialGraph::create_node_preview_hook = [](std::shared_ptr<Asset> a, FlowGraph::Node* node) -> GUI::base::ptr
	{
		if (!a || !node) return nullptr;
		return create_node_preview(a, node);
	};

	// Builds the "Material Settings" panel embedded in a
	// material graph's editor dock -- see materials::
	// open_material_editor, which is what actually wraps the
	// canvas+panel together now (called wherever a material
	// graph gets opened, e.g. AssetExplorer's "Edit").
	// Materials can't build it directly (it's app-layer GUI),
	// hence the hook.
	materials::create_settings_panel_hook = [](materials::universal_material* mat, ::FlowGraph::graph* g) -> GUI::base::ptr
	{
		return create_material_settings(mat, g);
	};

	// Attach/detach a materials::MaterialPreviewSession for as
	// long as a material graph is open in an editor canvas --
	// lives here (above both GUI and Graphics) since canvas
	// (GUI) can't know about Materials, and Materials can't
	// know when a canvas opens/closes.
	GUI::Elements::FlowGraph::canvas::on_open = [](GUI::Elements::FlowGraph::canvas* c)
	{
		materials::MaterialPreviewSession::open(c->g);
	};
	GUI::Elements::FlowGraph::canvas::on_close = [](GUI::Elements::FlowGraph::canvas* c)
	{
		materials::MaterialPreviewSession::close(c->g);
	};
}
