module Graphics:StencilRenderer;
import RenderSystem;

import :EngineAssets;
import :BRDF;

import :Materials.UniversalMaterial;
import :QuantaSplat;
import GUI;

using namespace GUI;

using namespace Elements;
using namespace FrameGraph;

import :Materials.PreviewSession;
import :AssetExplorer;


using namespace HAL;
void stencil_renderer::select_current()
{
	selected.clear();

	if (mouse_on_object.first)
	{
		selected.push_back(mouse_on_object);
		auto& draw = mouse_on_object.first->rendering[mouse_on_object.second];
		pivot_pos = -(draw.primitive->get_min() + draw.primitive->get_max()) / 2;
		//  center_pos = mouse_on_object.first->nodes[draw.node_index]->mesh_matrix[3] - pivot_pos
		center_pos = vec3(mouse_on_object.first->local_transform[3].xyz) - pivot_pos;
	}
}

bool stencil_renderer::on_mouse_action(mouse_action action, mouse_button button, vec2 pos)
{
	if (action == mouse_action::DOWN)
		focus(); // clicking the viewport focuses it, so WASD/QE reach us

	// Right-drag = camera look (Unreal-style). A right-click without a drag falls
	// through to the context-menu logic below.
	if (action == mouse_action::DOWN && button == mouse_button::RIGHT)
	{
		looking     = true;
		rmb_dragged = false;
		look_last   = pos;
		set_movable(true);
	}

	if (action == mouse_action::DOWN && button == mouse_button::LEFT)
	{
		if (selected.empty() || mouse_on_axis == -1)
		{
			select_current();
			selected_axis = -1;
		}

		else
		{
			selected_axis = mouse_on_axis;
			if (is_rotate())
			{
				// rotate about the picked axis: drag plane is perpendicular to it
				vec3 axis = get_axis(selected_axis - 3);
				current_plane = plane(axis, center_pos);
				rot_prev = get_current_pos() - center_pos;
				rot_prev.normalize();
			}
			else
			{
				current_plane = plane(get_normal(selected_axis), center_pos);
				mouse_pos = get_current_pos();
			}

			set_movable(true);
		}
	}

	if (action == mouse_action::UP || action == mouse_action::CANCEL)
		set_movable(false);
	if ((action == mouse_action::UP || action == mouse_action::CANCEL) && button == mouse_button::RIGHT)
		looking = false;
	if (action == mouse_action::UP && button == mouse_button::RIGHT && !rmb_dragged)
	{
		if (selected.size() && mouse_on_object == selected[0])
		{
			menu_list::ptr menu(new menu_list());
			menu->add_item("edit material")->on_click = [this](menu_list_element::ptr e)
			{
				if (mouse_on_object.first)
				{
					auto& draw   = mouse_on_object.first->rendering[mouse_on_object.second];
					auto& mat    = draw.material;
					auto g       = static_cast<materials::universal_material*>(mat->get_ptr().get())->get_graph();
					auto content = materials::open_material_editor(g);

					GUI::Elements::tab_button::ptr btn;
					if (GUI::Elements::FlowGraph::manager::on_open_tab)
						btn = GUI::Elements::FlowGraph::manager::on_open_tab(g->name, content);
					else
					{
						window::ptr wnd(new window);
						user_ui->add_child(wnd);
						dock_base::ptr dock(new dock_base);
						wnd->add_child(dock);
						btn = dock->get_tabs()->add_page(g->name, content);
						wnd->pos = { 200, 200 };
						wnd->size = { 300, 300 };
					}
					GUI::Elements::FlowGraph::manager::get().register_tab(g, btn);
				}

			};

			menu->add_item("create material")->on_click = [this](menu_list_element::ptr e)
			{
				if (mouse_on_object.first)
				{

					auto make_material = [](float3 color, float roughness, float metallic) {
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


						materials::universal_material* m = (new materials::universal_material(graph));
						//m->generate_material();
						m->register_new();
						return m->get_ptr<MaterialAsset>();
					};



					MaterialAsset::ptr base_mat = make_material({ 1,1,1 }, 1, 0);

					auto& draw = mouse_on_object.first->rendering[mouse_on_object.second];
					//mouse_on_object.first->overrided_material.emplace_back();// [draw.mesh->material];

					//draw.mesh->material = mouse_on_object.first->overrided_material.size() - 1;

					// fix me
				//	draw.mesh->material = mouse_on_object.first->register_material(base_mat);

					mouse_on_object.first->override_material(mouse_on_object.second, base_mat);
					auto g       = static_cast<materials::universal_material*>(base_mat->get_ptr().get())->get_graph();
					auto content = materials::open_material_editor(g);

					GUI::Elements::tab_button::ptr btn;
					if (GUI::Elements::FlowGraph::manager::on_open_tab)
						btn = GUI::Elements::FlowGraph::manager::on_open_tab(g->name, content);
					else
					{
						window::ptr wnd(new window);
						user_ui->add_child(wnd);
						dock_base::ptr dock(new dock_base);
						wnd->add_child(dock);
						btn = dock->get_tabs()->add_page(g->name, content);
						wnd->pos = { 200, 200 };
						wnd->size = { 300, 300 };
					}
					GUI::Elements::FlowGraph::manager::get().register_tab(g, btn);
				}
			};

			menu->pos = vec2(pos);
			run_on_ui([this, menu]()
				{
					menu->self_open(user_ui);
				});
		}
		else
			selected.clear();
	}


	return base::on_mouse_action(action, button, pos) | true;
}

