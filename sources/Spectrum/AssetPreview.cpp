#include "AssetPreview.h"

// Small per-node live-value thumbnail shown on material graph nodes (see
// MaterialGraph::create_node_preview_hook). Node itself isn't owned by this
// widget -- it's only valid while the graph editor holding it is open, same
// lifetime assumption as the node's other editor-window widgets.
class node_preview_thumbnail : public GUI::Elements::image
{
	std::shared_ptr<Asset> m_asset;
	FlowGraph::Node*       m_node;
public:
	node_preview_thumbnail(std::shared_ptr<Asset> a, FlowGraph::Node* node) : m_asset(a), m_node(node)
	{
		docking     = GUI::dock::TOP;
		width_size  = GUI::size_type::FIXED;
		height_size = GUI::size_type::FIXED;
		size        = { 128, 128 };
		thinkable   = true; // re-fetch each frame: the slice view is rebuilt whenever the graph regenerates
	}

	void think(float dt) override
	{
		auto mat = m_asset ? m_asset->get_ptr<materials::universal_material>() : nullptr;
		if (!mat) return;

		auto* session = materials::MaterialPreviewSession::find(mat->get_graph().get());
		if (!session) return;

		texture = session->get_slice_view(mat->get_preview_slot(m_node));

		// The shared GUI sampler (anisoBordeSampler) addresses U/V as WRAP,
		// not clamp/border despite the name -- and this texture gets
		// magnified ~2x on screen, so sampling right at the true edge
		// (tc=0 or 1) blends in texels wrapped from the opposite side of
		// the resource. Inset the UV range by half a texel so the GPU
		// never samples that close to the edge. Fixed here, per-widget,
		// rather than in the shared ninepatch shader (tried that -- it
		// affected every other GUI element too and made things worse).
		constexpr float half_texel = 0.5f / materials::MaterialPreviewSession::preview_resolution;
		texture.tc = { half_texel, half_texel, 1.0f - half_texel, 1.0f - half_texel };
	}
};

// Dock tab embedded in a material graph's editor dock (see materials::
// open_material_editor / create_settings_panel_hook wiring below): the
// final compiled pixel shader text, plus toggles for the two editor-only
// live previews (per-node 2D thumbnails and the whole-graph 3D scene
// render) -- both re-render every frame while on, so switching them off is
// a real perf option on a big/slow graph, not just declutter.
class material_settings_panel : public GUI::base
{
	materials::universal_material*   m_material;
	::FlowGraph::Graph*              m_graph;
	uint32_t                         m_shown_generation = ~0u;
	GUI::Elements::edit_text::ptr    m_text;

