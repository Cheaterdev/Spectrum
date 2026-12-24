#include "Viewport.h"

triangle_drawer::~triangle_drawer()
		 {
 RenderSystem::get().device().wait_idle();
		 }

triangle_drawer::triangle_drawer() : VariableContext(L"triangle_drawer")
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

bool triangle_drawer::on_wheel(mouse_wheel type, float value, vec2 pos)
{
	scale_speed += value * 0.1f;
	wheel_pos = pos;
	return true;
}

void triangle_drawer::think(float dt)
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

void triangle_drawer::generate(Graph& graph)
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

void triangle_drawer::draw(base::Context& t)
{
	auto saved_srv = texture.texture.texture_2d;
	if (t.result_texture_srv) texture.texture.texture_2d = t.result_texture_srv;
	image::draw(t);
	texture.texture.texture_2d = saved_srv;
}

void triangle_drawer::on_bounds_changed(const rect& r)
{
	base::on_bounds_changed(r);
	if (r.w <= 64 || r.h <= 64) return;
	ivec2 size = r.size;
	cam.set_projection_params(math::pi / 4, float(r.w) / r.h, 1, 1500);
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

GUI::base::ptr create_viewport_toolbar(Graph& graph)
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
			[&graph, mode, force_non_dlssrr]()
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
				[&graph, src]()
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
				[&graph, src]()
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
				[&graph, src]()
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
	if (Nvidia::DLSS::get().available())
	{
		struct DlssOpt { const char* name; Nvidia::DLSSMode mode; };
		static const DlssOpt dlss_opts[] = {
			{ "Max Performance",   Nvidia::DLSSMode::MaxPerformance },
			{ "Balanced",          Nvidia::DLSSMode::Balanced },
			{ "Max Quality",       Nvidia::DLSSMode::MaxQuality },
			{ "Ultra Quality",     Nvidia::DLSSMode::UltraQuality },
			{ "Ultra Performance", Nvidia::DLSSMode::UltraPerformance },
			{ "DLAA",              Nvidia::DLSSMode::DLAA },
		};

		auto dlss_combo = std::make_shared<GUI::Elements::combo_box>();
		dlss_combo->docking = GUI::dock::TOP;
		dlss_combo->size = { 140, 24 };
		for (auto& o : dlss_opts)
		{
			// Skip modes SL reports unsupported (e.g. UltraQuality
			// at 1920x1080 returns render_size (0,0)).
			Nvidia::DLSSOptimalSettings probe{};
			if (!Nvidia::DLSS::get().get_optimal_settings(o.mode, { 1920, 1080 }, /*hdr=*/true, probe))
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
			Nvidia::DLSSOptimalSettings settings{};
			if (Nvidia::DLSS::get().get_optimal_settings(g_upscaling_dlss_mode, { 1920, 1080 }, true, settings) &&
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

	return toolbar;
}