bool stencil_renderer::on_mouse_move(vec2 pos)
{
	if (looking)
	{
		vec2 delta = pos - look_last;
		look_last  = pos;
		float adx = delta.x < 0 ? -delta.x : delta.x;
		float ady = delta.y < 0 ? -delta.y : delta.y;
		if (adx + ady > 2.0f)
			rmb_dragged = true; // it's a look-drag, not a click
		if (rmb_dragged && player_cam)
			player_cam->add_look(delta);
		return true;
	}

	vec2 local = (pos - get_render_bounds().pos) / vec2(get_render_bounds().size);
	mouse_uv  = local;
	direction = player_cam->to_direction(local);
	prev_mouse_pos = mouse_pos;
	mouse_pos = get_current_pos();

	if (is_pressed() && selected_axis != -1 && is_rotate())
	{
		vec3 axis = get_axis(selected_axis - 3);
		vec3 cur  = get_current_pos() - center_pos;
		cur.normalize();

		float cosA = math::clamp(vec3::dot(rot_prev, cur), -1.0f, 1.0f);
		float sinA = vec3::dot(axis, vec3::cross(rot_prev, cur));
		float dphi = math::acos(cosA) * (sinA < 0 ? 1.0f : -1.0f);
		rot_prev = cur;

		if (selected.size() && dphi != 0.0f)
		{
			quat q(axis, dphi);
			run_on_ui([this, q]() {
				quat  lq = q;
				auto& T  = selected[0].first->local_transform;
				for (int c = 0; c < 3; c++)
				{
					vec3 b = vec3(T[c].x, T[c].y, T[c].z);
					vec3 r = lq.rotate(b);
					T[c] = float4(r, T[c].w);
				}
				selected[0].first->update_layout();
				});
		}
	}
	else if (is_pressed() && selected_axis != -1)
	{
		center_pos += (mouse_pos - prev_mouse_pos) * get_axis(selected_axis);
		if (selected.size())
		{
			auto& draw = selected[0].first->rendering[selected[0].second];
			run_on_ui([this]() {
				selected[0].first->local_transform[3] = float4(center_pos + pivot_pos, 1);
				selected[0].first->update_layout();
				});
		}
	}

	return base::on_mouse_move(pos) | true;;
}

void stencil_renderer::on_key_action(key_action action, KeyCode key, key_mods mods)
{
	const int code = std::to_underlying(key);
	if (code >= 0 && code < 256) camera_keys[code] = (action == key_action::DOWN);
	update_move_input();
}