	// Live 3D preview, docked at the very top of the panel -- same
	// SceneTextureRenderer/test-mesh mechanism asset_preview_content uses
	// for the Asset Explorer's material preview, just embedded here too so
	// it's visible while editing without switching tabs.
	std::shared_ptr<SceneTextureRenderer> m_mesh_renderer;
	std::shared_ptr<HAL::Texture>         m_mesh_target;
	GUI::Elements::image::ptr             m_mesh_img;
	bool m_mesh_dragging = false;
	vec2 m_mesh_prev;

public:
	material_settings_panel(materials::universal_material* material, ::FlowGraph::Graph* graph)
		: m_material(material), m_graph(graph),
		  m_mesh_renderer(std::make_shared<SceneTextureRenderer>()),
		  m_mesh_img(std::make_shared<GUI::Elements::image>())
	{
		// Lives inside a dock tab page (see canvas::on_open below) -- the
		// tab control handles sizing/placement, so just fill it.
		docking     = GUI::dock::FILL;
		thinkable   = true;

		m_mesh_img->docking   = GUI::dock::TOP;
		m_mesh_img->width_size  = GUI::size_type::MATCH_PARENT;
		m_mesh_img->height_size = GUI::size_type::FIXED;
		m_mesh_img->size     = { 0.0f, 240.0f };
		add_child(m_mesh_img);

		// Node preview mode -- 2D (flat per-node dispatch, original
		// behavior) or 3D (same graph evaluated over an analytic sphere
		// instead of a flat quad, with the captured value lit -- see
		// MaterialPreviewSession::rebuild_pso / UniversalMaterialPreview.hlsl
		// PREVIEW_3D). The session itself stays open the whole time the
		// graph editor is open; this only switches how it renders.
		{
			auto row = std::make_shared<GUI::base>();
			row->docking     = GUI::dock::TOP;
			row->height_size = GUI::size_type::FIXED;
			row->size        = { 0.0f, 26.0f };

			auto lbl         = std::make_shared<GUI::Elements::label>();
			lbl->text        = "Node preview:";
			lbl->docking     = GUI::dock::NONE;
			lbl->width_size  = GUI::size_type::FIXED;
			lbl->height_size = GUI::size_type::FIXED;
			lbl->size        = { 90.0f, 20.0f };
			lbl->pos         = { 4.0f, 4.0f };
			row->add_child(lbl);

			auto combo         = std::make_shared<GUI::Elements::combo_box>();
			combo->docking     = GUI::dock::NONE;
			combo->width_size  = GUI::size_type::FIXED;
			combo->height_size = GUI::size_type::FIXED;
			combo->size        = { 80.0f, 20.0f };
			combo->pos         = { 96.0f, 3.0f };

			bool is_3d = false;
			if (auto* session = materials::MaterialPreviewSession::find(m_graph))
				is_3d = session->is_3d();
			combo->get_label()->text = is_3d ? "3D" : "2D";

			combo->add_item("2D")->on_select = [this]()
			{
				if (auto* session = materials::MaterialPreviewSession::find(m_graph))
					session->set_3d(false);
			};
			if (RenderSystem::get().device().is_mesh_shader_supported())
				combo->add_item("3D")->on_select = [this]()
				{
					if (auto* session = materials::MaterialPreviewSession::find(m_graph))
						session->set_3d(true);
				};
			row->add_child(combo);

			add_child(row);
		}

		// What the preview shows the material on and under (shape, scale, environment,
		// sun, lobe isolation): the renderer's PreviewSettings variables, as property rows.
		{
			auto& preview = m_mesh_renderer->get_settings();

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
		m_text = std::make_shared<GUI::Elements::edit_text>(Text::Style{ 13, Text::Weight::Normal, Text::Family::Mono });
		m_text->docking      = GUI::dock::FILL;
		m_text->multiline    = true;
		m_text->line_numbers = true;
		m_text->read_only    = true;
		m_text->highlighter  = GUI::Syntax::highlight_hlsl;
		add_child(m_text);
	}

	bool on_mouse_action(mouse_action action, mouse_button button, vec2 pos) override
	{
		if (button == mouse_button::LEFT || button == mouse_button::RIGHT)
		{
			m_mesh_dragging = (action == mouse_action::DOWN);
			m_mesh_prev     = pos;
			set_movable(m_mesh_dragging);
			return true;
		}
		return false;
	}

	bool on_mouse_move(vec2 pos) override
	{
		if (m_mesh_dragging)
		{
			m_mesh_renderer->orbit((pos - m_mesh_prev) * 0.01f);
			m_mesh_prev = pos;
			return true;
		}
		return false;
	}

	bool on_wheel(mouse_wheel type, float value, vec2 pos) override
	{
		m_mesh_renderer->zoom(value);
		return true;
	}

	void think(float dt) override
	{
		// Same toggle as the "Show 3D scene preview" checkbox below -- keep
		// this panel's own preview off, too, when the user's turned it off
		// for perf.
		if (m_material->show_scene_preview)
		{
			// Size the render target to the preview widget; recreate it when
			// the size changes so it follows resizes instead of stretching.
			ivec2 want = ivec2::max(ivec2(m_mesh_img->get_render_bounds().size), ivec2(64, 64));
			if (!m_mesh_target || ivec2(m_mesh_target->get_size().xy) != want)
			{
				m_mesh_target = std::make_shared<HAL::Texture>(RenderSystem::get().device(),
					HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, { want }, 1, 6,
						HAL::ResFlags::ShaderResource | HAL::ResFlags::RenderTarget | HAL::ResFlags::UnorderedAccess));
				m_mesh_img->texture.texture = m_mesh_target->texture_2d();
			}

			m_mesh_renderer->draw(m_material->get_ptr<MaterialAsset>(), m_mesh_target);
		}

		// Only re-fetch the shader text when it's actually changed -- it's
		// the same structural-regen signal MaterialPreviewSession uses to
		// know when to recompile.
		if (m_shown_generation == m_material->preview_source_generation)
			return;

		m_shown_generation = m_material->preview_source_generation;
		auto src = m_material->get_pixel_shader_source();
		m_text->set_text(src.uniforms + src.text);
	}
};

