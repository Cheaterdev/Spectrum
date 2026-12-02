import Graphics;
import GUI;
import HAL;


#include "Platform/Window.h"

import ppl;
import Core;
import FrameGraph;
import FrameGraphDebug;
import TextEngine;

using namespace FrameGraph;

using namespace HAL;

// Declared rather than pulled in via autogen/context_deps.h: that header
// includes <bitset>, and textually including a standard header in a TU that
// also imports HAL/Graphics reintroduces the std double-definition this
// codebase keeps running into. The function has global module attachment (it
// is declared in a global module fragment and defined in
// autogen/context_snapshot.cpp), so a plain declaration here matches it.
namespace FrameGraph { void update_context_dirty_mask(void* graph); }



class tick_timer
{
	std::chrono::time_point<std::chrono::system_clock> last_tick;

public:
	tick_timer() : last_tick(std::chrono::system_clock::now())
	{
	}

	double tick()
	{
		std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
		std::chrono::duration<double> elapsed_seconds = now - last_tick;
		last_tick = now;
		return elapsed_seconds.count();
	}
};

class count_meter
{
	double time = 0;
	tick_timer t;
	unsigned int ticks = 0;

	double average = 0;

public:
	bool tick()
	{
		time += t.tick();
		ticks++;

		if (time > 1)
		{
			average = ticks / time;
			ticks = 0;
			time = 0;
			return true;
		}

		return false;
	}

	float get()
	{
		return (float)average;
	}
};

class triangle_drawer : public GUI::Elements::image, public GraphGenerator, VariableContext
{
	stencil_renderer::ptr stenciler;

	GUI::Elements::label::ptr info;

	size_t time = 0;

	struct EyeData : public Events::prop_handler
	{
		using ptr = std::shared_ptr<EyeData>;
		first_person_camera cam;


		explicit EyeData(HAL::RootSignature::ptr sig)
		{}
	};

public:
	first_person_camera cam;
	debug_view::ptr debug_window;

	using ptr = std::shared_ptr<triangle_drawer>;
	//	PostProcessGraph::ptr render_graph;

	Variable<bool> downsampled = { true, "downsampled", this };

	GUI::Elements::circle_selector::ptr sun_direction_circle;
	Variable<bool> auto_rotate_sun = { false, "Auto rotate sun", this };

	float sun_rotation_angle = 0;
	static constexpr float sun_rotation_speed = 0.2f; // radians/sec

	int visible_count;

	Scene::ptr scene;
	float draw_time;
	MeshAssetInstance::ptr instance;

	// The scene frame itself (pipeline, VSM, sky, GI, scene renderers); this
	// widget adds the editor around it: camera input, gizmos, debug view.
	std::unique_ptr<SceneFrameRenderer> renderer;

		 ~triangle_drawer()
		 {
			 RenderSystem::get().device().wait_idle();
		 }
		triangle_drawer() : VariableContext(L"triangle_drawer")
	{
		// Pushed for the rest of this constructor: any VariableContext-derived
		// object constructed from here on (the scene renderer, stenciler, ...)
		// nests under "triangle_drawer" instead of landing as a flat sibling of
		// it under global.
		VariableContext::Scope self_scope(*this);

		texture.mul_color = { 1, 1, 1, 0 };
		texture.add_color = { 0, 0, 0, 1 };
		texture.linear_source = true;


		auto t = CounterManager::get().start_count<triangle_drawer>();
		thinkable = true;
		clickable = true;

		scene.reset(new Scene());
		scene->name = L"Scene";

		renderer = std::make_unique<SceneFrameRenderer>(scene);

		cam.position = vec3(0, 0, 0);

		stenciler.reset(new stencil_renderer(renderer->pipeline()));
		stenciler->player_cam = &cam;
		stenciler->scene = scene;
		base::add_child(stenciler);

		// Its own window (GraphRender puts it in the right dock), not a child of
		// this viewport; it only borrows this pipeline, scene and camera. It
		// records the draws of the renderer the Scene pass draws the GBuffer with.
		debug_window = std::make_shared<debug_view>(renderer->pipeline());
		debug_window->scene    = scene;
		debug_window->main_cam = &cam;
		renderer->main_view_mesh_renderer()->capture = debug_window->capture;


		info.reset(new GUI::Elements::label);
		info->docking = GUI::dock::TOP;
		info->x_type = GUI::pos_x_type::LEFT;
		info->magnet_text = FW1_LEFT;
		base::add_child(info);

		base::ptr props(new base);
		props->docking = GUI::dock::FILL;
		props->x_type = GUI::pos_x_type::LEFT;
		props->y_type = GUI::pos_y_type::TOP;
		props->width_size = GUI::size_type::MATCH_CHILDREN;
		props->height_size = GUI::size_type::MATCH_CHILDREN;
		base::add_child(props);



		sun_direction_circle.reset(new GUI::Elements::circle_selector);
		sun_direction_circle->docking = GUI::dock::FILL;
		sun_direction_circle->x_type = GUI::pos_x_type::RIGHT;
		sun_direction_circle->y_type = GUI::pos_y_type::TOP;


		base::add_child(sun_direction_circle);
		//	lighting = std::make_shared<LightingNode>();

		sun_direction_circle->on_change.register_handler(this, [this](const float2& value)
			{
				float2 v = value;
				float3 dir = { 0.001 + v.x, sqrt(1.001 - v.length_squared()), -v.y };
				renderer->set_sun_direction(dir);
			});

		sun_direction_circle->set_value({ 1, 0 });

		// auto_rotate_sun and VSM's toggles are Variable<bool>s now -- they show
		// up automatically in the Properties debug panel (Properties -> triangle_drawer
		// / VSM) instead of needing a hand-wired check_box_text row here per toggle.

		MeshAsset::ptr asset_ptr = EngineAssets::material_tester.get_asset();


		auto make_material = [](float3 color, float roughness, float metallic)
			{
				MaterialGraph::ptr graph(new MaterialGraph);


				{
					auto value_node = std::make_shared<VectorNode>(vec4(color, 1));
					graph->register_node(value_node);
					value_node->get_output(0)->link(graph->get_base_color());
				}


				{
					auto value_node = std::make_shared<ScalarNode>(roughness);
					graph->register_node(value_node);
					value_node->get_output(0)->link(graph->get_roughness());
				}

				{
					auto value_node = std::make_shared<ScalarNode>(metallic);
					graph->register_node(value_node);
					value_node->get_output(0)->link(graph->get_mettalic());
				}


				auto m = (new materials::universal_material(graph));
				//m->generate_material();
				m->register_new();
				return m->get_ptr<MaterialAsset>();
			};


		//	auto base_mat = make_material({ 1,1,1 }, 1, 0);

		int count = -1;
		float distance = 5;
		for (int i = 0; i <= count; i++)
			for (int j = 0; j <= count; j++)
			{
				MeshAssetInstance::ptr instance(new MeshAssetInstance(asset_ptr));
				//	instance->override_material(0, base_mat);
				//	instance->override_material(1, make_material({ 1,0,0 }, float(i) / count, float(j) / count));

				instance->local_transform[3] = {
					i * distance - count * distance / 2, 0, j * distance - count * distance / 2, 1
				};

				scene->add_child(instance);
			}

		{
			MeshAsset::ptr ruins_ptr = EngineAssets::plane.get_asset();


			if (ruins_ptr)
			{
				MeshAssetInstance::ptr instance(new MeshAssetInstance(ruins_ptr));
				//	instance->local_transform = mat4x4::translation({ 0,3.8,0 });
				scene->add_child(instance);
			}
		}


		{
			MeshAsset::ptr ruins_ptr = nullptr; // AssetManager::get().find_by_name<MeshAsset>(L"cubes.obj");


			if (ruins_ptr)
			{
				MeshAssetInstance::ptr instance(new MeshAssetInstance(ruins_ptr));
				//	instance->local_transform=mat4x4::translation({ 0,3.8,0 });
				scene->add_child(instance);
			}
		}
	}

	float scale_speed = 0;
	vec2 wheel_pos;

	bool on_wheel(mouse_wheel type, float value, vec2 pos) override
	{
		scale_speed += value * 0.1f;
		wheel_pos = pos;
		return true;
	}

	void think(float dt) override
	{
		//	if (!g_buffer.size.has_value())
		//	return;

		scene->update_transforms();

		if (auto_rotate_sun)
		{
			sun_rotation_angle += dt * sun_rotation_speed;
			// set_value() fires the same on_change handler a manual drag
			// would -- keeps the widget's own visual position in sync too.
			sun_direction_circle->set_value(float2(cos(sun_rotation_angle), sin(sun_rotation_angle)) * 0.99f);
		}

		auto min = scene->get_min();
		auto max = scene->get_max();


		auto points = cam.get_points(min, max);
		auto bounds = points.get_bounds_in(cam.get_view());

		//cam.set_projection_params(std::max(1.0f, bounds.znear - 1), bounds.zfar + 1);
		cam.set_projection_params(1, 1500);

		// Camera only responds to keyboard while the viewport is focused; drop any
		// held movement otherwise so it can't drift after focus is lost.
		if (!stenciler->is_focused())
		{
			cam.move_input = { 0, 0, 0 };
			cam.fast_move  = false;
		}

		cam.frame_move(dt);
	}

	Graph* last_graph = nullptr;
	tick_timer my_timer;
	ResourceAllocInfo* debug_tex_handle = nullptr;

	void generate(Graph& graph) override
	{
		PROFILE(L"triangle_drawer");
		last_graph = &graph;

		SceneFrameParams params;
		params.cam         = &cam;
		params.dt          = (float)my_timer.tick();
		params.output_size = ivec2::max(ivec2(get_render_bounds().size), ivec2(64, 64));
		params.upscale     = downsampled;
		renderer->begin_frame(graph, params);

		// The editor's own per-frame work: it must see this frame's selectors
		// and run before the passes are added (end_frame).
		stenciler->update_frame(graph);
		debug_window->lod_threshold = renderer->lod_threshold();
		// After begin_frame's camera update: draws this frame's main-camera frustum.
		debug_window->update_frame(graph);

		renderer->end_frame(graph);
	}

	void draw(base::Context& t) override
	{
		auto saved_srv = texture.texture.texture2D;
		if (t.result_texture_srv) texture.texture.texture2D = t.result_texture_srv;
		image::draw(t);
		texture.texture.texture2D = saved_srv;
	}