void stencil_renderer::update_move_input()
{
	if (!player_cam) return;
	auto k = [this](int vk) { return camera_keys[vk] ? 1.0f : 0.0f; };
	player_cam->move_input = {
		k('D') - k('A'),   // right
		k('E') - k('Q'),   // up
		k('W') - k('S')    // forward
	};
	player_cam->fast_move = camera_keys[std::to_underlying(KeyCode::Shift)];
}

float3 stencil_renderer::get_axis(int axis)
{
	return float3(axis == 0, axis == 1, axis == 2);
}

float3 stencil_renderer::get_current_pos()
{
	//    plane p(get_normal(selected_axis), center_pos);
	ray r(cam.position, direction);
	vec3 res;
	r.intersect(current_plane, res);
	return res;
}

float3 stencil_renderer::get_normal(int axis)
{
	auto n1 = float3(axis == 1, (axis == 0 || axis == 2), 0);
	auto n2 = float3(axis == 2, 0, axis == 1 || axis == 0);
	return abs(vec3::dot(n1, direction)) > abs(vec3::dot(n2, direction)) ? n1 : n2;
}

bool stencil_renderer::can_accept(GUI::drag_n_drop_package::ptr p)
{
	if (p->name != "asset") return false;

	return true;
}

void stencil_renderer::on_drop_move(GUI::drag_n_drop_package::ptr p, vec2)
{
	auto item = p->element.lock()->get_ptr<GUI::Elements::asset_item>();

	if (!item)
		return;

	if (item->asset->get_type() == Asset_Type::MATERIAL)
		select_current();
}

bool stencil_renderer::on_drop(GUI::drag_n_drop_package::ptr p, vec2 m)
{
	auto item = p->element.lock()->get_ptr<GUI::Elements::asset_item>();

	if (!item)
		return false;

	// The frames after it too: the ray tracing state object takes the new materials in on the next RTX update.
	PROFILE_CAPTURE("drop asset", 120);
	Asset::ptr asset;
	{
		PROFILE(L"drop_load_asset");
		asset = item->asset->get_asset();
	}
	if (!asset) return false;

	if (asset->get_type() == Asset_Type::MESH)
	{


		auto mesh = std::static_pointer_cast<MeshAsset>(item->asset->get_asset());


		user_ui->message_box("static?", "static?", [this, mesh](bool v) {
			// 60 frames on: what the add queues for the render thread (scene caches, VSM, GI, uploads) lands in the capture.
			PROFILE_CAPTURE("add mesh instance", 60);
			std::shared_ptr<MeshAssetInstance> instance;
			{
				PROFILE(L"add_create_instance");
				instance = mesh->create_instance();
			}
			instance->type = v ? MESH_TYPE::STATIC : MESH_TYPE::DYNAMIC;
			{
				PROFILE(L"add_scene_add_child");
				scene->add_child(instance);
			}
			});


	}

	if (asset->get_type() == Asset_Type::MATERIAL)
	{
		auto material = item->asset->get_asset()->get_ptr<MaterialAsset>();

		//	MeshAssetInstance::ptr m(new MeshAssetInstance(mesh));

		//scene->add_child(m);
		if (mouse_on_object.first)
		{

			mouse_on_object.first->override_material(mouse_on_object.second, material);
			//.	auto& draw = mouse_on_object.first->rendering[mouse_on_object.second];
			//	mouse_on_object.first->override_material(draw.mesh->material, material);
		}

	}

	return true;
	//throw std::runtime_error("The method or operation is not implemented.");
}

