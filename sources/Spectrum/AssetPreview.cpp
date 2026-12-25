#include "AssetPreview.h"

// Small per-node live-value thumbnail shown on material graph nodes (see
// MaterialGraph::create_node_preview_hook). Node itself isn't owned by this
// widget -- it's only valid while the graph editor holding it is open, same
// lifetime assumption as the node's other editor-window widgets.
class NodePreviewThumbnail : public GUI::Elements::Image
{
	std::shared_ptr<Asset> asset;
	FlowGraph::Node*       node;
public:
	NodePreviewThumbnail(std::shared_ptr<Asset> asset, FlowGraph::Node* node) : asset(asset), node(node)
	{
		docking     = GUI::Dock::Top;
		width_size  = GUI::SizeType::Fixed;
		height_size = GUI::SizeType::Fixed;
		size        = { 128, 128 };
		thinkable   = true; // re-fetch each frame: the slice view is rebuilt whenever the graph regenerates
	}

	void think(float dt) override
	{
		auto mat = asset ? asset->get_ptr<Materials::UniversalMaterial>() : nullptr;
		if (!mat) return;

		auto* session = Materials::MaterialPreviewSession::find(mat->get_graph().get());
		if (!session) return;

		texture = session->get_slice_view(mat->get_preview_slot(node));

		// The shared GUI sampler (anisoBordeSampler) addresses U/V as WRAP,
		// not clamp/border despite the name -- and this texture gets
		// magnified ~2x on screen, so sampling right at the true edge
		// (tc=0 or 1) blends in texels wrapped from the opposite side of
		// the resource. Inset the UV range by half a texel so the GPU
		// never samples that close to the edge. Fixed here, per-widget,
		// rather than in the shared ninepatch shader (tried that -- it
		// affected every other GUI element too and made things worse).
		constexpr float half_texel = 0.5f / Materials::MaterialPreviewSession::preview_resolution;
		texture.tc = { half_texel, half_texel, 1.0f - half_texel, 1.0f - half_texel };
	}
};

// Dock tab embedded in a material graph's editor dock (see Materials::
// open_material_editor / create_settings_panel_hook wiring below): the
// final compiled pixel shader text, plus toggles for the two editor-only
// live previews (per-node 2D thumbnails and the whole-graph 3D scene
// render) -- both re-render every frame while on, so switching them off is
// a real perf option on a big/slow graph, not just declutter.
class MaterialSettingsPanel : public GUI::Base
{
	Materials::UniversalMaterial*   material;
	::FlowGraph::Graph*              graph;
	uint32_t                         shown_generation = ~0u;
	GUI::Elements::EditText::ptr    text;