	void on_bounds_changed(const rect& r) override
	{
		base::on_bounds_changed(r);
		if (r.w <= 64 || r.h <= 64) return;
		ivec2 size = r.size;
		cam.set_projection_params(Math::pi / 4, float(r.w) / r.h, 1, 1500);
	}
};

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
	::FlowGraph::graph*              m_graph;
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
	material_settings_panel(materials::universal_material* material, ::FlowGraph::graph* graph)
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
					HAL::ResourceDesc::Tex2D(HAL::Format::R8G8B8A8_UNORM, { want }, 1, 6,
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

// This frame's asset previews that want a GPU pass, one per claimed
// Passes::Editor::AssetPreview instance slot (ui.prism). asset_preview_content::generate()
// appends during create_graph; setup_graph drains the list into the pipeline's
// render_funcs just before add_passes, which then registers exactly the filled
// slots.
//
// A graph context rather than a global: preview widgets only ever drive the UI
// graph, and a context is already per-Graph. Not on GUI::UIContext (where
// pre_draw_infos lives) because resource_preview is a FrameGraphDebug type,
// which is above module GUI.
struct AssetPreviewContext
{
	std::vector<Passes::Editor::AssetPreview::render_func_type> renders;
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
				HAL::ResourceDesc::Tex2D(HAL::Format::R8G8B8A8_UNORM, { want }, 1, 6,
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

UINT64 frame_counter = 0;



class FrameFlowGraph : public ::FlowGraph::graph
{};

class PassNode : public::FlowGraph::Node, public GUI::Elements::FlowGraph::VisualGraph
{
	Graph& graph;
	std::wstring_view pass_name;

public:
	PassNode(Graph& graph, std::wstring_view pass_name) : graph(graph), pass_name(pass_name)
	{}

	void operator()(::FlowGraph::GraphContext*) override
	{}

	GUI::base::ptr create_editor_window() override
	{
		GUI::Elements::image::ptr img(new GUI::Elements::image);
		img->texture = Skin::get().Shadow;
		img->padding = img->texture.padding;
		img->size = { 256, 256 };
		img->width_size = GUI::size_type::FIXED;
		img->height_size = GUI::size_type::FIXED;
		return img;
	}
};
namespace GUI
{


}


// Floating panel (shadow + dark background), styled like the FlowGraph canvas
// toolbar. Used to overlay the viewport with the debug-view selector.
class debug_toolbar_panel : public GUI::base
{
public:
	debug_toolbar_panel()
	{
		// The combo boxes cover all but the 4 px padding, so they go glass too.
		add_effect<GUI::BackdropBlur>().glass_children = true;
		add_effect<GUI::Shadow>();
	}

	void draw(GUI::base::Context& c) override
	{
		// Translucent over the blurred backdrop, so it reads as frosted glass.
		GUI::Texture bg = Skin::get().FlowWindow.Inactive;
		bg.mul_color = float4(22, 28, 38, backdrop_active(c) ? 150 : 255) / 255.0f;
		c.renderer->draw(c, bg, get_render_bounds());
	}
};

class GraphRender : public Window, public GUI::user_interface
{
	HAL::SwapChain::ptr swap_chain;

	// The UI pipelines are built for an FP16 scRGB target. When the surface is 8-bit (Vulkan on a display that
	// offers no FP16 surface format) the frame renders into this FP16 target instead, and present_target()
	// copies it into the swapchain through the CopyTexture pipeline, whose shader gamma-encodes for UNORM targets
	// (so the swapchain must not be an _SRGB format, which would encode a second time).
	std::shared_ptr<HAL::TextureResource> ui_target;

	std::shared_ptr<HAL::TextureResource> frame_target()
	{
		auto frame = swap_chain->get_current_frame();
		const auto& desc = frame->get_desc().as_texture();
		if (desc.Format == HAL::Format::R16G16B16A16_FLOAT)
		{
			ui_target.reset();
			return frame;
		}

		if (!ui_target || ui_target->get_desc().as_texture().Dimensions.x != desc.Dimensions.x
		               || ui_target->get_desc().as_texture().Dimensions.y != desc.Dimensions.y)
		{
			ui_target = std::make_shared<HAL::TextureResource>(RenderSystem::get().device(),
				HAL::ResourceDesc::Tex2D(HAL::Format::R16G16B16A16_FLOAT, { (uint)desc.Dimensions.x, (uint)desc.Dimensions.y }, 1, 1,
					HAL::ResFlags::RenderTarget | HAL::ResFlags::ShaderResource),
				HAL::HeapType::DEFAULT);
		}
		return ui_target;
	}

	void copy_ui_target_to_swapchain()
	{
		if (!ui_target)
			return;

		auto& device = RenderSystem::get().device();
		auto target = swap_chain->get_current_frame();

		auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
		list->begin(L"ui_target_to_swapchain");
		auto& gfx = list->get_graphics();

		HAL::Texture2DView src_view(ui_target, *list);
		HAL::Texture2DView sc_view(target, *list);
		HAL::Format sc_format = target->get_desc().as_texture().Format;

		gfx.set_pipeline<PSOS::Utility::CopyTexture>(PSOS::Utility::CopyTexture::Format(sc_format));
		gfx.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);
		gfx.set_viewport(sc_view.get_viewport());
		gfx.set_scissor(sc_view.get_scissor());

		Slots::Utility::CopyTexture copy;
		copy.GetSrcTex() = src_view.texture2D;
		gfx.set(copy);

		RT::Frame::SingleColor rt;
		rt.GetColor() = sc_view.renderTarget;
		gfx.set_rtv(rt);
		gfx.draw(4);

		list->execute();
	}

	// Opens a file in a Code editor tab; see where it is assigned (menu setup).
	std::function<void(std::string file_name, int line, int column)> open_code_editor;

	// The application's actions, defined once (the File commands so far); the ribbon shows
	// them and their shortcuts work through its key hook.
	GUI::command_registry commands;

	tick_timer main_timer;
	ivec2 new_size;

	// Lock-step resize: on_resize() (WM_SIZE, message thread) publishes the size and waits
	// until render() (thread pool) has presented a frame made at it, so the window and the
	// picture change together instead of the picture lagging a few frames behind.
	std::mutex resize_mutex;
	std::condition_variable resize_cv;
	uint64_t resize_requested = 0;
	uint64_t resize_presented = 0;

	std::future<void> task_future;
	std::future<void> task_end;
	std::promise<void> promise_end;

	Graph graph;
	bool alive = false;
	count_meter fps;

	GUI::Elements::label::ptr label_fps;
	GUI::Elements::label::ptr label_tiles;
	GUI::Elements::label::ptr label_graph_cache;
	GUI::Elements::label::ptr instance_info;

	GUI::Elements::stat_graph::ptr graph_fps;
	GUI::Elements::stat_graph::ptr graph_frametime;
	GUI::Elements::stat_graph::ptr graph_vram;
	GUI::Elements::stat_graph::ptr graph_upload;
	GUI::Elements::stat_graph::ptr graph_readback;

	// The Quanta tab: what the page streamer did (Quanta::Residency::stats()).
	GUI::Elements::stat_graph::ptr graph_quanta_loaded;
	GUI::Elements::stat_graph::ptr graph_quanta_requests;
	GUI::Elements::stat_graph::ptr graph_quanta_evicted;
	GUI::Elements::stat_graph::ptr graph_quanta_in_flight;
	GUI::Elements::stat_graph::ptr graph_quanta_pool_used;

	// The Textures tab: the same for the texture tile streamer (TextureStreaming::Manager::stats()).
	GUI::Elements::stat_graph::ptr graph_texture_loaded;
	GUI::Elements::stat_graph::ptr graph_texture_requests;
	GUI::Elements::stat_graph::ptr graph_texture_evicted;
	GUI::Elements::stat_graph::ptr graph_texture_in_flight;
	GUI::Elements::stat_graph::ptr graph_texture_pool_used;

	std::shared_ptr<triangle_drawer> drawer;
	std::shared_ptr<triangle_drawer> drawer2;
	std::shared_ptr<FrameFlowGraph> frameFlowGraph;
	GUI::base::ptr area;


	size_t graph_usage = 0;
		Pipelines::UI::UIPipeline pipeline;
public:
	void on_destroy() override
	{

		Application::get().shutdown();
	}

	// TEMP-DEBUG: bypass the frame graph and look at what the oversized swapchain
	// presents. The whole backbuffer is cleared magenta, then a green quad is drawn
	// with viewport/scissor = the visible size. If SetSourceSize is honoured the
	// window is all green; if the whole texture is shown stretched, the green is
	// only the top-left (visible/capacity) part of the window.
	// (A clear can't be restricted by scissor/viewport in D3D12, only by pRects,
	// hence the draw.)
	static constexpr bool kBackbufferTest = false;
	std::shared_ptr<HAL::TextureResource> bb_test_src, bb_test_src2;

	void backbuffer_test()
	{
		auto& device = RenderSystem::get().device();
		auto target = swap_chain->get_current_frame();
		const ivec2 vis = swap_chain->get_size();

		if (!bb_test_src)
			bb_test_src = std::make_shared<HAL::TextureResource>(device,
				HAL::ResourceDesc::Tex2D(HAL::Format::R8G8B8A8_UNORM, { 4, 4 }, 1, 1, HAL::ResFlags::RenderTarget | HAL::ResFlags::ShaderResource),
				HAL::HeapType::DEFAULT);

		auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
		list->begin(L"backbuffer_test");
		auto& gfx = list->get_graphics();

		HAL::Texture2DView src_view(bb_test_src, *list);
		HAL::Texture2DView sc_view(target, *list);

		{	// whole backbuffer -> magenta
			RT::Frame::SingleColor rt;
			rt.GetColor() = sc_view.renderTarget;
			gfx.set_rtv(rt, HAL::RTOptions::Default | HAL::RTOptions::ClearColor, std::nullopt, std::nullopt, vec4(1, 0, 1, 1));
		}
		{	// 4x4 source -> green
			RT::Frame::SingleColor rt;
			rt.GetColor() = src_view.renderTarget;
			gfx.set_rtv(rt, HAL::RTOptions::Default | HAL::RTOptions::ClearColor, std::nullopt, std::nullopt, vec4(0, 1, 0, 1));
		}
		if (!bb_test_src2)
			bb_test_src2 = std::make_shared<HAL::TextureResource>(device,
				HAL::ResourceDesc::Tex2D(HAL::Format::R8G8B8A8_UNORM, { 4, 4 }, 1, 1, HAL::ResFlags::RenderTarget | HAL::ResFlags::ShaderResource),
				HAL::HeapType::DEFAULT);
		HAL::Texture2DView src2_view(bb_test_src2, *list);
		{	// 4x4 source #2 -> magenta (for the border)
			RT::Frame::SingleColor rt;
			rt.GetColor() = src2_view.renderTarget;
			gfx.set_rtv(rt, HAL::RTOptions::Default | HAL::RTOptions::ClearColor, std::nullopt, std::nullopt, vec4(1, 0, 1, 1));
		}
		{	// green quad over the visible rect only
			RT::Frame::SingleColor rt;
			rt.GetColor() = sc_view.renderTarget;
			gfx.set_rtv(rt);	// sets viewport+scissor to the whole texture: override below

			HAL::Format sc_format = target->get_desc().as_texture().Format;
			gfx.set_pipeline<PSOS::Utility::CopyTexture>(PSOS::Utility::CopyTexture::Format(sc_format));
			gfx.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);

			std::vector<HAL::Viewport> vps(1);
			vps[0].size   = uint2(vis.x, vis.y);
			vps[0].pos    = { 0, 0 };
			vps[0].depths = { 0, 1 };
			gfx.set_viewports(vps);
			gfx.set_scissors(sizer_long{ 0, 0, vis.x, vis.y });

			Slots::Utility::CopyTexture copy;
			copy.GetSrcTex() = src_view.texture2D;
			gfx.set(copy);
			gfx.draw(4);

			// 8 px magenta border on the four edges of the visible rect: visible at the
			// window edges only if the swapchain shows the buffer 1:1 from the top-left.
			copy.GetSrcTex() = src2_view.texture2D;
			gfx.set(copy);
			const int b = 8;
			const sizer_long edges[4] = {
				{ 0, 0, vis.x, b }, { 0, vis.y - b, vis.x, vis.y },
				{ 0, 0, b, vis.y }, { vis.x - b, 0, vis.x, vis.y } };
			for (const auto& e : edges)
			{
				gfx.set_scissors(e);
				gfx.draw(4);
			}
		}

		list->execute_and_wait();
		swap_chain->present();
	}

	virtual void render()
	{
		PROFILE(L"render");
		// One snapshot per frame: the swapchain size and the UI layout size must agree.
		ivec2 frame_size;
		uint64_t frame_gen;
		{
			std::lock_guard<std::mutex> lock(resize_mutex);
			frame_size = new_size;
			frame_gen = resize_requested;
		}
		using tclk = std::chrono::steady_clock;	// TEMP-DEBUG timers (see resize_debug.temp below)
		const auto tp0 = tclk::now();
		auto tp_resize = tp0, tp_async = tp0, tp_ui = tp0, tp_wait = tp0, tp_graph = tp0;
		auto tp_g_setup = tp0, tp_g_compile = tp0, tp_g_render = tp0;
		bool g_replayed = false;
		if (swap_chain) { swap_chain->resize(frame_size); swap_chain->trim_if_idle(); }
		tp_resize = tclk::now();

		{
			std::lock_guard<std::mutex> g(m);

//			if (GetAsyncKeyState('R'))
//			{
//				RenderSystem::get().device().get_queue(HAL::CommandListType::DIRECT)->signal_and_wait();
//				//	RenderSystem::get().device().get_queue(HAL::CommandListType::COMPUTE)->signal_and_wait();
//				//	RenderSystem::get().device().get_queue(HAL::CommandListType::COPY)->signal_and_wait();
//
//				//   AssetManager::get().reload_resources();
//				HAL::pixel_shader::reload_all();
//				HAL::vertex_shader::reload_all();
//				HAL::geometry_shader::reload_all();
//				HAL::hull_shader::reload_all();
//				HAL::domain_shader::reload_all();
//				HAL::compute_shader::reload_all();
//				HAL::library_shader::reload_all();
//				HAL::mesh_shader::reload_all();
//				HAL::amplification_shader::reload_all();
//
////				HAL::Texture::reload_all();
//			}

			auto f_gc = thread_pool::get().enqueue(TaskOptions{ TaskPriority::HIGH }, []()
			{
				PROFILE(L"GarbageCollect");
				RenderSystem::get().device().get_heap_factory().GarbageCollect();
			});

			Profiler::get().on_frame(frame_counter++);
			

			GUI::user_interface::size = frame_size;
			if (fps.tick())
			{
				size_t total = 0;
				//for (auto& h : HAL::DescriptorHeapManager::get().heaps)
				//{
				//	if (h)
				//	{
				//		total += h->used_size();
				//	}
				//}


				size_t total_gpu = 0;


				label_fps->text = std::to_string(fps.get()) + " " + std::to_string(RenderSystem::get().device().get_vram()) + " "
					+ std::to_string(total) + " " + std::to_string(total_gpu) + " " + std::to_string(graph_usage);
			}

			float frame_dt = (float)main_timer.tick();

			// fire independent work onto thread pool
			auto f_asset = thread_pool::get().enqueue(TaskOptions{ TaskPriority::HIGH }, []()
			{
				PROFILE(L"AssetManager");
				AssetManager::get().tact();
			});

			auto f_rtx = thread_pool::get().enqueue(TaskOptions{ TaskPriority::HIGH }, []()
			{
				PROFILE(L"RTX update");
				// RTX::get() lazily constructs the singleton, which builds the DXR state object.
				if (RenderSystem::get().device().is_rtx_supported())
					RTX::get().update();
			});

			auto f_times = thread_pool::get().enqueue(TaskOptions{ TaskPriority::HIGH }, [this, frame_dt]()
			{
				PROFILE(L"push_times");
				auto& dev = RenderSystem::get().device();
				if (graph_fps)       graph_fps->push(1.0f / frame_dt, frame_dt);
				if (graph_frametime) graph_frametime->push(frame_dt * 1000.0f, frame_dt);

				static float vram_accum = 0.0f;
				static size_t vram_cached = 0;
				vram_accum += frame_dt;
				if (vram_accum >= 1.0f) { vram_accum = 0.0f; vram_cached = dev.get_vram(); }
				if (graph_vram)      graph_vram->push((float)vram_cached, frame_dt);

				if (graph_upload)    graph_upload->push((float)dev.get_upload_heap(), frame_dt);
				if (graph_readback)  graph_readback->push((float)dev.get_readback_heap(), frame_dt);

					// Not get() first: that would build the residency (and its buffers) just for the graphs.
					if (graph_quanta_loaded && Quanta::Residency::is_good())
					{
						static uint64_t previous_loads = 0, previous_evictions = 0;
						const Quanta::StreamStats s = Quanta::Residency::get().stats();
						graph_quanta_loaded->push((float)(s.loads - previous_loads), frame_dt);
						graph_quanta_evicted->push((float)(s.evictions - previous_evictions), frame_dt);
						graph_quanta_requests->push((float)s.wanted, frame_dt);
						graph_quanta_in_flight->push((float)s.loading_pages, frame_dt);
						graph_quanta_pool_used->push((float)(s.pool_pages - s.free_pages), frame_dt);

						previous_loads = s.loads;
						previous_evictions = s.evictions;
					}

					if (graph_texture_loaded && TextureStreaming::Manager::is_good())
					{
						static uint64_t previous_loads = 0, previous_evictions = 0;
						const Streaming::Stats s = TextureStreaming::Manager::get().stats();

						graph_texture_loaded->push((float)(s.loads - previous_loads), frame_dt);
						graph_texture_evicted->push((float)(s.evictions - previous_evictions), frame_dt);
						graph_texture_requests->push((float)s.wanted, frame_dt);
						graph_texture_in_flight->push((float)s.loading_pages, frame_dt);
						graph_texture_pool_used->push((float)(s.pool_pages - s.free_pages), frame_dt);

						previous_loads = s.loads;
						previous_evictions = s.evictions;
					}
			});

			
			// wait for all three before setup_graph
			{ PROFILE(L"async_wait"); f_asset.wait(); f_rtx.wait(); f_times.wait();  f_gc.wait(); }
			tp_async = tclk::now();
		   	process_ui(frame_dt);

			tp_ui = tclk::now();
			swap_chain->wait_for_free();
			tp_wait = tclk::now();

			if constexpr (kBackbufferTest)
				backbuffer_test();	// TEMP-DEBUG
			if (!kBackbufferTest) {	// TEMP-DEBUG: closed right before the present below

			{
				static float display_poll = 0.0f;
				display_poll += frame_dt;
				if (display_poll >= 0.5f)
				{
					display_poll = 0.0f;
					swap_chain->refresh_display_info();
				}
				const auto& info = swap_chain->get_display_info();
				auto& display = graph.get_context<Table::UI::DisplayState>();
				display.hdr            = info.hdr;
				display.max_nits       = info.max_nits;
				display.sdr_white_nits = info.sdr_white_nits;
			}

			PROFILE(L"CPU FRAME");
			setup_graph();

			{
				PROFILE(L"add_passes");

				// Hand this frame's asset previews (collected in create_graph)
				// to AssetPreview's instance slots. Every slot is rewritten,
				// including the empty tail: add_passes registers only the
				// filled ones, and a slot left from last frame would capture a
				// widget that may since have been destroyed. More live
				// previews than MaxCount silently drops the excess.
				{
					auto& previews = graph.get_context<AssetPreviewContext>().renders;
					for (uint32_t i = 0; i < Passes::Editor::AssetPreview::MaxCount; ++i)
						pipeline.assetPreview.render_funcs[i] =
							i < previews.size() ? previews[i] : Passes::Editor::AssetPreview::render_func_type{};
				}

				graph.get_context<GUI::UIContext>().target_size = swap_chain->get_size();
				pipeline.add_passes(graph);

			}

			// Register the swapchain as a passed resource only after all passes
			// exist: max_passes (used to pre-size per-state append storage) is
			// captured from passes.size() at resource-creation time.
			{
				auto frame = swap_chain->get_current_frame();
				auto render_target = frame_target();
				graph.builder.pass_texture(FrameGraph::ResourceID::swapchain, render_target,
					render_target == frame ? swap_chain->get_fence() : HAL::FenceWaiter{}, ResourceFlags::Required);
			}

			// This pipeline's [PreSetup] passes' real side effects (PreScene's
			// raytrace_scene->new_frame(), NRD_REBLUR_Execute's ensure_pools(),
			// CubeSky's sun-direction diff) run here, unconditionally, before
			// any pass's own setup() -- see pass_defaults.h's own comment on
			// the option.
			pipeline.run_pre_setups(graph);

			// Snapshots every context field and diffs it against last frame, so
			// a pass whose condition inputs are unchanged can reuse its previous
			// SetupResult (autogen/context_deps.h). Must run after
			// run_pre_setups() -- [PreSetup] hooks write context fields -- and
			// before setup() reads the mask.
			FrameGraph::update_context_dirty_mask(&graph);

			// Contexts are frozen from here: every setup_func is generated and
			// only reads Table:: contexts, and run_pre_setups() above was the
			// last thing that could write one. So the graph this frame will
			// build is fully determined now, which is what makes the key
			// computable before setup() rather than partway through it.
			const uint64_t graph_key = graph.compute_graph_key();

			// Replay a stored plan when one matches, otherwise derive the graph
			// and record it. LoadGraph is what removes the serial per-pass
			// declare loop; it is gated until validation says the key is sound.
			const bool replayed = graph.use_graph_plan && graph.LoadGraph(graph_key);
			label_graph_cache->text = replayed ? "Graph: cached" : "Graph: live";
			if (!replayed)
			{
				graph.setup();
				graph.DumpGraph(graph_key);
			}
			else if (graph.validate_graph_plan)
			{
				// Round-trip check: re-dumping the state LoadGraph just restored
				// must reproduce the very plan it came from. DumpGraph compares
				// against the stored entry and counts any difference, so a replay
				// that restored something wrong shows up as a mismatch instead of
				// as a corrupted barrier several hundred frames later.
				graph.DumpGraph(graph_key);
			}

			tp_g_setup = tclk::now();
			graph.compile(swap_chain->m_frameIndex);
				  if (!replayed)	   	graph.DumpGraph(graph_key);
			tp_g_compile = tclk::now();
			graph.render();
			tp_g_render = tclk::now();

			auto fence = graph.commit_command_lists();
			copy_ui_target_to_swapchain();
			tp_graph = tclk::now();
			g_replayed = replayed;

			{
				PROFILE(L"reset");
				graph.reset();
			}

			} // TEMP-DEBUG: end of `if (!kBackbufferTest)`

			if (frame_counter <= 5)
				Log::get() << "[Render] calling present frame " << frame_counter << Log::endl;
			static uint64_t prev_present_gen = 0;
			swap_chain->present_immediate = true;	// TEMP-DEBUG: no-vsync test (was: frame_gen != prev_present_gen)
			prev_present_gen = frame_gen;
			if (!kBackbufferTest)	// TEMP-DEBUG: backbuffer_test() presents itself
			swap_chain->present();
			if (frame_counter <= 5)
				Log::get() << "[Render] present returned frame " << frame_counter << Log::endl;

			{
				std::lock_guard<std::mutex> lock(resize_mutex);
				resize_presented = frame_gen;
			}
			resize_cv.notify_all();

			{	// TEMP-DEBUG: where a frame made for a new window size spends its time
				static uint64_t logged_gen = 0;
				if (frame_gen != logged_gen)
				{
					logged_gen = frame_gen;
					const auto tp_end = tclk::now();
					auto ms = [](tclk::time_point a, tclk::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
					FILE* f = nullptr;
					if (fopen_s(&f, "resize_debug.temp", "a") == 0 && f)
					{
						fprintf(f, "frame for gen %llu (%dx%d): swapchain_resize %.1f, async_wait %.1f, process_ui %.1f, wait_for_free %.1f, [add_passes+setup %.1f (%s), compile %.1f, render %.1f, commit %.1f], reset+present %.1f, total %.1f ms\n",
							(unsigned long long)frame_gen, frame_size.x, frame_size.y,
							ms(tp0, tp_resize), ms(tp_resize, tp_async), ms(tp_async, tp_ui), ms(tp_ui, tp_wait),
							ms(tp_wait, tp_g_setup), g_replayed ? "cached" : "live", ms(tp_g_setup, tp_g_compile), ms(tp_g_compile, tp_g_render), ms(tp_g_render, tp_graph),
							ms(tp_graph, tp_end), ms(tp0, tp_end));
						RECT rc_now = {};
						GetClientRect(get_hwnd(), &rc_now);
						const int cw = rc_now.right - rc_now.left, ch = rc_now.bottom - rc_now.top;
						fprintf(f, "   window client right after present: %dx%d  (frame was %dx%d, %s)\n", cw, ch, frame_size.x, frame_size.y,
							(cw == frame_size.x && ch == frame_size.y) ? "match" : "STALE: window already bigger/smaller");
						fclose(f);
					}
				}
			}
		}


		if (alive)
		{

			task_future = thread_pool::get().enqueue(TaskOptions{ TaskPriority::HIGH }, [this]()
				{
					render();
				});
		}
		else
		{

			promise_end.set_value();
		}
	}


	void setup_graph()
	{
		PROFILE(L"setup_graph");
		graph.start_new_frame();

		// Rebuilt from scratch every frame by the widget tree below: a context
		// outlives the frame, so a preview window closed since the last one
		// would otherwise leave behind a callback capturing its destroyed
		// `this` for add_passes to register.
		graph.get_context<AssetPreviewContext>().renders.clear();

		{
			PROFILE(L"create_graph");
			create_graph(graph);
		}

		static bool gen = false;

		if (!gen && GetAsyncKeyState('N'))
		{
			{
				//	GUI::Elements::Debug::TimerWatcher::ptr t(new GUI::Elements::Debug::TimerWatcher());
				//	t->init(&Profiler::get());
				//	dock->get_tabs()->add_page("Profiler", t);

				//	GUI::Elements::Debug::TimeGraph::ptr t2(new GUI::Elements::Debug::TimeGraph());



				//docker->get_tabs()->add_button(GUI::Elements::FlowGraph::manager::get().add_graph(frameFlowGraph));
			}


			gen = true;
			frameFlowGraph->clear();

			struct res_stage
			{};
			std::map<ResourceAllocInfo*, ::FlowGraph::parameter::ptr> resource_stages;
			std::map<Pass*, float> pass_positions;
			std::map<CommandListType, float> list_positions;


			for (auto& chain : graph.builder.alloc_resources)
			{
				if (chain.empty()) continue;
				auto& info = chain.active();
				if (info.passed)
				{
					auto input = frameFlowGraph->register_input(info.name());
					resource_stages[&info] = input;
				}
			}
			uint offset = 0;
			for (auto pass : graph.builder.enabled_passes)
			{
				if (!pass->enabled)
					continue;

				auto node = std::make_shared<PassNode>(graph, pass->name.ptr);
				node->name = convert(std::wstring(pass->name.ptr)) + " " + std::to_string(pass->id);

				CommandListType pass_type = check(pass->flags & PassFlags::Compute)
					? CommandListType::COMPUTE
					: CommandListType::DIRECT;
				if (!pass->enabled)
				{
					node->color = float4(1, 0, 0, 1);
				}

				if (check(pass->flags & PassFlags::Required))
				{
					node->color = float4(1, 1, 0, 1);
				}

				float my_pos = list_positions[pass_type];

				for (auto& sync_pass : pass->sync_state.values)
				{
					if (!sync_pass) continue;
					my_pos = std::max(my_pos, pass_positions[const_cast<Pass*>(sync_pass)]);
				}

				node->pos = { my_pos + 800, check(pass->flags & PassFlags::Compute) * 500 };


				pass_positions[pass] = node->pos.x;
				list_positions[pass_type] = node->pos.x;

				frameFlowGraph->register_node(node);
				offset = std::max(offset, uint(node->pos.x));

				for (auto& [version, resource_flags] : pass->used.resources)
				{
					auto* info = graph.builder.get(version);
					if (!info) continue;

					if (!FrameGraph::UsedResources::contains(pass->used.resource_creations, version))
					{
						auto input = node->register_input(info->name());
						auto prev = resource_stages[info];

						if (prev)
						{
							prev->link(input);
						}

						if (check(resource_flags & FrameGraph::WRITEABLE_FLAGS))
						{
							auto output = node->register_output(info->name());
							resource_stages[info] = output;
						}
					}
				}


				for (auto& [version, resource_flags] : pass->used.resources)
				{
					auto* info = graph.builder.get(version);
					if (!info) continue;

					if (FrameGraph::UsedResources::contains(pass->used.resource_creations, version))
					{
						auto output = node->register_output(info->name());
						resource_stages[info] = output;
					}
				}
			}


			for (auto& chain : graph.builder.alloc_resources)
			{
				if (chain.empty()) continue;
				auto& info = chain.active();
				if (info.passed && check(info.flags & ResourceFlags::Required))
				{
					auto input = frameFlowGraph->register_output(info.name());
					auto prev = resource_stages[&info];

					if (prev)
					{
						prev->link(input);
					}
				}
			}
			frameFlowGraph->pos_in = { -800, 0 };
			frameFlowGraph->pos_out = { offset + 800, 0 };
		}
	}

	GUI::Elements::dock_base::ptr docker;

	// Doesn't make GraphRender itself derive VariableContext (it already
	// inherits GUI::base's add_child(GUI::base::ptr) via GUI::user_interface;
	// adding a second, unrelated add_child from VariableContext would make
	// every existing unqualified add_child(...) call elsewhere in this class
	// ambiguous) -- a plain owned context, same as AssetRenderer::preview_context.
	std::unique_ptr<VariableContext> graph_context = VariableContext::create(L"GraphRender");

	GraphRender()
	{
		// The app draws with Quanta and streams its pages; the library defaults stay off so the tests start from the regular
		// path. Streaming must be set before any mesh is acquired.
		Quanta::set_streaming(true);
		Quanta::set_draw_enabled(true);

		// graph is a plain member, already fully constructed (default Graph())
		// by the time this body runs, so it needs this explicit re-parent
		// rather than a Scope wrapping its construction. Without it, it lands
		// as a flat "Graph" sibling under global instead of nested here -- and
		// since Graph's own VariableContext ctor always uses the fixed literal
		// name "Graph" (see FrameGraph.cpp), it's otherwise indistinguishable
		// from AssetRenderer/SceneTextureRenderer's own Graph members.
		graph_context->add_child(&graph);

		//scale = 1.25f;
		Window::input_handler = this;

		// The window draws its own title bar (Window::custom_frame): the ribbon's minimise,
		// maximise and close buttons ask for these. Posted to the window thread.
		window_command_handler = [this](window_command command)
			{
				switch (command)
				{
					case window_command::minimize:         Window::minimize(); break;
					case window_command::maximize_restore: Window::toggle_maximize(); break;
					case window_command::close:            Window::request_close(); break;
				}
			};
		window_maximized = [this] { return Window::is_maximized(); };

		HAL::swap_chain_desc desc;
		// scRGB; the UI PSOs (ui.prism) are compiled for this format.
		desc.format = HAL::Format::R16G16B16A16_FLOAT;
		desc.fullscreen = nullptr;
		desc.stereo = false;
		desc.window = this;
		desc.oversized = true;
		swap_chain = std::make_shared<HAL::SwapChain>(RenderSystem::get().device(), desc);

		set_capture = [this](bool v)
			{
				if (v)
					SetCapture(get_hwnd());
				else
					ReleaseCapture();
			};

		get_clipboard = [this]() { return get_clipboard_text(); };
		set_clipboard = [this](std::wstring_view text) { set_clipboard_text(text); };

		on_resize(get_size());


		{
			GUI::Elements::image::ptr back(new GUI::Elements::image);
			back->texture = Skin::get().Fill;
			back->texture.tiled = true;
			back->width_size = GUI::size_type::MATCH_PARENT;
			back->height_size = GUI::size_type::MATCH_PARENT;
			add_child(back);
		}

		EVENT("Start UI");
		// 		if (false)
		{
			area.reset(new GUI::base());
			area->docking = GUI::dock::FILL;
			add_child(area);

			auto d =std::make_shared<GUI::Elements::dock_base>();
			docker = d;
			d->docking = GUI::dock::FILL;

			// Material editor / "edit material" / "create material" all used
			// to spawn their own floating window+dock; open them as a page
			// in the center dock instead, the same place "Debug Graph"
			// (below) opens FrameGraphDebug. The manager only ever builds
			// the graph's canvas (create_canvas) -- this is the one place
			// that decides where it's actually hosted.
			GUI::Elements::FlowGraph::manager::on_open_tab = [this](std::string name, GUI::base::ptr content) -> GUI::Elements::tab_button::ptr
			{
				return docker->get_tabs()->add_page(name, content);
			};
			{
				EVENT("Start Drawer");
				drawer.reset(new triangle_drawer());
				drawer->docking = GUI::dock::FILL;

				// Floating debug-view selector over the viewport: each button sets
				// graph's DebugContext::mode, which repoints what UI_Render composites.
				{
					// force_non_dlssrr: NRD_REBLUR_Execute/NRD_GBufferPack (and
					// so RTXIndirectDenoised/Preview, NRD_ViewZ,
					// NRD_NormalRoughness) are gated OFF under DLSS-RR now --
					// it does its own reconstruction/denoising, so NRD is
					// redundant there and doesn't run (see NRD_GBufferPack's
					// own comment, [[project-nrd-integration]]). Was the
					// opposite direction (forced DLSS-RR ON) before that gate
					// flipped; selecting one of these views without also
					// leaving DLSS-RR would show stale/empty content
					// (UI_Render silently falls back when the resource
					// wasn't produced this frame), so this entry flips the
					// upscaler too instead of requiring two separate
					// dropdown changes. FSR is always available, so it's the
					// one certain fallback (see the upscaler dropdown below).
					struct DbgOpt { const char* name; FrameGraph::DebugMode mode; bool force_non_dlssrr = false; };
					static const DbgOpt dbg_opts[] = {
						{ "Final",         FrameGraph::DebugMode::Final },
						{ "Albedo",        FrameGraph::DebugMode::Albedo },
						{ "Motion",        FrameGraph::DebugMode::Motion },
						{ "Voxel Trace",   FrameGraph::DebugMode::VoxelTrace },
						{ "RTX",           FrameGraph::DebugMode::RTX },
						{ "RTX Indirect (REBLUR)", FrameGraph::DebugMode::RTXIndirectDenoised, true },
						{ "RTX Indirect (REBLUR), Unpacked", FrameGraph::DebugMode::RTXIndirectDenoisedUnpacked, true },
						{ "NRD ViewZ",             FrameGraph::DebugMode::NRDViewZ, true },
						{ "NRD Normal/Roughness",  FrameGraph::DebugMode::NRDNormalRoughness, true },
						{ "Raw Depth Mips",        FrameGraph::DebugMode::RawDepthMips },
						{ "DDGI Indirect",         FrameGraph::DebugMode::DDGIIndirect },
					};

					auto toolbar = std::make_shared<debug_toolbar_panel>();
					toolbar->docking     = GUI::dock::NONE;
					toolbar->pos         = vec2(8, 8);
					toolbar->height_size = GUI::size_type::MATCH_CHILDREN;
					toolbar->width_size  = GUI::size_type::MATCH_CHILDREN;
					toolbar->padding     = { 4, 4, 4, 4 };

					auto debug_combo = std::make_shared<GUI::Elements::combo_box>();
					debug_combo->docking = GUI::dock::TOP;
					debug_combo->size = { 140, 24 };
					for (auto& o : dbg_opts)
					{
						auto mode = o.mode;
						auto force_non_dlssrr = o.force_non_dlssrr;
						debug_combo->add_item(o.name)->on_select =
							[this, mode, force_non_dlssrr]()
							{
								graph.get_context<FrameGraph::DebugContext>().mode = mode;
								if (force_non_dlssrr && g_upscaler_type == Post::Upscale::UpscalerType::DLSSRR)
									set_upscaler_type(Post::Upscale::UpscalerType::FSR);
							};
					}
					toolbar->add_child(debug_combo);

					// Upscaler selector, writes g_upscaler_type. Only lists
					// options actually available on this hardware (FSR is
					// always valid); on/off is still via the separate
					// "downsampled" toggle (g_upscaling_enabled), not an
					// option here.
					{
						struct UpscalerOpt { const char* name; Post::Upscale::UpscalerType type; };
						std::vector<UpscalerOpt> upscaler_opts = { { "FSR", Post::Upscale::UpscalerType::FSR } };
						// Same predicate set_upscaler_type() clamps with, so the
						// list can never offer an option the setter would refuse.
						if (upscaler_is_available(Post::Upscale::UpscalerType::DLSS))
							upscaler_opts.push_back({ "DLSS", Post::Upscale::UpscalerType::DLSS });
						if (upscaler_is_available(Post::Upscale::UpscalerType::DLSSRR))
							upscaler_opts.push_back({ "DLSS-RR", Post::Upscale::UpscalerType::DLSSRR });

						auto upscaler_combo = std::make_shared<GUI::Elements::combo_box>();
						upscaler_combo->docking = GUI::dock::TOP;
						upscaler_combo->size = { 140, 24 };
						for (auto& o : upscaler_opts)
						{
							auto type = o.type;
							auto type_name = std::string(o.name);
							upscaler_combo->add_item(o.name)->on_select =
								[type, type_name]()
								{
									Log::get() << "[Upscaler] type changed " << (int)g_upscaler_type
										<< " -> " << (int)type << " (" << type_name << ")" << Log::endl;
									set_upscaler_type(type);
								};
							if (type == g_upscaler_type)
								upscaler_combo->get_label()->text = o.name;
						}
						toolbar->add_child(upscaler_combo);
					}

					// Indirect/Reflection/Shadow source selectors, writing
					// IndirectGISelectors::indirect_source/reflection_source
					// and VSMSelectors::shadow_source (see
					// [[project-nrd-integration]]): which raw signal feeds
					// NRD -- the voxel-cone-traced/VSM-clipmap one
					// (VoxelScreen/ScreenReflection/VSM_ShadowResolve) or the
					// raw RTX reference (IndirectRTX/ReflectionRTX/
					// ShadowRTX). Purely a quality/performance comparison;
					// NRD denoises whichever RTX signal is selected.
					{
						struct IndirectSrcOpt { const char* name; GI::IndirectSource src; };
						static const IndirectSrcOpt indirect_src_opts[] = {
							{ "My VCT",   GI::IndirectSource::MyVCT },
							{ "RTX Ref",  GI::IndirectSource::RTXReference },
						};

						auto indirect_src_combo = std::make_shared<GUI::Elements::combo_box>();
						indirect_src_combo->docking = GUI::dock::TOP;
						indirect_src_combo->size = { 140, 24 };
						// The voxel sources need VoxelGI (see its creation above).
						const bool has_voxel_gi = RenderSystem::get().device().is_tiled_3d_supported()
							&& RenderSystem::get().device().is_tiled_depth_supported();
						for (auto& o : indirect_src_opts)
						{
							auto src = o.src;
							if (src == GI::IndirectSource::MyVCT && !has_voxel_gi) continue;
							indirect_src_combo->add_item(o.name)->on_select =
								[this, src]()
								{
									graph.get_context<Table::Denoise::NRD::IndirectGISelectors>().indirect_source = src;
								};
							if (src == graph.get_context<Table::Denoise::NRD::IndirectGISelectors>().indirect_source)
								indirect_src_combo->get_label()->text = o.name;
						}
						toolbar->add_child(indirect_src_combo);

						struct ReflectionSrcOpt { const char* name; Reflections::ReflectionSource src; };
						static const ReflectionSrcOpt reflection_src_opts[] = {
							{ "My Reflection", Reflections::ReflectionSource::MyReflection },
							{ "RTX Ref",       Reflections::ReflectionSource::RTXReference },
						};

						auto reflection_src_combo = std::make_shared<GUI::Elements::combo_box>();
						reflection_src_combo->docking = GUI::dock::TOP;
						reflection_src_combo->size = { 140, 24 };
						for (auto& o : reflection_src_opts)
						{
							auto src = o.src;
							if (src == Reflections::ReflectionSource::MyReflection && !has_voxel_gi) continue;
							reflection_src_combo->add_item(o.name)->on_select =
								[this, src]()
								{
									graph.get_context<Table::Denoise::NRD::IndirectGISelectors>().reflection_source = src;
								};
							if (src == graph.get_context<Table::Denoise::NRD::IndirectGISelectors>().reflection_source)
								reflection_src_combo->get_label()->text = o.name;
						}
						toolbar->add_child(reflection_src_combo);

						// Shadow source selector, sibling of the two above --
						// writes VSMSelectors::shadow_source: VSM's own
						// clipmap PCSS shadow, or the raw-RTX-then-NRD-SIGMA-
						// denoised reference (see [[project-nrd-integration]]).
						struct ShadowSrcOpt { const char* name; Shadows::VSM::ShadowSource src; };
						static const ShadowSrcOpt shadow_src_opts[] = {
							{ "VSM",     Shadows::VSM::ShadowSource::VSM },
							{ "RTX Ref", Shadows::VSM::ShadowSource::RTXReference },
						};

						auto shadow_src_combo = std::make_shared<GUI::Elements::combo_box>();
						shadow_src_combo->docking = GUI::dock::TOP;
						shadow_src_combo->size = { 140, 24 };
						for (auto& o : shadow_src_opts)
						{
							auto src = o.src;
							shadow_src_combo->add_item(o.name)->on_select =
								[this, src]()
								{
									graph.get_context<Table::Shadows::VSM::VSMSelectors>().shadow_source = src;
								};
							if (src == graph.get_context<Table::Shadows::VSM::VSMSelectors>().shadow_source)
								shadow_src_combo->get_label()->text = o.name;
						}
						toolbar->add_child(shadow_src_combo);
					}

					// DLSS-quality selector, writes g_upscaling_dlss_mode.
					// "Off" isn't offered — DLSS on/off is via FSR/DLSS
					// mutual exclusion elsewhere, not DLSSMode::Off.
					if (nvidia::DLSS::get().available())
					{
						struct DlssOpt { const char* name; nvidia::DLSSMode mode; };
						static const DlssOpt dlss_opts[] = {
							{ "Max Performance",   nvidia::DLSSMode::MaxPerformance },
							{ "Balanced",          nvidia::DLSSMode::Balanced },
							{ "Max Quality",       nvidia::DLSSMode::MaxQuality },
							{ "Ultra Quality",     nvidia::DLSSMode::UltraQuality },
							{ "Ultra Performance", nvidia::DLSSMode::UltraPerformance },
							{ "DLAA",              nvidia::DLSSMode::DLAA },
						};

						auto dlss_combo = std::make_shared<GUI::Elements::combo_box>();
						dlss_combo->docking = GUI::dock::TOP;
						dlss_combo->size = { 140, 24 };
						for (auto& o : dlss_opts)
						{
							// Skip modes SL reports unsupported (e.g. UltraQuality
							// at 1920x1080 returns render_size (0,0)).
							nvidia::DLSSOptimalSettings probe{};
							if (!nvidia::DLSS::get().get_optimal_settings(o.mode, { 1920, 1080 }, /*hdr=*/true, probe))
								continue;

							auto mode = o.mode;
							auto mode_name = std::string(o.name);
							dlss_combo->add_item(o.name)->on_select =
								[mode, mode_name]()
								{
									Log::get() << "[DLSS] mode changed " << (int)g_upscaling_dlss_mode
										<< " -> " << (int)mode << " (" << mode_name << ")" << Log::endl;
									g_upscaling_dlss_mode = mode;
								};
							if (mode == g_upscaling_dlss_mode)
								dlss_combo->get_label()->text = o.name;
						}
						toolbar->add_child(dlss_combo);

						// Manual render-scale override: percent between DLSS's
						// reported render_size_min/max for the current mode.
						// "Recommended" resets to DLSS's own optimal size.
						auto scale_row = std::make_shared<GUI::base>();
						scale_row->docking     = GUI::dock::TOP;
						scale_row->height_size = GUI::size_type::FIXED;
						scale_row->size        = { 140, 22 };
						toolbar->add_child(scale_row);

						auto scale_value_label = std::make_shared<GUI::Elements::label>();
						scale_value_label->docking     = GUI::dock::RIGHT;
						scale_value_label->width_size  = GUI::size_type::FIXED;
						scale_value_label->size        = { 44, 0 };
						scale_value_label->magnet_text = FW1_RIGHT | FW1_VCENTER | FW1_NOWORDWRAP;
						scale_row->add_child(scale_value_label);

						auto scale_slider = std::make_shared<GUI::Elements::float_slider>();
						scale_slider->min         = 0.0f;
						scale_slider->max         = 100.0f;
						scale_slider->value       = g_upscaling_dlss_scale_override >= 0.0f ? g_upscaling_dlss_scale_override : 50.0f;
						scale_slider->docking     = GUI::dock::FILL;
						scale_slider->height_size = GUI::size_type::FIXED;
						scale_slider->size        = { 0, 14 };
						scale_slider->y_type      = GUI::pos_y_type::CENTER;
						scale_row->add_child(scale_slider);

						auto update_scale_label = [scale_value_label]()
						{
							scale_value_label->text = g_upscaling_dlss_scale_override >= 0.0f
								? std::to_string(int(g_upscaling_dlss_scale_override)) + "%"
								: "Rec.";
						};
						update_scale_label();

						scale_slider->on_change = [update_scale_label](float v)
						{
							Log::get() << "[DLSS] scale override changed " << g_upscaling_dlss_scale_override
								<< " -> " << v << Log::endl;
							g_upscaling_dlss_scale_override = v;
							update_scale_label();
						};

						auto recommended_but = std::make_shared<GUI::Elements::button>();
						recommended_but->get_label()->text = "Recommended";
						recommended_but->docking     = GUI::dock::TOP;
						recommended_but->height_size = GUI::size_type::FIXED;
						recommended_but->size        = { 140, 22 };
						recommended_but->on_click = [scale_slider, update_scale_label](GUI::Elements::button::ptr)
						{
							Log::get() << "[DLSS] scale override reset to Recommended (was "
								<< g_upscaling_dlss_scale_override << ")" << Log::endl;
							g_upscaling_dlss_scale_override = -1.0f;

							// Move the slider handle to reflect where "recommended"
							// sits, for display only — 1920x1080 is a representative
							// probe (the real window size isn't known this early;
							// same limitation as the DLSS-quality combobox above).
							nvidia::DLSSOptimalSettings settings{};
							if (nvidia::DLSS::get().get_optimal_settings(g_upscaling_dlss_mode, { 1920, 1080 }, true, settings) &&
							    settings.render_size_max.x > settings.render_size_min.x)
							{
								float t = float(settings.render_size.x - settings.render_size_min.x) /
								          float(settings.render_size_max.x - settings.render_size_min.x);
								scale_slider->value = t * 100.0f;
							}
							update_scale_label();
						};
						toolbar->add_child(recommended_but);
					}

					drawer->GUI::base::add_child(toolbar);
				}

				d->get_tabs()->add_page("Game", drawer);
				EVENT("End Drawer");
			}

			{
				//	auto text = std::make_shared<GUI::Elements::MultiLineLabel>();
				////	auto f = FileSystem::get().get_file(to_path(L"main.cpp"))->load_all();


					//text->text = f;
					///d->get_tabs()->add_page("text", text);
			}


	

			{
				GUI::Elements::list_box::ptr l(new GUI::Elements::list_box());
				auto dock = d->get_dock(GUI::dock::BOTTOM);
				dock->size = { 100, 100 };
				area->add_child(d);
				dock->get_tabs()->add_page("TaskViewer", std::make_shared<GUI::Elements::Debug::TaskViewer>());

				{
					auto b = std::make_shared<GUI::base>();


					auto folders = std::make_shared<GUI::Elements::tree<VariableContext>>();
					folders->size = { 200, 150 };
					folders->docking = GUI::dock::LEFT;

					auto table = std::make_shared<GUI::base>();
					table->docking = GUI::dock::FILL;

					b->add_child(folders);
					b->add_child(table);

					folders->on_select = [this, table](VariableContext* elem)
						{
							table->remove_all();

							for (auto v : elem->variables)
							{
								auto property = GUI::Elements::create_property(*v);
								table->add_child(property);
							}
						};

					folders->init(&VariableContext::get());

					dock->get_tabs()->add_page("Properties", b);
				}
				dock->get_tabs()->add_page("output", std::make_shared<GUI::Elements::Debug::OutputWindow>());
				//       GUI::Elements::tree::ptr t(new GUI::Elements::tree());
				//                    t->init(drawer->scene.get());
				//                    dock->get_tabs()->add_page("Scene", t);
				{
					//	GUI::Elements::Debug::TimerWatcher::ptr t(new GUI::Elements::Debug::TimerWatcher());
					//	t->init(&Profiler::get());
					//	dock->get_tabs()->add_page("Profiler", t);

					GUI::Elements::Debug::TimeGraph::ptr t2(new GUI::Elements::Debug::TimeGraph());

					dock->get_tabs()->add_page("Graph", t2);


					frameFlowGraph = std::make_shared<FrameFlowGraph>();

					{
						auto canva = GUI::Elements::FlowGraph::manager::get().create_canvas(frameFlowGraph);
						auto btn   = dock->get_tabs()->add_page(frameFlowGraph->name, canva);
						GUI::Elements::FlowGraph::manager::get().register_tab(frameFlowGraph, btn);
					}
				}

				{
					auto stats_panel = std::make_shared<GUI::base>();
					stats_panel->docking      = GUI::dock::FILL;
					stats_panel->width_size   = GUI::size_type::MATCH_PARENT;
					stats_panel->height_size  = GUI::size_type::MATCH_PARENT;

					graph_fps.reset(new GUI::Elements::stat_graph());
					graph_fps->title     = "FPS";
					graph_fps->size      = {0, 70};
					graph_fps->min_range = 150.0f;
					graph_fps->mode      = GUI::Elements::stat_graph::draw_mode::lines;
					stats_panel->add_child(graph_fps);

					graph_frametime.reset(new GUI::Elements::stat_graph());
					graph_frametime->title      = "Frame Time";
					graph_frametime->unit       = "ms";
					graph_frametime->size       = {0, 70};
					graph_frametime->min_range  = 20.0f;
					graph_frametime->line_color = {0.95f, 0.70f, 0.20f, 1.00f};
					graph_frametime->fill_color = {0.95f, 0.70f, 0.20f, 0.15f};
					graph_frametime->mode       = GUI::Elements::stat_graph::draw_mode::lines;
					stats_panel->add_child(graph_frametime);

					graph_vram.reset(new GUI::Elements::stat_graph());
					graph_vram->title      = "VRAM";
					graph_vram->size       = {0, 70};
					graph_vram->min_range  = 100.0f;
					graph_vram->line_color = {0.90f, 0.30f, 0.30f, 1.00f};
					graph_vram->fill_color = {0.90f, 0.30f, 0.30f, 0.15f};
					graph_vram->mode       = GUI::Elements::stat_graph::draw_mode::lines;
					stats_panel->add_child(graph_vram);

					graph_upload.reset(new GUI::Elements::stat_graph());
					graph_upload->title      = "Upload Heap";
					graph_upload->unit       = "MB";
					graph_upload->size       = {0, 70};
					graph_upload->min_range  = 50.0f;
					graph_upload->line_color = {0.40f, 0.70f, 1.00f, 1.00f};
					graph_upload->fill_color = {0.40f, 0.70f, 1.00f, 0.15f};
					graph_upload->mode       = GUI::Elements::stat_graph::draw_mode::lines;
					stats_panel->add_child(graph_upload);

					graph_readback.reset(new GUI::Elements::stat_graph());
					graph_readback->title      = "Readback Heap";
					graph_readback->unit       = "MB";
					graph_readback->size       = {0, 70};
					graph_readback->min_range  = 50.0f;
					graph_readback->line_color = {1.00f, 0.60f, 0.20f, 1.00f};
					graph_readback->fill_color = {1.00f, 0.60f, 0.20f, 0.15f};
					graph_readback->mode       = GUI::Elements::stat_graph::draw_mode::lines;
					stats_panel->add_child(graph_readback);

					dock->get_tabs()->add_page("Stats", stats_panel);

					{
						auto quanta_panel = std::make_shared<GUI::base>();
						quanta_panel->docking      = GUI::dock::FILL;
						quanta_panel->width_size   = GUI::size_type::MATCH_PARENT;
						quanta_panel->height_size  = GUI::size_type::MATCH_PARENT;

						auto add_graph = [&](GUI::Elements::stat_graph::ptr& graph, const char* title, float min_range, float4 color)
						{
							graph.reset(new GUI::Elements::stat_graph());
							graph->title      = title;
							graph->size       = {0, 70};
							graph->min_range  = min_range;
							graph->line_color = color;
							graph->fill_color = { color.x, color.y, color.z, 0.15f };
							graph->mode       = GUI::Elements::stat_graph::draw_mode::lines;
							quanta_panel->add_child(graph);
						};

						add_graph(graph_quanta_loaded,    "Pages loaded / frame", 8.0f,  {0.35f, 0.80f, 0.45f, 1.00f});
						add_graph(graph_quanta_requests,  "Requests (wanted pages)", 8.0f, {0.95f, 0.70f, 0.20f, 1.00f});
						add_graph(graph_quanta_evicted,   "Pages evicted / frame", 8.0f, {0.90f, 0.30f, 0.30f, 1.00f});
						add_graph(graph_quanta_in_flight, "Pages in flight", 8.0f,       {0.40f, 0.70f, 1.00f, 1.00f});
						add_graph(graph_quanta_pool_used, "Pool slots used", 16.0f,      {0.70f, 0.50f, 0.95f, 1.00f});

						dock->get_tabs()->add_page("Quanta", quanta_panel);
					}

					{
						auto texture_panel = std::make_shared<GUI::base>();
						texture_panel->docking      = GUI::dock::FILL;
						texture_panel->width_size   = GUI::size_type::MATCH_PARENT;
						texture_panel->height_size  = GUI::size_type::MATCH_PARENT;

						auto add_graph = [&](GUI::Elements::stat_graph::ptr& graph, const char* title, float min_range, float4 color)
						{
							graph.reset(new GUI::Elements::stat_graph());
							graph->title      = title;
							graph->size       = {0, 70};
							graph->min_range  = min_range;
							graph->line_color = color;
							graph->fill_color = { color.x, color.y, color.z, 0.15f };
							graph->mode       = GUI::Elements::stat_graph::draw_mode::lines;
							texture_panel->add_child(graph);
						};

						add_graph(graph_texture_loaded,    "Tiles loaded / frame", 8.0f,  {0.35f, 0.80f, 0.45f, 1.00f});
						add_graph(graph_texture_requests,  "Requests (wanted tiles)", 8.0f, {0.95f, 0.70f, 0.20f, 1.00f});
						add_graph(graph_texture_evicted,   "Tiles evicted / frame", 8.0f, {0.90f, 0.30f, 0.30f, 1.00f});
						add_graph(graph_texture_in_flight, "Tiles in flight", 8.0f,       {0.40f, 0.70f, 1.00f, 1.00f});
						add_graph(graph_texture_pool_used, "Pool tiles used", 16.0f,      {0.70f, 0.50f, 0.95f, 1.00f});

						dock->get_tabs()->add_page("Textures", texture_panel);
					}
					dock->size = {100, 230};
				}
			}

			{
				{
					GUI::Elements::menu_strip::ptr menu(new GUI::Elements::menu_strip());
					auto edit = menu->add_item("Edit")->get_menu();
					auto help = menu->add_item("Help"); // ->get_menu();

					// The File commands, defined once: the ribbon's File tab shows them, and their
					// shortcuts work through the registry's key hook (installed below).
					commands.add("file.new").title("New").icon(u8"\U0001F4C4").shortcut("Ctrl+N")
						.tooltip("Remove everything from the scene")
						.run([this]()
							{
								add_task([this]()
									{
										if (!drawer) return;
										drawer->scene->remove_all();
									});
							});
					commands.add("file.open").title("Open").icon(u8"\U0001F4C2").shortcut("Ctrl+O")
						.tooltip("Load the scene")
						.run([this]()
							{
								add_task([this]()
									{
										if (!drawer) return;
										try
										{
											auto f = FileSystem::get().get_file(to_path(L"scene.dat"))->load_all();
											Serializer::deserialize(f, *drawer->scene);
										}
										catch (const std::exception&)
										{
											message_box("error", "cant open", [](bool)
												{
												});
										}
									});
							});
					commands.add("file.save").title("Save").icon(u8"\U0001F4BE").shortcut("Ctrl+S")
						.tooltip("Save the scene")
						.enabled([this] { return drawer != nullptr; })
						.run([this]()
							{
								if (!drawer) return;
								auto data = Serializer::serialize(*drawer->scene);
								FileSystem::get().save_data(to_path(L"scene.dat"), data);
							});
					commands.add("file.import_materialx").title("Import MaterialX...").short_title("Import").icon(u8"\U0001F4E5")
						.tooltip("Import a MaterialX file")
						.run([this]()
							{
								for (auto& path : Application::get().file_open("Choose a MaterialX file", "", "mtlx|*.mtlx|" "all|*.*|" "|"))
									MaterialXLibrary::get().import_file(std::filesystem::path(path));
							});
					commands.add("file.quit").title("Quit").icon(u8"\U0001F6AA").shortcut("Ctrl+Q")
						.run([this]() { on_destroy(); });

					edit->add_item("Debug Graph")->on_click = [this](GUI::Elements::menu_list_element::ptr elem)
						{

							docker->get_tabs()->add_page("GraphDebug", FrameGraphDebug::create_debug_layout(graph));

						};

					auto add = edit->add_item("Add smth")->get_menu();
					add->add_item("Mesh");
					add->add_item("Material");
					add->add_item("Sound");
					//->get_menu()->add_item("12454");

					// Text-stack playground: an unfiltered edit_text (full Unicode, undo,
					// word selection) plus a label mirroring what's typed into it.
					auto test = menu->add_item("Test")->get_menu();

					// Ribbon demo: tabs of captioned groups; large, small and icon buttons,
					// toggles, a menu button, a disabled one, and a contextual tab. Icons are
					// emoji (u8 escapes, so the source's encoding doesn't matter).
					test->add_item("Ribbon demo")->on_click = [this, shown = GUI::Elements::ribbon::ptr()](GUI::Elements::menu_list_element::ptr) mutable
						{
							using namespace GUI::Elements;

							if (shown)
							{
								shown->remove_from_parent();
								shown.reset();
								return;
							}

							struct demo_state
							{
								bool effects = true;
								bool can_undo = false;
								bool grid = true;
							};
							auto state = std::make_shared<demo_state>();
							auto emoji = [](const char8_t* s) { return std::string(reinterpret_cast<const char*>(s)); };
							auto say = [](const char* text) { return [text] { toast_manager::show(text, toast_kind::info, 2.0f); }; };

							auto rb = std::make_shared<ribbon>();

							auto home = rb->add_tab("Home");
							auto files = home->add_group("File");
							files->add_large(emoji(u8"\U0001F4C4"), "New", say("New"));
							files->add_large(emoji(u8"\U0001F4C2"), "Open", say("Open"));
							files->add_small(emoji(u8"\U0001F4BE"), "Save", say("Save"));
							files->add_small(emoji(u8"\U0001F4E4"), "Export", say("Export"));
							files->add_small(emoji(u8"\U0001F5A8"), "Print", say("Print"));

							auto edit = home->add_group("Edit");
							auto undo = edit->add_large(emoji(u8"↩"), "Undo", [state] { state->can_undo = false; });
							undo->is_enabled = [state] { return state->can_undo; };
							edit->add_small(emoji(u8"✂"), "Cut", [state] { state->can_undo = true; });
							edit->add_small(emoji(u8"\U0001F4D1"), "Copy", [state] { state->can_undo = true; });
							edit->add_small(emoji(u8"\U0001F4CB"), "Paste", [state] { state->can_undo = true; });

							auto add_menu = std::make_shared<menu_list>();
							add_menu->add_item("Mesh");
							add_menu->add_item("Material");
							add_menu->add_item("Sound");
							auto tools = home->add_group("Tools");
							auto fx = tools->add_large(emoji(u8"✨"), "Effects", [state] { state->effects = !state->effects; });
							fx->is_checked = [state] { return state->effects; };
							fx->tooltip = "Toggle the demo effect";
							// A split button: the icon runs the action, the arrow opens the menu.
							tools->add_large(emoji(u8"\U0001F3A8"), "Add", say("Add"), add_menu, true);

							auto view = rb->add_tab("View");
							auto show = view->add_group("Show");
							auto grid = show->add_small(emoji(u8"▦"), "Grid", [state] { state->grid = !state->grid; });
							grid->is_checked = [state] { return state->grid; };
							show->add_small(emoji(u8"\U0001F4CA"), "Stats", say("Stats"));
							auto layout = view->add_group("Layout");
							auto rb_weak = std::weak_ptr<ribbon>(rb);
							layout->add_large(emoji(u8"\U0001F446"), "Touch mode", [rb_weak]
								{
									if (auto r = rb_weak.lock())
										r->set_touch_mode(!r->is_touch_mode());
								});
							layout->add_large(emoji(u8"\U0001F3F7"), "Object tab", [rb_weak]
								{
									if (auto r = rb_weak.lock())
										r->set_tab_visible(2, !r->is_tab_visible(2));
								});

							auto object = rb->add_tab("Object", true);
							auto transform = object->add_group("Transform");
							transform->add_large(emoji(u8"↔"), "Move", say("Move"));
							transform->add_large(emoji(u8"\U0001F504"), "Rotate", say("Rotate"));
							transform->add_large(emoji(u8"\U0001F50D"), "Scale", say("Scale"));
							rb->set_tab_visible(2, false);

							add_child(rb);
							shown = rb;
						};
					test->add_item("Editor")->on_click = [this](GUI::Elements::menu_list_element::ptr elem)
						{
							GUI::base::ptr page(new GUI::base());
							page->docking = GUI::dock::FILL;
							page->padding = { 10, 10, 10, 10 };

							auto hint = std::make_shared<GUI::Elements::label>();
							hint->docking = GUI::dock::TOP;
							hint->text = "Type anything. Double-click selects a word, triple-click the line; Ctrl+Z / Ctrl+Y undo and redo.";
							page->add_child(hint);

							auto editor = std::make_shared<GUI::Elements::edit_text>();
							editor->docking = GUI::dock::TOP;
							editor->size = { 420, 30 };
							editor->margin = { 0, 8, 0, 8 };
							editor->placeholder = "Type here...";
							editor->set_text("Hello, \xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82, \xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7 \xF0\x9F\x98\x80");
							page->add_child(editor);

							auto mirror = std::make_shared<GUI::Elements::label>();
							mirror->docking = GUI::dock::TOP;
							mirror->font_size = GUI::FontSizes::Big;
							mirror->text = editor->get_text();
							page->add_child(mirror);

							GUI::Elements::label::wptr mirror_weak = mirror;
							editor->on_change = [mirror_weak](const std::string& text)
								{
									if (auto m = mirror_weak.lock())
										m->text = text;
								};

							// Second field: a target for dragging text between fields.
							auto second = std::make_shared<GUI::Elements::edit_text>();
							second->docking = GUI::dock::TOP;
							second->size = { 420, 30 };
							second->margin = { 0, 8, 0, 8 };
							second->placeholder = "Drag selected text here (hold Ctrl to copy)";
							page->add_child(second);

							docker->get_tabs()->add_page("Editor test", page);
						};

					// Multiline rich text: a source file with syntax colors, plus
					// Ctrl+B / Ctrl+I and right-click > Color for formatting. Opened
					// from Test > Code editor and from file links in the output log
					// (line/column 1-based, 0 = don't move the caret).
					open_code_editor = [this](std::string file_name, int line, int column)
						{
							GUI::base::ptr page(new GUI::base());
							page->docking = GUI::dock::FILL;
							page->padding = { 10, 10, 10, 10 };

							auto hint = std::make_shared<GUI::Elements::label>();
							hint->docking = GUI::dock::TOP;
							hint->text = "Enter, Tab, wheel to scroll. Select text: Ctrl+B / Ctrl+I, right-click > Color. Drag selected text to move it.";
							hint->margin = { 0, 0, 0, 8 };
							page->add_child(hint);

							auto code = std::make_shared<GUI::Elements::edit_text>(Text::Style{ 14, Text::Weight::Normal, Text::Family::Mono });
							code->multiline = true;
							code->line_numbers = true;

							const std::string extension = std::filesystem::path(file_name).extension().string();
							if (extension == ".hlsl" || extension == ".hlsli" || extension == ".h")
								code->highlighter = GUI::Syntax::highlight_hlsl;

							std::ifstream file(file_name);
							std::stringstream source;
							source << file.rdbuf();
							code->set_text(file ? source.str() : "// " + file_name + " not found\n");

							// Compile the buffer exactly as the engine compiles this pixel
							// shader, and pin DXC's messages to the text.
							// Fixed sizes, like the viewport toolbar: a MATCH_CHILDREN row
							// of LEFT-docked children measures to zero height.
							base::ptr toolbar(new base());
							toolbar->docking = GUI::dock::TOP;
							toolbar->height_size = GUI::size_type::FIXED;
							toolbar->size = { 0, 26 };
							toolbar->margin = { 0, 0, 0, 6 };

							auto compile = std::make_shared<GUI::Elements::button>();
							compile->get_label()->text = "Compile";
							compile->docking = GUI::dock::LEFT;
							compile->width_size = GUI::size_type::FIXED;
							compile->size = { 90, 26 };
							toolbar->add_child(compile);

							auto status = std::make_shared<GUI::Elements::label>();
							status->docking = GUI::dock::FILL;
							status->magnet_text = FW1_LEFT | FW1_VCENTER;
							status->margin = { 10, 0, 0, 0 };
							status->text = "Press Compile to check the shader";
							toolbar->add_child(status);

							GUI::Elements::edit_text::wptr code_weak = code;
							GUI::Elements::label::wptr status_weak = status;
							compile->on_click = [code_weak, status_weak, file_name](GUI::Elements::button::ptr)
								{
									auto code = code_weak.lock();
									if (!code) return;

									std::string errors;
									auto result = HAL::ShaderCompiler::get().Compile_Shader(code->get_text(), { HAL::shader_macro("BUILD_FUNC_PS") },
										"ps_6_8", "PS", HAL::ShaderOptions::None, nullptr, file_name, &errors);

									// DXC (clang-style): "file:line:col: error: message"; the lines in
									// between (source excerpt, caret) don't match and are skipped.
									const std::string short_name = std::filesystem::path(file_name).filename().string();

									std::vector<Text::Diagnostic> diagnostics;
									std::istringstream lines(errors);
									for (std::string line; std::getline(lines, line); )
									{
										if (!line.empty() && line.back() == '\r') line.pop_back();

										Text::Diagnostic d;
										size_t severity = std::string::npos, text_at = 0;
										for (auto [tag, warning] : { std::pair{ ": fatal error: ", false }, std::pair{ ": error: ", false }, std::pair{ ": warning: ", true } })
											if ((severity = line.find(tag)) != std::string::npos)
											{
												d.warning = warning;
												text_at   = severity + std::strlen(tag);
												break;
											}
										if (severity == std::string::npos) continue;

										// "file:line:col" -- split from the right, the path may hold ':'.
										const std::string location = line.substr(0, severity);
										const size_t col_sep  = location.rfind(':');
										const size_t line_sep = col_sep == std::string::npos ? std::string::npos : location.rfind(':', col_sep - 1);
										if (line_sep == std::string::npos) continue;

										const std::string where = location.substr(0, line_sep);
										const int line_no = std::atoi(location.c_str() + line_sep + 1);
										const int col_no  = std::atoi(location.c_str() + col_sep + 1);
										d.message = line.substr(text_at);

										// Errors inside included files are pinned to the first line.
										if (std::filesystem::path(where).filename().string() == short_name)
										{
											d.line   = std::max(0, line_no - 1);
											d.column = std::max(0, col_no - 1);
										}
										else
											d.message = where + ":" + std::to_string(line_no) + ": " + d.message;

										diagnostics.push_back(std::move(d));
									}

									const size_t error_count = std::count_if(diagnostics.begin(), diagnostics.end(), [](auto& d) { return !d.warning; });
									if (auto s = status_weak.lock())
										s->text = result ? "Compiled OK" + (diagnostics.empty() ? std::string() : " (" + std::to_string(diagnostics.size()) + " warnings)")
										                 : std::to_string(error_count) + " error(s), hover the red marks for details";

									code->set_diagnostics(std::move(diagnostics));
								};

							page->add_child(toolbar);

							code->docking = GUI::dock::FILL;
							page->add_child(code);

							if (line > 0)
								code->goto_line(uint32_t(line - 1), uint32_t(std::max(column - 1, 0)));

							docker->get_tabs()->add_page(std::filesystem::path(file_name).filename().string(), page);
						};

					test->add_item("Code editor")->on_click = [this](GUI::Elements::menu_list_element::ptr)
						{
							open_code_editor("shaders/gui/glyph.hlsl", 0, 0);
						};

					// The backlog widgets in one place: numeric boxes, a searchable
					// combo, a multi-select list, toasts, all inside a split view.
					test->add_item("Widgets")->on_click = [this](GUI::Elements::menu_list_element::ptr)
						{
							using namespace GUI::Elements;

							auto split = std::make_shared<split_view>(true);
							split->docking = GUI::dock::FILL;
							split->ratio   = 0.55f;
							split->first()->padding  = { 10, 10, 10, 10 };
							split->second()->padding = { 10, 10, 10, 10 };

							auto status = std::make_shared<label>();
							auto add_row = [&](const std::string& caption, GUI::base::ptr widget)
								{
									auto row = std::make_shared<layouts::horizontal>();
									row->docking = GUI::dock::TOP;
									row->x_type  = GUI::pos_x_type::LEFT;
									row->margin  = { 0, 0, 0, 8 };

									auto name = std::make_shared<label>();
									name->text = caption;
									name->width_size = GUI::size_type::FIXED;
									name->size = { 130, 26 };
									name->magnet_text = FW1_LEFT | FW1_VCENTER;
									row->add_child(name);
									row->add_child(widget);
									split->first()->add_child(row);
								};

							label::wptr status_weak = status;
							auto report = [status_weak](const std::string& text)
								{
									if (auto s = status_weak.lock()) s->text = text;
								};

							auto number = std::make_shared<float_box>();
							number->min = 0;
							number->max = 10;
							number->set_value(2.5f);
							number->on_value_change = [report](float v) { report("float_box = " + std::to_string(v)); };
							add_row("Float [0..10]", number);

							auto position = std::make_shared<vector_box>(3);
							position->on_value_change = [report](float4 v)
								{
									report(std::format("vector_box = ({}, {}, {})", v.x, v.y, v.z));
								};
							add_row("Position", position);

							auto color = std::make_shared<vector_box>(4);
							color->set_range(0, 1);
							color->set_step(0.05f);
							color->set_value(float4(1, 0.5f, 0.25f, 1));
							add_row("Color [0..1]", color);

							auto combo = std::make_shared<combo_box>();
							combo->set_searchable(true);
							combo->size = { 220, 26 };
							for (const char* name : { "Albedo", "Normal", "Roughness", "Metallic", "Ambient occlusion",
							                          "Emissive", "Height", "Opacity", "Subsurface", "Clear coat" })
							{
								std::string item = name;
								combo->add_item(item)->on_select = [report, item]() { report("combo = " + item); };
							}
							combo->get_label()->text = "Albedo";
							add_row("Searchable combo", combo);

							auto toasts = std::make_shared<layouts::horizontal>();
							const std::pair<const char*, toast_kind> toast_options[] = {
								{ "Info", toast_kind::info }, { "Success", toast_kind::success },
								{ "Warning", toast_kind::warning }, { "Error", toast_kind::error }
							};
							for (const auto& option : toast_options)
							{
								const std::string caption = option.first;
								const toast_kind kind = option.second;
								auto b = std::make_shared<button>();
								b->get_label()->text = caption;
								b->size   = { 70, 26 };
								b->margin = { 0, 0, 6, 0 };
								b->on_click = [kind, caption](button::ptr)
									{
										toast_manager::show(caption + ": something happened at " + std::format("{:%T}", std::chrono::system_clock::now()), kind);
									};
								toasts->add_child(b);
							}
							add_row("Toasts", toasts);

							// Procedural shadow and glow (Properties > UI Effects). They are drawn
							// outside the element, so the cards keep margins around them.
							auto shadow_row = std::make_shared<layouts::horizontal>();
							auto add_panel = [&](GUI::base::ptr row, const std::string& caption, bool shadow, bool glow)
								{
									auto card = std::make_shared<colored_rect>();
									card->color = float4(0.14f, 0.16f, 0.22f, 1.0f);
									card->width_size = GUI::size_type::FIXED;
									card->height_size = GUI::size_type::FIXED;
									card->size = { 96, 44 };
									card->margin = { 8, 8, 22, 12 };
									if (shadow)
										card->add_effect<GUI::Shadow>().style.radius = 4.0f;
									if (glow)
									{
										auto& glow_effect = card->add_effect<GUI::Glow>();
										glow_effect.style.color = float4(0.21f, 0.45f, 0.79f, 1.0f);
										glow_effect.style.radius = 4.0f;
									}

									auto text = std::make_shared<label>();
									text->docking = GUI::dock::FILL;
									text->magnet_text = FW1_CENTER | FW1_VCENTER | FW1_NOWORDWRAP;
									text->text = caption;
									card->add_child(text);
									row->add_child(card);
								};
							add_panel(shadow_row, "Shadow", true, false);
							add_panel(shadow_row, "Glow", false, true);
							add_panel(shadow_row, "Both", true, true);
							add_row("Shadow & glow", shadow_row);

							// Backdrop blur: a translucent panel over loud stripes, so what the
							// blur does (radius, saturation, tint, grain in Properties > UI
							// Backdrop) is visible on hard edges.
							auto blur_stage = std::make_shared<GUI::base>();
							blur_stage->width_size = GUI::size_type::FIXED;
							blur_stage->height_size = GUI::size_type::FIXED;
							blur_stage->size = { 330, 110 };
							blur_stage->margin = { 0, 0, 0, 6 };
							const float4 stripe_colors[] = { float4(0.92f, 0.22f, 0.22f, 1), float4(0.05f, 0.05f, 0.08f, 1),
							                                  float4(0.25f, 0.85f, 0.35f, 1), float4(0.95f, 0.95f, 0.95f, 1),
							                                  float4(0.22f, 0.42f, 0.95f, 1), float4(0.05f, 0.05f, 0.08f, 1) };
							for (int i = 0; i < 27; i++)
							{
								auto stripe = std::make_shared<colored_rect>();
								stripe->color = stripe_colors[i % 6];
								stripe->docking = GUI::dock::LEFT;
								stripe->width_size = GUI::size_type::FIXED;
								stripe->height_size = GUI::size_type::MATCH_PARENT;
								stripe->size = { 12, 0 };
								blur_stage->add_child(stripe);
							}

							auto blur_panel = std::make_shared<colored_rect>();
							blur_panel->color = float4(0.04f, 0.05f, 0.08f, 0.25f);
							blur_panel->docking = GUI::dock::NONE;
							blur_panel->width_size = GUI::size_type::FIXED;
							blur_panel->height_size = GUI::size_type::FIXED;
							blur_panel->size = { 220, 64 };
							blur_panel->pos = { 55, 23 };
							blur_panel->add_effect<GUI::BackdropBlur>();
							blur_panel->add_effect<GUI::Shadow>();
							auto& blur_light = blur_panel->add_effect<GUI::LightOverlay>();
							blur_light.inner = true;
							blur_light.radius = 4.0f;
							auto blur_text = std::make_shared<label>();
							blur_text->docking = GUI::dock::FILL;
							blur_text->magnet_text = FW1_CENTER | FW1_VCENTER | FW1_NOWORDWRAP;
							blur_text->text = "Blur test";
							blur_panel->add_child(blur_text);
							blur_stage->add_child(blur_panel);
							add_row("Backdrop blur", blur_stage);

							status->docking = GUI::dock::TOP;
							status->text = "Commit a value (Enter / click away) or pick something.";
							split->first()->add_child(status);

							auto hint = std::make_shared<label>();
							hint->docking = GUI::dock::TOP;
							hint->text = "Multi-select: Ctrl toggles, Shift selects a range. Drag the divider.";
							hint->margin = { 0, 0, 0, 8 };
							split->second()->add_child(hint);

							auto selection = std::make_shared<label>();
							selection->docking = GUI::dock::BOTTOM;
							split->second()->add_child(selection);

							auto list = std::make_shared<list_box>();
							list->docking = GUI::dock::FILL;
							list->multi_select = true;
							for (int i = 1; i <= 30; i++)
								list->add_item("Item " + std::to_string(i));
							label::wptr selection_weak = selection;
							list->on_selection_changed = [selection_weak](const std::vector<int>& indices)
								{
									std::string text = "Selected:";
									for (int i : indices) text += " " + std::to_string(i + 1);
									if (auto s = selection_weak.lock()) s->text = text;
								};
							split->second()->add_child(list);

							docker->get_tabs()->add_page("Widgets", split);
						};

					// The cursor-driven light effects (Properties > UI Effects) on plain
					// cards, so each one can be looked at alone and together.
					test->add_item("Effects")->on_click = [this](GUI::Elements::menu_list_element::ptr)
						{
							using namespace GUI::Elements;

							GUI::base::ptr page(new GUI::base());
							page->docking = GUI::dock::FILL;
							page->padding = { 16, 16, 16, 16 };

							auto hint = std::make_shared<label>();
							hint->docking = GUI::dock::TOP;
							hint->margin = { 0, 0, 0, 12 };
							hint->text = "Hover the cards, click the ripple cards, click a text field for its focus ring. Strength, size and on/off are in Properties > UI Effects.";
							page->add_child(hint);

							auto add_row = [&](float height)
								{
									auto row = std::make_shared<GUI::base>();
									row->docking = GUI::dock::TOP;
									row->height_size = GUI::size_type::FIXED;
									row->size = { 0, height };
									row->margin = { 0, 0, 0, 10 };
									page->add_child(row);
									return row;
								};

							auto add_card = [&](GUI::base::ptr row, const std::string& caption, bool reveal, bool border, bool shine)
								{
									auto card = std::make_shared<colored_rect>();
									card->color = float4(0.10f, 0.12f, 0.17f, 1.0f);
									card->docking = GUI::dock::LEFT;
									card->width_size = GUI::size_type::FIXED;
									card->height_size = GUI::size_type::FIXED;
									card->size = { 180, 52 };
									card->margin = { 0, 0, 10, 0 };
									auto& light = card->add_effect<GUI::LightOverlay>();
									light.reveal = reveal;
									light.border = border;
									light.shine = shine;
									light.radius = 6.0f;

									auto text = std::make_shared<label>();
									text->docking = GUI::dock::FILL;
									text->magnet_text = FW1_CENTER | FW1_VCENTER | FW1_NOWORDWRAP;
									text->text = caption;
									card->add_child(text);
									row->add_child(card);
									return card;
								};

							auto singles = add_row(52);
							add_card(singles, "Reveal highlight", true, false, false);
							add_card(singles, "Edge light", false, true, false);
							add_card(singles, "Shine sweep", false, false, true);

							auto combined = add_row(52);
							add_card(combined, "All three", true, true, true);

							// Cheap effects: a click wave, and depth from an inner shadow.
							auto cheap = add_row(52);
							auto ripple_card = add_card(cheap, "Press ripple (click)", false, false, false);
							ripple_card->add_effect<GUI::LightOverlay>().ripple = true;
							auto inner_card = add_card(cheap, "Inner shadow", false, false, false);
							inner_card->add_effect<GUI::LightOverlay>().inner = true;
							auto both_card = add_card(cheap, "Ripple + inner", false, false, false);
							both_card->add_effect<GUI::LightOverlay>().ripple = true;
							both_card->add_effect<GUI::LightOverlay>().inner = true;

							// Group fade (base::layer_opacity): the card and the two overlapping
							// children fade as one unit, so the overlap never shows the lower
							// child through the upper one (what per-element alpha would do).
							auto fade_row = add_row(52);
							auto group = std::make_shared<colored_rect>();
							group->color = float4(0.10f, 0.12f, 0.17f, 1.0f);
							group->docking = GUI::dock::LEFT;
							group->width_size = GUI::size_type::FIXED;
							group->height_size = GUI::size_type::FIXED;
							group->size = { 180, 52 };
							group->margin = { 0, 0, 10, 0 };
							group->add_effect<GUI::Shadow>().style.radius = 4.0f;
							for (auto [x, color] : { std::pair{ 24.0f, float4(0.20f, 0.80f, 0.35f, 1.0f) },
							                         std::pair{ 64.0f, float4(0.25f, 0.45f, 0.95f, 1.0f) } })
							{
								auto blob = std::make_shared<colored_rect>();
								blob->color = color;
								blob->docking = GUI::dock::NONE;
								blob->width_size = GUI::size_type::FIXED;
								blob->height_size = GUI::size_type::FIXED;
								blob->size = { 80, 32 };
								blob->pos = { x, 10 };
								group->add_child(blob);
							}
							fade_row->add_child(group);

							auto fade_button = std::make_shared<button>();
							fade_button->get_label()->text = "Fade out / in";
							fade_button->docking = GUI::dock::LEFT;
							fade_button->width_size = GUI::size_type::FIXED;
							fade_button->size = { 120, 30 };
							fade_button->margin = { 0, 11, 10, 0 };
							GUI::base::wptr group_weak = group;
							fade_button->on_click = [group_weak](button::ptr)
								{
									if (auto g = group_weak.lock())
										g->fade_to(g->layer_opacity > 0.5f ? 0.15f : 1.0f, 0.5f);
								};
							fade_row->add_child(fade_button);

							auto buttons = add_row(36);
							for (const char* name : { "Buttons", "get", "reveal", "and edge" })
							{
								auto b = std::make_shared<button>();
								b->get_label()->text = name;
								b->docking = GUI::dock::LEFT;
								b->width_size = GUI::size_type::FIXED;
								b->size = { 110, 30 };
								b->margin = { 0, 0, 10, 0 };
								buttons->add_child(b);
							}

							// Animated progress bar (eased fill, sweeping highlight, glowing edge)
							// and a button that opens a window to try the open / close fades and
							// the lift while its title bar is dragged.
							auto progress_row = add_row(30);
							auto progress = std::make_shared<progress_bar>();
							progress->docking = GUI::dock::LEFT;
							progress->width_size = GUI::size_type::FIXED;
							progress->height_size = GUI::size_type::FIXED;
							progress->size = { 220, 12 };
							progress->margin = { 0, 9, 10, 0 };
							progress->value = 0.35f;
							progress_row->add_child(progress);

							auto step_button = std::make_shared<button>();
							step_button->get_label()->text = "Progress +25%";
							step_button->docking = GUI::dock::LEFT;
							step_button->width_size = GUI::size_type::FIXED;
							step_button->size = { 120, 30 };
							step_button->margin = { 0, 0, 10, 0 };
							GUI::Elements::progress_bar::wptr progress_weak = progress;
							step_button->on_click = [progress_weak](button::ptr)
								{
									if (auto p = progress_weak.lock())
										p->value = p->value >= 0.99f ? 0.0f : std::min(1.0f, float(p->value) + 0.25f);
								};
							progress_row->add_child(step_button);

							auto window_button = std::make_shared<button>();
							window_button->get_label()->text = "Open window";
							window_button->docking = GUI::dock::LEFT;
							window_button->width_size = GUI::size_type::FIXED;
							window_button->size = { 110, 30 };
							window_button->margin = { 0, 0, 10, 0 };
							window_button->on_click = [this](button::ptr)
								{
									auto w = std::make_shared<GUI::Elements::window>();
									w->set_title("Fades in, fades out");
									w->width_size = GUI::size_type::FIXED;
									w->height_size = GUI::size_type::FIXED;
									w->size = { 260, 140 };
									w->pos = { 300, 200 };
									add_child(w);
								};
							progress_row->add_child(window_button);

							// Edit text fields with the effects: a text box is an element too,
							// so the same flags apply (opt-in here; text boxes default to none).
							auto fields = add_row(30);
							int field_index = 0;
							for (const char* hint_text : { "Reveal + edge light", "Shine on hover", "All three" })
							{
								auto field = std::make_shared<edit_text>();
								field->docking = GUI::dock::LEFT;
								field->width_size = GUI::size_type::FIXED;
								field->size = { 180, 30 };
								field->margin = { 0, 0, 10, 0 };
								field->placeholder = hint_text;
								auto& light = field->add_effect<GUI::LightOverlay>();
								light.reveal = field_index != 1;
								light.border = field_index != 1;
								light.shine = field_index >= 1;
								light.radius = 3.0f;
								fields->add_child(field);
								field_index++;
							}

							docker->get_tabs()->add_page("Effects demo", page);
						};

					GUI::Elements::Debug::OutputWindow::on_open_file = [this](std::string file, int line, int column)
						{
							open_code_editor(std::move(file), line, column);
						};

					// The ribbon replaces the menu strip. The menus above stay as the list
					// of commands (each item's on_click is what it does); the ribbon shows
					// them as tabs of captioned groups. The strip itself is not added. The
					// old "Help" entry did nothing, so it has no tab.
					{
						using namespace GUI::Elements;

						auto emoji = [](const char8_t* s) { return std::string(reinterpret_cast<const char*>(s)); };
						auto find = [](menu_list::ptr menu_to_search, const char* text) -> menu_list_element::ptr
							{
								for (auto& item : menu_to_search->get_items())
									if (item->text == text)
										return item;
								return nullptr;
							};

						auto rb = std::make_shared<ribbon>();

						// With the system title bar gone the tab bar is the title bar.
						if (Window::has_custom_frame())
						{
							rb->set_window_icon("app");
							rb->set_window_controls(true);
							rb->set_window_title("Spectrum");
						}

						auto file_tab = rb->add_tab("File");
						auto scene_group = file_tab->add_group("Scene");
						scene_group->add_command(commands, "file.new");
						scene_group->add_command(commands, "file.open");
						scene_group->add_command(commands, "file.save");
						file_tab->add_group("Import")->add_command(commands, "file.import_materialx");
						auto application_group = file_tab->add_group("Application");
						application_group->add_command(commands, "file.quit");

						// When the window gets narrow the groups with the lowest priority shrink
						// first: the scene commands stay large longest, import goes first.
						scene_group->set_priority(3);
						application_group->set_priority(1);

						auto edit_tab = rb->add_tab("Edit");
						edit_tab->add_group("Debug")->add_menu_item(find(edit, "Debug Graph"), emoji(u8"\U0001F41E"));
						auto create_group = edit_tab->add_group("Create");
						create_group->add_menu_item(find(edit, "Add smth"), emoji(u8"➕"));
						create_group->set_priority(2);

						auto test_tab = rb->add_tab("Test");
						auto editors = test_tab->add_group("Editors");
						editors->set_priority(2);
						editors->add_menu_item(find(test, "Editor"), emoji(u8"✏"));
						editors->add_menu_item(find(test, "Code editor"), emoji(u8"\U0001F4BB"));
						auto demos = test_tab->add_group("Demos");
						demos->add_menu_item(find(test, "Widgets"), emoji(u8"\U0001F9F0"));
						demos->add_menu_item(find(test, "Effects"), emoji(u8"✨"));
						demos->add_menu_item(find(test, "Ribbon demo"), emoji(u8"\U0001F39B"));

						add_child(rb);

						// After the ribbon, so its Alt key mode sees the keys first.
						commands.install_shortcuts(*this);
					}

					// Shows an element's `tooltip` after a short hover (e.g. the
					// code editor's compile errors).
					add_child(std::make_shared<GUI::Elements::tooltip_manager>());

					// Timed notifications (GUI::Elements::toast_manager::show from anywhere).
					add_child(std::make_shared<GUI::Elements::toast_manager>());
				}
				{
					GUI::Elements::status_bar::ptr bar(new GUI::Elements::status_bar());
					label_fps = GUI::Elements::label::ptr(new GUI::Elements::label());
					instance_info = GUI::Elements::label::ptr(new GUI::Elements::label());
					label_tiles = GUI::Elements::label::ptr(new GUI::Elements::label());
					label_graph_cache = GUI::Elements::label::ptr(new GUI::Elements::label());

					bar->add_child(label_fps);
					bar->add_child(label_tiles);
					bar->add_child(label_graph_cache);

					bar->add_child(instance_info);
					instance_info->docking = GUI::dock::RIGHT;
					label_tiles->margin = { 20, 0, 0, 0 };
					label_graph_cache->margin = { 20, 0, 0, 0 };
					add_child(bar);
				}


				{
					EVENT("Start Asset Explorer");
					auto dock = d->get_dock(GUI::dock::RIGHT);
					GUI::Elements::asset_explorer::ptr cont(new GUI::Elements::asset_explorer());
					// Before Asset Explorer: the last page added is the one shown,
					// and the debug view only renders while it's on screen.
					if (drawer)
						dock->get_tabs()->add_page("Debug View", drawer->debug_window);
					dock->get_tabs()->add_page("Asset Explorer", cont);
					dock->size = { 400, 400 };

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
					GUI::Elements::asset_item::on_open_preview = [this](std::shared_ptr<Asset> a)
					{
						if (!a) return;
						auto wnd     = std::make_shared<GUI::Elements::window>();
						auto content = std::make_shared<asset_preview_content>(a);
						wnd->add_child(content);
						wnd->pos  = { 250, 250 };
						wnd->size = { 520, 560 };
						if (auto ui = get_user_ui()) ui->add_child(wnd);
					};

					// Live material preview embedded in the material graph's output node.
					MaterialGraph::create_preview_hook = [](std::shared_ptr<Asset> a) -> GUI::base::ptr
					{
						if (!a) return nullptr;
						auto box         = std::make_shared<GUI::base>();
						box->width_size  = GUI::size_type::FIXED;
						box->height_size = GUI::size_type::FIXED;
						box->size        = { 160, 160 };
						box->add_child(std::make_shared<asset_preview_content>(a));
						return box;
					};

					// Per-node live-value thumbnail (see node_preview_thumbnail).
					MaterialGraph::create_node_preview_hook = [](std::shared_ptr<Asset> a, FlowGraph::Node* node) -> GUI::base::ptr
					{
						if (!a || !node) return nullptr;
						return std::make_shared<node_preview_thumbnail>(a, node);
					};

					// Builds the "Material Settings" panel embedded in a
					// material graph's editor dock -- see materials::
					// open_material_editor, which is what actually wraps the
					// canvas+panel together now (called wherever a material
					// graph gets opened, e.g. AssetExplorer's "Edit").
					// Materials can't build main.cpp's material_settings_panel
					// directly (it's app-layer GUI), hence the hook.
					materials::create_settings_panel_hook = [](materials::universal_material* mat, ::FlowGraph::graph* g) -> GUI::base::ptr
					{
						return std::make_shared<material_settings_panel>(mat, g);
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
					EVENT("End Asset Explorer");
				}
			}
		}
	}

	~GraphRender() override
	{

	}


	void stop()
	{

		alive = false;
		task_end.wait();

		// What is left in the queue are UI tasks (a FlowGraph canvas adding its nodes, say) that process_ui would
		// have run under the GUI scope. The UI thread has stopped, so this thread owns the UI now; without the
		// scope add_child's thread check asserts.
		THREAD_SCOPE(GUI);
		while (Events::Runner::has_tasks())
		{
			PROFILE(L"process_tasks");
			Events::Runner::process_tasks();
		}
	}

	void start()
	{
		promise_end = {};
		task_end = promise_end.get_future();
		alive = true;
		//task_future = thread_pool::get().enqueue([this]()
		//	{
		render();
		//	});

	}
	void on_resize(vec2 size) override
	{
		Log::get() << "[Resize] window resize requested " << size.x << "x" << size.y
			<< " (clamped from previous new_size " << new_size.x << "x" << new_size.y << ")" << Log::endl;
		std::unique_lock<std::mutex> lock(resize_mutex);
		new_size = vec2::max(size, vec2{ 64, 64 });
		const uint64_t target = ++resize_requested;

		// Wait for a frame made at this size (not before the render loop runs; the timeout keeps a
		// stalled renderer from freezing the window).
		if (alive)
		{
			const auto w0 = std::chrono::steady_clock::now();
			const bool ok = resize_cv.wait_for(lock, std::chrono::milliseconds(100), [&] { return resize_presented >= target; });
			FILE* f = nullptr;	// TEMP-DEBUG
			if (fopen_s(&f, "resize_debug.temp", "a") == 0 && f)
			{
				fprintf(f, "on_resize gen %llu (%.0fx%.0f): waited %.1f ms%s\n", (unsigned long long)target, size.x, size.y,
					std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - w0).count(), ok ? "" : " (TIMEOUT)");
				fclose(f);
			}
		}

		/*bool was_alive = alive;
	if (was_alive) stop();

	//Sleep(10);
	if (was_alive)
	{

		start();
		RenderSystem::get().device().get_queue(CommandListType::DIRECT)->signal_and_wait();
		RenderSystem::get().device().get_queue(CommandListType::COMPUTE)->signal_and_wait();
		RenderSystem::get().device().get_queue(CommandListType::COPY)->signal_and_wait();
}*/

	}


	void on_size_changed(const vec2& r) override
	{
		user_interface::on_size_changed(r);
	}
};

class RenderApplication : public Application
{
	friend class Singleton<Application>;


	std::shared_ptr<GraphRender> main_window;
#ifdef OCULUS_SUPPORT
	std::shared_ptr<OVRRender> ovr;
#endif
	// TODO:: shared_objects
	std::atomic<bool> need_reload_resource;
	std::atomic<bool> need_print_screen;

protected:
	RenderApplication()
	{
		THREAD_SCOPE(GUI);
		FileSystem::get().register_provider(std::make_shared<native_file_provider>());
		GraphicsSystem::create();

		main_window = std::make_shared<GraphRender>();
		main_window->start();
	}

	~RenderApplication() override
	{
		shutdown();
		main_window->stop();
		// The window owns the swapchain; its images and semaphores must be idle
		// before it is destroyed.
		RenderSystem::get().device().wait_idle();
		main_window = nullptr;
		scheduler::reset();
		GraphicsSystem::reset();
	}


	void on_tick() override
	{
	//	if (GetAsyncKeyState(VK_ESCAPE))
	//		shutdown();

		Window::process_messages();
	}

	std::vector<std::string> file_open(const std::string& Name, const std::string& StartPath,
		const std::string& Extension) override
	{
		return Window::file_open(Name, StartPath, Extension);
	}
};

void SetupDebug()
{
	Log::create<WinErrorLogger>();
	FileTXTLogger::create();
	VSOutputLogger::create();
	//  ConsoleLogger::create();
	Log::get().set_logging_level(Log::LEVEL_ALL);
	// Here we can disable some of notification types
	ClassLogger<resource_system>::get().set_logging_level(Log::LEVEL_INFO);
	ClassLogger<Resource>::get().set_logging_level(Log::LEVEL_INFO);
	ClassLogger<HAL::Resource>::get().set_logging_level(Log::LEVEL_INFO);
	Log::get() << Log::LEVEL_INFO << "info text" << Log::endl;
	Log::get() << Log::LEVEL_WARNING << "warning text" << Log::endl;
	Log::get() << Log::LEVEL_DEBUG << "debug text" << Log::endl;
	Log::get() << Log::LEVEL_ERROR << "error text" << Log::endl;
}

struct test
{
	std::string str = "wtf";
	vec4 data = { 1, 2, 3, 4 };

	std::vector<vec2> vec;

	test()
	{
		vec.emplace_back(1, 2);
		vec.emplace_back(3, 4);
		vec.emplace_back(5, 6);
	}

	template <class T = void>
	void foo() requires(false)
	{}

	SERIALIZE()
	{
		ar&  NVP(str)& NVP(data)& NVP(vec);
	}
} v;

#include <shellscalingapi.h>

int APIENTRY WinMain(_In_ HINSTANCE hinst,
	_In_opt_ HINSTANCE,
	_In_ LPTSTR,
	_In_ int)
{
//	setlocale(LC_ALL, "");
	CoInitialize(NULL);
	SetProcessDpiAwareness(PROCESS_PER_MONITOR_DPI_AWARE);

	// Scratch output from debugging sessions (*.temp, gitignored) is per-run: clear the working directory's leftovers.
	{
		std::error_code ec;
		for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::current_path(ec), ec))
			if (entry.is_regular_file(ec) && entry.path().extension() == ".temp")
				std::filesystem::remove(entry.path(), ec);
	}

	FlowGraph::FlowSystem::get().register_node("file", []()-> FlowGraph::graph::ptr
		{
			auto f = FileSystem::get().get_file(to_path("graph.flg"));

			if (f)
				return Serializer::deserialize<FlowGraph::graph>(f->load_all());

			return nullptr;
		});

	MaterialXLibrary::get().register_nodes(to_path("materialx"), to_path("shaders/materialx/mx_stdlib.hlsl"));

	auto result_code = 0;
	SetupDebug();

	EVENT("start");
	Log::get() << thread_pool::get().describe() << Log::endl;
	Application::create<RenderApplication>();
	EVENT("create");


	// There can be error while creating, so test
	if (Application::is_good())
	{
		EVENT("run");
		Application::get().run(); // TODO: Create task and run engine (scheduling tasks)
		Application::reset();
	}

	else
		result_code = S_FALSE;

	CounterManager::get().print();
	EVENT("end");
	CoUninitialize();

	return result_code;
}