void stencil_renderer::build_rings(float radius, float thickness)
{
	const int   N  = 64;
	const float r1 = radius;             // outer
	const float r0 = radius - thickness; // inner

	// For the ring that rotates about axis a, its plane is spanned by the other two axes.
	static const vec3 U[3] = { vec3(0,1,0), vec3(0,0,1), vec3(1,0,0) };
	static const vec3 V[3] = { vec3(0,0,1), vec3(1,0,0), vec3(0,1,0) };

	std::vector<vec4>         verts;
	std::vector<unsigned int> indices;
	verts.reserve(3 * 2 * N);
	indices.reserve(3 * 6 * N);

	for (int a = 0; a < 3; a++)
	{
		uint base = (uint)verts.size();
		uint ioff = (uint)indices.size();

		for (int i = 0; i < N; i++)
		{
			float ang = (float(i) / N) * math::two_pi;
			vec3  dir = U[a] * math::cos(ang) + V[a] * math::sin(ang);
			verts.push_back(vec4(dir * r0, 0)); // inner
			verts.push_back(vec4(dir * r1, 0)); // outer
		}
		for (int i = 0; i < N; i++)
		{
			uint i0 = base + (i * 2);
			uint i1 = base + (i * 2 + 1);
			uint i2 = base + (((i + 1) % N) * 2);
			uint i3 = base + (((i + 1) % N) * 2 + 1);
			indices.push_back(i0); indices.push_back(i1); indices.push_back(i3);
			indices.push_back(i0); indices.push_back(i3); indices.push_back(i2);
		}
		ring_ranges[a] = { ioff, (uint)indices.size() - ioff };
	}

	ring_index_buffer  = Helpers::make_buffer<unsigned int>(RenderSystem::get().device(), indices);
	ring_vertex_buffer = HAL::StructuredBufferView<vec4>(RenderSystem::get().device(), (uint)verts.size());

	auto list = RenderSystem::get().device().get_upload_list();
	list->get_copy().update(ring_vertex_buffer, 0, verts);
	list->execute_and_wait();
}