	// Live 3D preview, docked at the very top of the panel -- same
	// SceneTextureRenderer/test-mesh mechanism AssetPreviewContent uses
	// for the Asset Explorer's material preview, just embedded here too so
	// it's visible while editing without switching tabs.
	std::shared_ptr<SceneTextureRenderer> mesh_renderer;
	std::shared_ptr<HAL::Texture>         mesh_target;
	GUI::Elements::Image::ptr             mesh_img;
	bool mesh_dragging = false;
	vec2 mesh_prev;

public:
	MaterialSettingsPanel(Materials::UniversalMaterial* material, ::FlowGraph::Graph* graph)
		: material(material), graph(graph),
		  mesh_renderer(std::make_shared<SceneTextureRenderer>()),
		  mesh_img(std::make_shared<GUI::Elements::Image>())
	{
		// Lives inside a dock tab page (see Canvas::on_open) -- the
		// tab control handles sizing/placement, so just fill it.
		docking     = GUI::Dock::Fill;
		thinkable   = true;

		mesh_img->docking   = GUI::Dock::Top;
		mesh_img->width_size  = GUI::SizeType::MatchParent;
		mesh_img->height_size = GUI::SizeType::Fixed;
		mesh_img->size     = { 0.0f, 240.0f };
		add_child(mesh_img);

		// Node preview mode -- 2D (flat per-node dispatch, original
		// behavior) or 3D (same graph evaluated over an analytic sphere
		// instead of a flat quad, with the captured value lit -- see
		// MaterialPreviewSession::rebuild_pso / UniversalMaterialPreview.hlsl
		// PREVIEW_3D). The session itself stays open the whole time the
		// graph editor is open; this only switches how it renders.
		{
			auto row = std::make_shared<GUI::Base>();
			row->docking     = GUI::Dock::Top;
			row->height_size = GUI::SizeType::Fixed;
			row->size        = { 0.0f, 26.0f };

			auto lbl         = std::make_shared<GUI::Elements::Label>();
			lbl->text        = "Node preview:";
			lbl->docking     = GUI::Dock::None;
			lbl->width_size  = GUI::SizeType::Fixed;
			lbl->height_size = GUI::SizeType::Fixed;
			lbl->size        = { 90.0f, 20.0f };
			lbl->pos         = { 4.0f, 4.0f };
			row->add_child(lbl);

			auto combo         = std::make_shared<GUI::Elements::ComboBox>();
			combo->docking     = GUI::Dock::None;
			combo->width_size  = GUI::SizeType::Fixed;
			combo->height_size = GUI::SizeType::Fixed;
			combo->size        = { 80.0f, 20.0f };
			combo->pos         = { 96.0f, 3.0f };

			bool is_3d = false;
			if (auto* session = Materials::MaterialPreviewSession::find(this->graph))
				is_3d = session->is_3d();
			combo->get_label()->text = is_3d ? "3D" : "2D";

			combo->add_item("2D")->on_select = [this]()
			{
				if (auto* session = Materials::MaterialPreviewSession::find(this->graph))
					session->set_3d(false);
			};
			if (RenderSystem::get().get_device().is_mesh_shader_supported())
				combo->add_item("3D")->on_select = [this]()
				{
					if (auto* session = Materials::MaterialPreviewSession::find(this->graph))
						session->set_3d(true);
				};
			row->add_child(combo);

			add_child(row);
		}

		// What the preview shows the material on and under (shape, scale, environment,
		// sun, lobe isolation): the renderer's PreviewSettings variables, as property rows.
		{
			auto& preview = mesh_renderer->get_settings();

			add_child(GUI::Elements::create_property(preview.shape));
			add_child(GUI::Elements::create_property(preview.scale));
			add_child(GUI::Elements::create_property(preview.environment));
			add_child(GUI::Elements::create_property(preview.sun_azimuth));
			add_child(GUI::Elements::create_property(preview.sun_elevation));
			add_child(GUI::Elements::create_property(preview.studio_fill));
			add_child(GUI::Elements::create_property(preview.lobes));
		}

		// The generated pixel shader: HLSL-highlighted, selectable and copyable,
		// but not editable -- it is rebuilt from the graph, so edits would be lost.
		text = std::make_shared<GUI::Elements::EditText>(Text::Style{ 13, Text::Weight::Normal, Text::Family::Mono });
		text->docking      = GUI::Dock::Fill;
		text->multiline    = true;
		text->line_numbers = true;
		text->read_only    = true;
		text->highlighter  = GUI::Syntax::highlight_hlsl;
		add_child(text);
	}

	bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override
	{
		if (button == MouseButton::Left || button == MouseButton::Right)
		{
			mesh_dragging = (action == MouseAction::Down);
			mesh_prev     = pos;
			set_movable(mesh_dragging);
			return true;
		}
		return false;
	}

	bool on_mouse_move(vec2 pos) override
	{
		if (mesh_dragging)
		{
			mesh_renderer->orbit((pos - mesh_prev) * 0.01f);
			mesh_prev = pos;
			return true;
		}
		return false;
	}

	bool on_wheel(MouseWheel type, float value, vec2 pos) override
	{
		mesh_renderer->zoom(value);
		return true;
	}