// Window content that previews an asset. Dispatches by type:
//   TextureAsset -> universal resource_preview (GPU), self-driven via a pass.
//   BinaryAsset  -> MultiLineLabel (one label per line) in a scroll container.
//   FontAsset    -> FontAsset::samples() drawn in the font, one label each.
//   MeshAsset    -> a live render in AssetRenderer's OWN framegraph (a second
//                   main pipeline can't be injected into the shared UI graph),
//                   re-rendered every frame from think() into a target texture.
class asset_preview_content : public GUI::base, public FrameGraph::GraphGenerator
{
	resource_preview::ptr              m_preview; // textures only
	std::shared_ptr<TextureAsset>      m_asset;   // keeps the texture alive
	std::shared_ptr<FontAsset>         m_font;    // keeps the font alive
	std::shared_ptr<HAL::ResourceView> m_view;

	std::shared_ptr<MeshAssetInstance>  m_mesh_instance;
	std::shared_ptr<HAL::Texture>       m_mesh_target;
	GUI::Elements::image::ptr           m_mesh_img;
	std::shared_ptr<SceneTextureRenderer> m_mesh_renderer; // own graph, per preview
	std::shared_ptr<MaterialAsset>        m_material;      // material preview
	bool m_mesh_dragging = false;
	vec2 m_mesh_prev;
public:
	using ptr = std::shared_ptr<asset_preview_content>;

	explicit asset_preview_content(std::shared_ptr<Asset> asset)
	{
		docking     = GUI::dock::FILL;
		width_size  = GUI::size_type::MATCH_PARENT;
		height_size = GUI::size_type::MATCH_PARENT;
		clickable   = true; // mesh orbit; texture/binary children handle their own input first

		if (auto tex = asset ? asset->get_ptr<TextureAsset>() : nullptr)
		{
			m_asset   = tex;
			m_preview = std::make_shared<resource_preview>();
			add_child(m_preview);
			if (auto t = tex->get_texture())
			{
				m_view = std::make_shared<HAL::Texture2DView>(t->texture_2d());
				m_preview->set_source(m_view, "asset");
			}
		}
		else if (auto bin = asset ? asset->get_ptr<BinaryAsset>() : nullptr)
		{
			auto text     = std::make_shared<GUI::Elements::MultiLineLabel>();
			text->docking = GUI::dock::FILL;
			text->text    = bin->get_data();
			add_child(text);
		}
		else if (auto font = asset ? asset->get_ptr<FontAsset>() : nullptr)
		{
			m_font = font;   // its font is registered with the text engine only while the asset lives

			auto samples     = std::make_shared<GUI::Elements::scroll_container>();
			samples->docking = GUI::dock::FILL;
			add_child(samples);

			for (auto& sample : font->samples())
			{
				auto line         = std::make_shared<GUI::Elements::label>();
				line->font        = font->get_font();
				line->font_size   = sample.size;
				line->text        = sample.text;
				line->docking     = GUI::dock::TOP;
				samples->add_child(line);
			}
		}
		else if (auto mesh = asset ? asset->get_ptr<MeshAsset>() : nullptr)
		{
			m_mesh_instance = mesh->create_instance();
			m_mesh_renderer = std::make_shared<SceneTextureRenderer>();

			m_mesh_img          = std::make_shared<GUI::Elements::image>();
			m_mesh_img->docking = GUI::dock::FILL;
			add_child(m_mesh_img);

			thinkable = true; // re-render each frame via the renderer's own graph
		}
		else if (auto material = asset ? asset->get_ptr<MaterialAsset>() : nullptr)
		{
			m_material      = material;
			m_mesh_renderer = std::make_shared<SceneTextureRenderer>();

			m_mesh_img          = std::make_shared<GUI::Elements::image>();
			m_mesh_img->docking = GUI::dock::FILL;
			add_child(m_mesh_img);

			thinkable = true; // material rendered on a test mesh, same as meshes
		}
	}