stencil_renderer::stencil_renderer() : VariableContext(L"stencil")
{
	docking = GUI::dock::PARENT;
	clickable = true;

	cam.set_projection_params(0, 0.01f, 0, 0.01f, 0.1f, 1000);

	geometry_indicator = std::make_shared<label>();
	geometry_indicator->docking = GUI::dock::BOTTOM;
	geometry_indicator->clickable = false;
	geometry_indicator->magnet_text = FW1_RIGHT | FW1_BOTTOM | FW1_NOWORDWRAP;
	geometry_indicator->margin = { 0, 0, 8, 6 };
	GUI::base::add_child(geometry_indicator);

	axis = EngineAssets::axis.get_asset()->create_instance();

	debug_scene = std::make_shared<Scene>();
	debug_scene->add_child(axis);

	std::vector<unsigned int> data = { 3, 1, 0,
	2, 1, 3,
	0, 5, 4,
	1, 5, 0,
	3, 4, 7,
	0, 4, 3,
	1, 6, 5,
	2, 6, 1,
	2, 7, 6,
	3, 7, 2,
	6, 4, 5,
	7, 4, 6,
	};

	std::vector<vec4> verts(8);
	verts[0] = vec4(-1.0f,  1.0f, -1.0f, 0);
	verts[1] = vec4( 1.0f,  1.0f, -1.0f, 0);
	verts[2] = vec4( 1.0f,  1.0f,  1.0f, 0);
	verts[3] = vec4(-1.0f,  1.0f,  1.0f, 0);
	verts[4] = vec4(-1.0f, -1.0f, -1.0f, 0);
	verts[5] = vec4( 1.0f, -1.0f, -1.0f, 0);
	verts[6] = vec4( 1.0f, -1.0f,  1.0f, 0);
	verts[7] = vec4(-1.0f, -1.0f,  1.0f, 0);
	index_buffer = Helpers::make_buffer<unsigned int>(RenderSystem::get().device(), data);

	vertex_buffer = HAL::StructuredBufferView<vec4>(RenderSystem::get().device(), 8);

	auto list = RenderSystem::get().device().get_upload_list();
	list->get_copy().update(vertex_buffer, 0, verts);
	list->execute_and_wait();

	// ---- Pass function members -----------------------------------------------

	m_render_resolve = [this](Passes::Editor::stencil_gizmo_resolve::Context& data, FrameGraph::FrameContext& context)
	{
		if (selected.empty())
			return;

		auto& graphics = context.get_list()->get_graphics();
		graphics.set_signature(Layouts::DefaultLayout);
		graphics.set_viewport(data.ResultTexture->get_viewport());
		graphics.set_scissor(data.ResultTexture->get_scissor());
		{
			RT::Frame::SingleColor rt;
			rt.GetColor() = data.ResultTexture->render_target;
			graphics.set_rtv(rt);
		}

		PROFILE(L"stencil_gizmo_resolve");
		graphics.set_pipeline<PSOS::Editor::GizmoResolve>();
		graphics.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);
		{
			Slots::Editor::GizmoResolveData resolve;
			resolve.GetSource()        = *data.GizmoColor;
			resolve.GetOutline_color() = { 1.0f * overlay_intensity, 0.5f * overlay_intensity, 0, float(outline_opacity) };
			resolve.GetEdge()          = data.OutlineEdge->texture_2d;
			graphics.set(resolve);
		}
		graphics.draw(4);
	};

	m_render_outline = [this](Passes::Editor::stencil_outline_temporal::Context& data, FrameGraph::FrameContext& context)
	{
		if (selected.empty() || !selected[0].first)
		{
			outline_last_id = 0;
			return;
		}

		auto& compute = context.get_list()->get_compute();
		compute.set_signature(Layouts::DefaultLayout);
		// FrameInfo: camera / prevCamera for the sky reprojection.
		context.graph->set_slot(SlotID::FrameInfo, compute);

		const uint64_t frame = context.graph->get_context<TimeInfo>().frame;
		const uint     id    = object_id_of(selected[0]);
		const ivec2    size  = data.OutlineEdge->get_size();
		const bool reset = outline_last_id != id || outline_last_frame + 1 != frame || outline_last_size != size;
		outline_last_id    = id;
		outline_last_frame = frame;
		outline_last_size  = size;

		{
			PROFILE(L"stencil_outline_edge");
			compute.set_pipeline<PSOS::Editor::OutlineTemporal>();

			Slots::Editor::OutlineData params;
			params.GetMask()           = data.GizmoColor->texture_2d;
			params.GetDepth()          = data.GBuffer_Depth->texture_2d;
			params.GetMotion()         = data.GBuffer_Speed->texture_2d;
			params.GetHistory()        = data.OutlineHistory->texture_2d;
			params.GetEdge()           = data.OutlineEdge->rw_texture_2d;
			params.GetWidth()          = outline_width;
			params.GetHistory_weight() = outline_history_weight;
			params.GetReset()          = reset ? 1u : 0u;
			compute.set(params);
			compute.dispatch(size, ivec2{ 8, 8 });
		}
		{
			PROFILE(L"stencil_outline_history");
			compute.set_pipeline<PSOS::Editor::OutlineCopy>();

			Slots::Editor::OutlineCopy params;
			params.GetSource() = data.OutlineEdge->texture_2d;
			params.GetTarget() = data.OutlineHistory->rw_texture_2d;
			compute.set(params);
			compute.dispatch(size, ivec2{ 8, 8 });
		}
	};

	m_render = [this](Passes::Editor::stencil_renderer::Context& data, FrameGraph::FrameContext& context)
	{
		auto& list     = *context.get_list();
		auto& graphics = list.get_graphics();
		auto& compute  = list.get_compute();
		auto& copy     = list.get_copy();

		vec2 uv = mouse_uv;
		bool mouse_inside = uv.x >= 0 && uv.y >= 0 && uv.x < 1 && uv.y < 1;

		{
			PROFILE(L"stencil_object_pick");
			if (mouse_inside)
			{
				ivec2 size = data.GBuffer_ObjectID->get_size();
				ivec3 px   = { int(uv.x * size.x), int(uv.y * size.y), 0 };
				copy.read_texture(data.GBuffer_ObjectID->resource.get(), px, { 1, 1, 1 }, 0,
					[this](std::span<std::byte> memory, TextureFootprint)
				{
					uint id = *reinterpret_cast<const uint*>(memory.data());
					run([this, id]() { mouse_on_object = find_object(id); });
				});
			}
			else
				run([this]() { mouse_on_object = {}; });
		}

		// Cleared every frame so the readback below reports "no handle" while
		// nothing is selected and the gizmo isn't drawn.
		compute.clear(*data.axis_id_buffer);

		auto selection = selected.empty() ? std::pair<MeshAssetInstance::ptr, int>{} : selected[0];

		// Cleared even with nothing selected: stencil_gizmo_resolve reads it every frame.
		graphics.set_signature(Layouts::DefaultLayout);
		graphics.set_viewport(data.GizmoColor->get_viewport());
		graphics.set_scissor(data.GizmoColor->get_scissor());
		{
			RT::Frame::SingleColor rt;
			rt.GetColor() = data.GizmoColor->render_target;
			graphics.set_rtv(rt, HAL::RTOptions::Default | HAL::RTOptions::ClearColor, 0.0f, 0, vec4(0, 0, 0, 0));
		}

		if (selection.first)
		{
			graphics.set(scene->compiledScene);
			context.graph->set_slot(SlotID::FrameInfo, graphics);

			draw_mask(graphics, data, selection);

			{
				ivec2 size = data.GizmoColor->get_size();
				Slots::Editor::PickerBuffer picker;
				picker.GetViewBuffer() = *data.axis_id_buffer;
				picker.GetMouse_pos()  = mouse_inside ? uint2(uint(uv.x * size.x), uint(uv.y * size.y)) : uint2(~0u, ~0u);
				graphics.set(picker);
			}

			draw_gizmo(graphics);
		}

		copy.read<uint>(*data.axis_id_buffer, 0, 1, [this](std::span<uint> memory)
		{
			uint key = *memory.data();
			int axis = int(key & 0xF) - 1;
			run([this, axis]() { mouse_on_axis = axis; });
		});
	};
}