	void think(float dt) override
	{
		// Same toggle as the "Show 3D scene preview" checkbox below -- keep
		// this panel's own preview off, too, when the user's turned it off
		// for perf.
		if (material->show_scene_preview)
		{
			// Size the render target to the preview widget; recreate it when
			// the size changes so it follows resizes instead of stretching.
			ivec2 want = ivec2::max(ivec2(mesh_img->get_render_bounds().size), ivec2(64, 64));
			if (!mesh_target || ivec2(mesh_target->get_size().xy) != want)
			{
				mesh_target = std::make_shared<HAL::Texture>(RenderSystem::get().get_device(),
					HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, { want }, 1, 6,
						HAL::ResFlags::ShaderResource | HAL::ResFlags::RenderTarget | HAL::ResFlags::UnorderedAccess));
				mesh_img->texture.texture = mesh_target->texture_2d();
			}

			mesh_renderer->draw(material->get_ptr<MaterialAsset>(), mesh_target);
		}

		// Only re-fetch the shader text when it's actually changed -- it's
		// the same structural-regen signal MaterialPreviewSession uses to
		// know when to recompile.
		if (shown_generation == material->preview_source_generation)
			return;

		shown_generation = material->preview_source_generation;
		auto src = material->get_pixel_shader_source();
		text->set_text(src.uniforms + src.text);
	}
};

// Window content that previews an asset. Dispatches by type:
//   TextureAsset -> universal ResourcePreview (GPU), self-driven via a pass.
//   BinaryAsset  -> MultiLineLabel (one label per line) in a scroll container.
//   FontAsset    -> FontAsset::samples() drawn in the font, one label each.
//   MeshAsset    -> a live render in AssetRenderer's OWN framegraph (a second
//                   main pipeline can't be injected into the shared UI graph),
//                   re-rendered every frame from think() into a target texture.
class AssetPreviewContent : public GUI::Base, public FrameGraph::GraphGenerator
{
	ResourcePreview::ptr              preview; // textures only
	std::shared_ptr<TextureAsset>      asset;   // keeps the texture alive
	std::shared_ptr<FontAsset>         font;    // keeps the font alive
	std::shared_ptr<HAL::ResourceView> view;

	std::shared_ptr<MeshAssetInstance>  mesh_instance;
	std::shared_ptr<HAL::Texture>       mesh_target;
	GUI::Elements::Image::ptr           mesh_img;
	std::shared_ptr<SceneTextureRenderer> mesh_renderer; // own graph, per preview
	std::shared_ptr<MaterialAsset>        material;      // material preview
	bool mesh_dragging = false;
	vec2 mesh_prev;
public:
	using ptr = std::shared_ptr<AssetPreviewContent>;

	explicit AssetPreviewContent(std::shared_ptr<Asset> asset)
	{
		docking     = GUI::Dock::Fill;
		width_size  = GUI::SizeType::MatchParent;
		height_size = GUI::SizeType::MatchParent;
		clickable   = true; // mesh orbit; texture/binary children handle their own input first

		if (auto tex = asset ? asset->get_ptr<TextureAsset>() : nullptr)
		{
			this->asset   = tex;
			this->preview = std::make_shared<ResourcePreview>();
			add_child(preview);
			if (auto t = tex->get_texture())
			{
				view = std::make_shared<HAL::Texture2DView>(t->texture_2d());
				preview->set_source(view, "asset");
			}
		}
		else if (auto bin = asset ? asset->get_ptr<BinaryAsset>() : nullptr)
		{
			auto text     = std::make_shared<GUI::Elements::MultiLineLabel>();
			text->docking = GUI::Dock::Fill;
			text->text    = bin->get_data();
			add_child(text);
		}
		else if (auto font = asset ? asset->get_ptr<FontAsset>() : nullptr)
		{
			this->font = font;   // its font is registered with the text engine only while the asset lives

			auto samples     = std::make_shared<GUI::Elements::ScrollContainer>();
			samples->docking = GUI::Dock::Fill;
			add_child(samples);

			for (auto& sample : font->samples())
			{
				auto line         = std::make_shared<GUI::Elements::Label>();
				line->font        = font->get_font();
				line->font_size   = sample.size;
				line->text        = sample.text;
				line->docking     = GUI::Dock::Top;
				samples->add_child(line);
			}
		}
		else if (auto mesh = asset ? asset->get_ptr<MeshAsset>() : nullptr)
		{
			mesh_instance = mesh->create_instance();
			mesh_renderer = std::make_shared<SceneTextureRenderer>();

			mesh_img          = std::make_shared<GUI::Elements::Image>();
			mesh_img->docking = GUI::Dock::Fill;
			add_child(mesh_img);

			thinkable = true; // re-render each frame via the renderer's own graph
		}
		else if (auto material = asset ? asset->get_ptr<MaterialAsset>() : nullptr)
		{
			this->material      = material;
			mesh_renderer = std::make_shared<SceneTextureRenderer>();

			mesh_img          = std::make_shared<GUI::Elements::Image>();
			mesh_img->docking = GUI::Dock::Fill;
			add_child(mesh_img);

			thinkable = true; // material rendered on a test mesh, same as meshes
		}
	}

	bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override
	{
		if (!mesh_renderer) return false;
		if (button == MouseButton::Left || button == MouseButton::Right)
		{
			mesh_dragging = (action == MouseAction::Down);
			mesh_prev     = pos;
			set_movable(mesh_dragging);
			return true;
		}
		return false;
	}

	bool on_mouse_move(vec2 pos) override
	{
		if (mesh_renderer && mesh_dragging)
		{
			mesh_renderer->orbit((pos - mesh_prev) * 0.01f);
			mesh_prev = pos;
			return true;
		}
		return false;
	}

	bool on_wheel(MouseWheel type, float value, vec2 pos) override
	{
		if (!mesh_renderer) return false;
		mesh_renderer->zoom(value);
		return true;
	}

	void think(float dt) override
	{
		if (!mesh_renderer || (!mesh_instance && !material)) return;

		if (material)
		{
			auto mat = material->get_ptr<Materials::UniversalMaterial>();
			if (mat && !mat->show_scene_preview) return;

			// Share this preview's camera so MaterialPreviewSession's
			// per-node 3D thumbnails (AssetPreview.cpp's NodePreviewThumbnail)
			// match whatever angle the user last orbited/zoomed here,
			// instead of their own fixed 3/4 view.
			if (mat)
			{
				mat->preview_orbit = mesh_renderer->get_orbit();
				mat->preview_zoom  = mesh_renderer->get_zoom();
			}
		}

		// Size the render target to the widget; recreate it when the size changes
		// so the mesh follows window resizes instead of being stretched.
		ivec2 want = ivec2::max(ivec2(mesh_img->get_render_bounds().size), ivec2(64, 64));
		if (!mesh_target || ivec2(mesh_target->get_size().xy) != want)
		{
			mesh_target = std::make_shared<HAL::Texture>(RenderSystem::get().get_device(),
				HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, { want }, 1, 6,
					HAL::ResFlags::ShaderResource | HAL::ResFlags::RenderTarget | HAL::ResFlags::UnorderedAccess));
			mesh_img->texture.texture = mesh_target->texture_2d();
		}

		if (mesh_instance) mesh_renderer->draw(mesh_instance, mesh_target);
		else if (material) mesh_renderer->draw(material, mesh_target);
	}

	void generate(FrameGraph::Graph& graph) override
	{
		if (!view) return; // only the texture preview needs a GPU pass

		// The pass itself is declared in ui.prism (AssetPreview, [Multiple=16],
		// [Required] because it writes nothing graph-tracked) and its setup is
		// generated — claiming a slot here is the whole registration.
		graph.get_context<AssetPreviewContext>().renders.push_back(
			[this](Passes::Editor::AssetPreview::Context&, FrameGraph::FrameContext& ctx) { preview->render(&ctx); });
	}
};

GUI::Base::ptr create_node_preview(std::shared_ptr<Asset> asset, FlowGraph::Node* node)
{
	return std::make_shared<NodePreviewThumbnail>(asset, node);
}

GUI::Base::ptr create_material_settings(Materials::UniversalMaterial* material, ::FlowGraph::Graph* graph)
{
	return std::make_shared<MaterialSettingsPanel>(material, graph);
}

GUI::Base::ptr create_asset_preview(std::shared_ptr<Asset> asset)
{
	return std::make_shared<AssetPreviewContent>(asset);
}