	bool on_mouse_action(mouse_action action, mouse_button button, vec2 pos) override
	{
		if (!m_mesh_renderer) return false;
		if (button == mouse_button::LEFT || button == mouse_button::RIGHT)
		{
			m_mesh_dragging = (action == mouse_action::DOWN);
			m_mesh_prev     = pos;
			set_movable(m_mesh_dragging);
			return true;
		}
		return false;
	}

	bool on_mouse_move(vec2 pos) override
	{
		if (m_mesh_renderer && m_mesh_dragging)
		{
			m_mesh_renderer->orbit((pos - m_mesh_prev) * 0.01f);
			m_mesh_prev = pos;
			return true;
		}
		return false;
	}

	bool on_wheel(mouse_wheel type, float value, vec2 pos) override
	{
		if (!m_mesh_renderer) return false;
		m_mesh_renderer->zoom(value);
		return true;
	}

	void think(float dt) override
	{
		if (!m_mesh_renderer || (!m_mesh_instance && !m_material)) return;

		if (m_material)
		{
			auto mat = m_material->get_ptr<materials::universal_material>();
			if (mat && !mat->show_scene_preview) return;

			// Share this preview's camera so MaterialPreviewSession's
			// per-node 3D thumbnails (main.cpp's node_preview_thumbnail)
			// match whatever angle the user last orbited/zoomed here,
			// instead of their own fixed 3/4 view.
			if (mat)
			{
				mat->preview_orbit = m_mesh_renderer->get_orbit();
				mat->preview_zoom  = m_mesh_renderer->get_zoom();
			}
		}

		// Size the render target to the widget; recreate it when the size changes
		// so the mesh follows window resizes instead of being stretched.
		ivec2 want = ivec2::max(ivec2(m_mesh_img->get_render_bounds().size), ivec2(64, 64));
		if (!m_mesh_target || ivec2(m_mesh_target->get_size().xy) != want)
		{
			m_mesh_target = std::make_shared<HAL::Texture>(RenderSystem::get().device(),
				HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, { want }, 1, 6,
					HAL::ResFlags::ShaderResource | HAL::ResFlags::RenderTarget | HAL::ResFlags::UnorderedAccess));
			m_mesh_img->texture.texture = m_mesh_target->texture_2d();
		}

		if (m_mesh_instance) m_mesh_renderer->draw(m_mesh_instance, m_mesh_target);
		else if (m_material) m_mesh_renderer->draw(m_material, m_mesh_target);
	}

	void generate(FrameGraph::Graph& graph) override
	{
		if (!m_view) return; // only the texture preview needs a GPU pass

		// The pass itself is declared in ui.prism (AssetPreview, [Multiple=16],
		// [Required] because it writes nothing graph-tracked) and its setup is
		// generated — claiming a slot here is the whole registration.
		graph.get_context<AssetPreviewContext>().renders.push_back(
			[this](Passes::Editor::AssetPreview::Context&, FrameGraph::FrameContext& ctx) { m_preview->render(&ctx); });
	}
};

GUI::base::ptr create_node_preview(std::shared_ptr<Asset> asset, FlowGraph::Node* node)
{
	return std::make_shared<node_preview_thumbnail>(asset, node);
}

GUI::base::ptr create_material_settings(materials::universal_material* material, ::FlowGraph::Graph* graph)
{
	return std::make_shared<material_settings_panel>(material, graph);
}

GUI::base::ptr create_asset_preview(std::shared_ptr<Asset> asset)
{
	return std::make_shared<asset_preview_content>(asset);
}