// The selected part's silhouette, flat, into the gizmo target (alpha 0.5): the
// resolve pass turns it into the outline. Drawn with the unjittered camera, so
// the shape is the same every frame.
void stencil_renderer::draw_mask(HAL::GraphicsContext& graphics, Passes::Editor::stencil_renderer::Context& data,
	const std::pair<MeshAssetInstance::ptr, int>& selection)
{
	PROFILE(L"stencil_mask");

	if (!RenderSystem::get().device().is_mesh_shader_supported())
		return;

	graphics.set_index_buffer(HAL::Views::IndexBuffer());
	{
		Slots::Frame::FrameInfo frameInfo;
		frameInfo.GetCamera()         = mask_cam.camera_cb.current;
		frameInfo.GetBrdf()           = EngineAssets::brdf.get_asset()->get_texture()->texture_3d().texture_3d;
		frameInfo.GetBestFitNormals() = EngineAssets::best_fit_normals.get_asset()->get_texture()->texture_2d().texture_2d;
		graphics.set(frameInfo);
	}
	{
		Slots::Editor::MaskDepth mask;
		const ivec2 target_size = data.GizmoColor->get_size();
		mask.GetScene_depth()     = data.GBuffer_Depth->texture_2d;
		mask.GetInv_target_size() = { 1.0f / target_size.x, 1.0f / target_size.y };
		mask.GetJitter_uv()       = { main_jitter.x, -main_jitter.y };
		mask.GetObject_ids()      = *data.GBuffer_ObjectID;
		mask.GetSelected_id()     = object_id_of(selection);
		graphics.set(mask);
	}
	graphics.set_pipeline<PSOS::Editor::DrawMask>();
	graphics.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::LIST);

	auto& m = selection.first->rendering[selection.second];
	graphics.set(m.compiled_mesh_info);
	graphics.set(m.mesh_instance_info);
	graphics.dispatch_mesh(m.dispatch_mesh_arguments);
}

void stencil_renderer::draw_gizmo(HAL::GraphicsContext& graphics)
{
	PROFILE(L"stencil_gizmo");

	if (draw_aabb)
	{
		graphics.set_pipeline<PSOS::Editor::DrawBox>();
		graphics.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::LIST);
		graphics.set_index_buffer(index_buffer.get_index_buffer_view());
		{
			Slots::Editor::DrawStencil draw;
			draw.GetVertices() = vertex_buffer;
			graphics.set(draw);
		}
		for (auto& sel : selected)
		{
			auto& m = sel.first->rendering[sel.second];
			graphics.set(m.compiled_mesh_info);
			graphics.set(m.mesh_instance_info);
			graphics.draw_indexed(36, 0, 0);
		}
	}

	// Handle ids: arrows 1..3, rings 4..6 (mouse_on_axis = id - 1).
	if (RenderSystem::get().device().is_mesh_shader_supported())
	{
		graphics.set_index_buffer(HAL::Views::IndexBuffer());
		{
			Slots::Frame::FrameInfo frameInfo;
			frameInfo.GetCamera() = axis_cam.camera_cb.current;
			frameInfo.GetBrdf()           = EngineAssets::brdf.get_asset()->get_texture()->texture_3d().texture_3d;
			frameInfo.GetBestFitNormals() = EngineAssets::best_fit_normals.get_asset()->get_texture()->texture_2d().texture_2d;
			graphics.set(frameInfo);
		}
		graphics.set_pipeline<PSOS::Editor::DrawAxis>();
		graphics.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::LIST);

		int i = 0;
		for (auto& m : axis->rendering)
		{
			float lighted = (mouse_on_axis == i) * 0.7f;
			{
				Slots::Editor::Color color;
				const float k = overlay_intensity;
				color.GetColor() = { (i == 0 ? 1.0f : lighted) * k, (i == 1 ? 1.0f : lighted) * k, (i == 2 ? 1.0f : lighted) * k, 1 };
				graphics.set(color);
			}
			{
				Slots::Editor::Instance instance;
				instance.GetInstanceId() = i + 1;
				graphics.set(instance);
			}
			graphics.set(m.compiled_mesh_info);
			graphics.set(m.mesh_instance_info);
			graphics.dispatch_mesh(m.dispatch_mesh_arguments);
			i++;
		}
	}

	// camera-facing half only; the back half is discarded in the PS
	if (rings_sized)
	{
		graphics.set_pipeline<PSOS::Editor::DrawRing>();
		graphics.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::LIST);
		graphics.set_index_buffer(ring_index_buffer.get_index_buffer_view());
		{
			Slots::Editor::DrawStencil draw;
			draw.GetVertices() = ring_vertex_buffer;
			graphics.set(draw);
		}
		for (int a = 0; a < 3; a++)
		{
			float lighted = (mouse_on_axis == 3 + a) * 0.7f;
			{
				Slots::Editor::Color color;
				const float k = overlay_intensity;
				color.GetColor() = { (a == 0 ? 1.0f : lighted) * k, (a == 1 ? 1.0f : lighted) * k, (a == 2 ? 1.0f : lighted) * k, 1 };
				graphics.set(color);
			}
			{
				Slots::Editor::Instance instance;
				instance.GetInstanceId() = 4 + a;
				graphics.set(instance);
			}
			graphics.draw_indexed(ring_ranges[a].count, ring_ranges[a].offset, 0);
		}
	}
}

uint stencil_renderer::object_id_of(const std::pair<MeshAssetInstance::ptr, int>& obj)
{
	return obj.first->rendering[obj.second].mesh_info.GetObject_id();
}

// Ids are contiguous per instance (see MeshAssetInstance::update_nodes), so
// only each instance's first id is checked.
std::pair<MeshAssetInstance::ptr, int> stencil_renderer::find_object(uint object_id)
{
	if (object_id == 0 || !scene)
		return {};

	for (auto* m : scene->mesh_objects)
	{
		if (m->rendering.empty())
			continue;
		uint first = m->rendering[0].mesh_info.GetObject_id();
		if (first && object_id >= first && object_id - first < m->rendering.size())
			return { m->get_ptr<MeshAssetInstance>(), int(object_id - first) };
	}
	return {};
}

// Per-frame CPU work: pending-task drain, gizmo ring sizing, and the camera
// setups the render function reads. None of it is an enable decision, and all of it needs
// `this`, so it cannot live in a generated setup -- it runs once per frame
// from triangle_drawer::generate() instead, before graph.setup().
void stencil_renderer::update_frame(FrameGraph::Graph& graph)
{
	process_tasks();
	debug_scene->update_transforms();

	{
		std::string text;
		if (!selected.empty() && selected.front().first)
		{
			auto& instance = *selected.front().first;
			const size_t part = static_cast<size_t>(selected.front().second);
			if (part < instance.rendering.size())
			{
				const bool has_quanta = instance.rendering[part].quanta_dispatch_mesh_arguments.thread_group_count_x > 0;
				if (!has_quanta)
					text = "Regular mesh (meshlets, no Quanta data)";
				else if (Quanta::draw_enabled())
					text = "Quanta mesh";
				else
					text = "Quanta data present, Quanta draw is off: drawn as regular meshlets";
			}
		}
		if (text != geometry_indicator_text)
		{
			geometry_indicator_text = text;
			geometry_indicator->text = text;
		}
	}

	// Size the rotation rings from the arrows' actual (post-import-scale) bounds,
	// once they are available. The arrows are drawn through the mesh node transform,
	// so a hardcoded radius in raw model units would not match their rendered size.
	if (!rings_sized && axis && !axis->rendering.empty())
	{
		float ext = 0.0f;
		auto  fabs2 = [](float v) { return v < 0 ? -v : v; };
		for (auto& r : axis->rendering)
		{
			auto mn = r.primitive->get_min();
			auto mx = r.primitive->get_max();
			ext = std::max(ext, std::max(std::max(fabs2(mx.x), fabs2(mx.y)), fabs2(mx.z)));
			ext = std::max(ext, std::max(std::max(fabs2(mn.x), fabs2(mn.y)), fabs2(mn.z)));
		}
		if (ext > 0.0f)
		{
			build_rings(ext * 0.9f, ext * 0.12f);
			rings_sized = true;
		}
	}

	auto& caminfo = graph.get_context<CameraInfo>();
	cam = *caminfo.cam;
	cam.set_projection_params(0.01f, 1.f, 0.1f, 10000.f);
	cam.target = cam.position + direction;
	cam.update();

	axis_cam = *caminfo.cam;
	vec3 dir = caminfo.cam->target - caminfo.cam->position;
	dir.normalize();
	axis_cam.position -= center_pos;
	axis_cam.position.normalize();
	// Distance scales with viewport height so the gizmo keeps a constant on-screen
	// pixel size. Clamp to the known-good base distance so it can't cross the near
	// plane (or swallow the camera) at small viewport sizes.
	// Output height, not render height: the gizmo is drawn at output scale,
	// not the (smaller) render resolution.
	const auto& vp = graph.get_context<ViewportInfo>();
	float frame_h = float(vp.upscale_size.y > 0 ? vp.upscale_size.y : vp.frame_size.y);
	float dist    = 200.0f * frame_h / gizmo_ref_height;
	if (dist < 200.0f) dist = 200.0f;
	axis_cam.position *= dist;
	axis_cam.target = axis_cam.position + dir;
	// near/far track the distance so the gizmo is always bracketed regardless of
	// how far the camera sits (at dist == 200 this is exactly near=1 / far=1000).
	axis_cam.set_projection_params(dist * 0.005f, dist * 5.0f);
	axis_cam.update();

	mask_cam = *caminfo.cam;
	main_jitter = float2(caminfo.cam->camera_cb.current.jitter.x, caminfo.cam->camera_cb.current.jitter.y);
	mask_cam.update();
}
