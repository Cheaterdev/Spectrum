module Graphics:PSSM;


import :PSSM;
import :BRDF;
import :EngineAssets;
import :FrameGraphContext;
import :QuantaSplat;

import HAL;


import :MeshRenderer;
using namespace FrameGraph;
float jit = 0;
import HAL;
using namespace HAL;

// PSSM_Depths / global_depth are [Size = 1024] in pssm.prism: a texel is 1/1024 of the cascade's height, which is
// what the shadows' Quanta cut measures its error in.
constexpr float shadow_map_size = 1024.0f;
// exp(renders_size) buckets the view depth range geometrically across the
// cascades; znear/zfar per cascade are cam->z_near + exp(i) * this.
float PSSM::cascade_scaler(const Camera* cam) const
{
	return cam->z_far / (exp((float)renders_size));
}

float3 PSSM::get_position()
{
	pos_mutex.lock();
	auto p = position;
	pos_mutex.unlock();
	return p;
}

void PSSM::set_position(float3 p)
{
	pos_mutex.lock();
	position = p;
	pos_mutex.unlock();
}

PSSM::PSSM()
{
	position = float3(200, 400, 200);

	// ---- Global shadow map ---------------------------------------------------

	// setup() is fully generated (pssm.prism's own [RunAlways]).

	global_render = [this](Passes::Shadows::PSSM::PSSM_Global::Context& data, FrameGraph::FrameContext& context)
	{
		auto& command_list = context.get_list();
		auto& graphics     = command_list->get_graphics();
		auto& compute      = command_list->get_compute();

		auto& sceneinfo = context.graph->get_context<SceneInfo>();
		auto& caminfo   = context.graph->get_context<CameraInfo>();

		auto scene      = sceneinfo.scene;
		auto cam        = caminfo.cam;
		auto min        = scene->get_min();
		auto max        = scene->get_max();
		auto points_all = cam->get_points(min, max);

		Camera light_cam;
		light_cam.set_projection_params(0, 1, 0, 1, 1, 1000);
		light_cam.position = get_position();
		light_cam.up = (float3(0.01, 1, 0.023)).normalize();
		light_cam.update();

		auto bounds_all = points_all.get_bounds_in(light_cam.get_view());

		MeshRenderContext::ptr mesh_ctx(new MeshRenderContext());
		mesh_ctx->priority    = task_priority::High;
		mesh_ctx->list        = command_list;
		mesh_ctx->cam         = &light_cam;
		mesh_ctx->render_type = RenderType::Depth;

		auto renderer = sceneinfo.renderer;

		box bounds = points_all.get_bounds_in(light_cam.get_view());
		light_cam.set_projection_params(
			bounds.left - 1, bounds.right + 1,
			bounds.top  - 1, bounds.bottom + 1,
			std::min(bounds_all.znear - 10, bounds.znear), bounds.zfar);
		light_cam.update();

		 command_list->get_copy().update(*data.global_camera,0, std::span{&light_cam.camera_cb.current, 1});
		
		{
			RT::Frame::DepthOnly rt;
			rt.GetDepth() = data.global_depth->depth_stencil;
			command_list->get_graphics().set_rtv(rt, RTOptions::Default | RTOptions::ClearDepth);
		}

		mesh_ctx->lod_threshold = Quanta::shadow_lod_pixels() / shadow_map_size;

		{
			Slots::Frame::FrameInfo frame_info;
			frame_info.GetBrdf()   = EngineAssets::brdf.get_asset()->get_texture()->texture_3d().texture_3d;
			frame_info.GetBestFitNormals() = EngineAssets::best_fit_normals.get_asset()->get_texture()->texture_2d().texture_2d;
			frame_info.GetCamera() = light_cam.camera_cb.current;
			frame_info.GetLodThreshold() = mesh_ctx->lod_threshold;
			graphics.set(frame_info);
			compute.set(frame_info);
		}

		renderer->render(mesh_ctx, scene->get_ptr<Scene>());
	};

	// ---- Cascade shadow maps -------------------------------------------------

	for (int i = 0; i < renders_size; i++)
	{
		// setup() is fully generated (pssm.prism's own [RunAlways]): PSSM_Depths/
		// PSSM_Cameras are auto-created/needed from their own [Always]+[Size]+
		// [Format]+[Optional], keyed off data.pass_index.

		cascade_render[i] = [this, i](Passes::Shadows::PSSM::PSSM_Cascade::Context& data, FrameGraph::FrameContext& context)
		{
			auto& command_list = context.get_list();
			auto& graphics     = command_list->get_graphics();
			auto& compute      = command_list->get_compute();

			auto& sceneinfo = context.graph->get_context<SceneInfo>();
			auto& caminfo   = context.graph->get_context<CameraInfo>();
			auto  cam       = caminfo.cam;

			graphics.set_signature(Layouts::DefaultLayout);
			compute.set_signature(Layouts::DefaultLayout);

			Camera light_cam;
			light_cam.set_projection_params(0, 1, 0, 1, 1, 1000);
			light_cam.position = get_position();
			light_cam.up = (float3(0.01, 1, 0.023)).normalize();
			light_cam.update();

			auto scene      = sceneinfo.scene;
			auto min        = scene->get_min();
			auto max        = scene->get_max();
			auto points_all = cam->get_points(min, max);
			auto bounds_all = points_all.get_bounds_in(light_cam.get_view());

			const float scaler = cascade_scaler(cam);
			float znear = (i == 0) ? cam->z_near : cam->z_near + exp((float)i)       * scaler;
			float zfar  =            cam->z_near + exp((float)(i + 1)) * scaler;

			if (i == 0)	// small hack to enable aliasing of entire resource
			{
				command_list->add_resource_usage((*data.PSSM_Depths).resource, ResourceStates::DEPTH_STENCIL);
			}
				
			MeshRenderContext::ptr mesh_ctx(new MeshRenderContext());
			mesh_ctx->priority = task_priority::High;
			mesh_ctx->list     = command_list;
			mesh_ctx->cam      = &light_cam;

			auto depth_tex = data.PSSM_Depths->create_2d_slice(i, *command_list);
			auto renderer  = sceneinfo.renderer;

			auto points = cam->get_points(znear, zfar);
			box  bounds = points.get_bounds_in(light_cam.get_view());
			light_cam.set_projection_params(
				bounds.left - 1, bounds.right + 1,
				bounds.top  - 1, bounds.bottom + 1,
				std::min(bounds_all.znear - 10, bounds.znear), bounds.zfar);
			light_cam.update();


			 command_list->get_copy().update(*data.PSSM_Cameras, i, std::span{&light_cam.camera_cb.current, 1});



			//data.PSSM_Cameras->write(i * sizeof(camera::shader_params),
			//	reinterpret_cast<Table::Frame::Camera*>(&light_cam.camera_cb.current), 1);

			{
				RT::Frame::DepthOnly rt;
				rt.GetDepth() = depth_tex.depth_stencil;
				command_list->get_graphics().set_rtv(rt, RTOptions::Default | RTOptions::ClearDepth);
			}

			mesh_ctx->lod_threshold = Quanta::shadow_lod_pixels() / shadow_map_size;

			{
				Slots::Frame::FrameInfo frame_info;
				frame_info.GetBrdf()   = EngineAssets::brdf.get_asset()->get_texture()->texture_3d().texture_3d;
				frame_info.GetBestFitNormals() = EngineAssets::best_fit_normals.get_asset()->get_texture()->texture_2d().texture_2d;
				frame_info.GetCamera() = light_cam.camera_cb.current;
				frame_info.GetLodThreshold() = mesh_ctx->lod_threshold;
				graphics.set(frame_info);
				compute.set(frame_info);
			}

			mesh_ctx->render_type = RenderType::Depth;
			renderer->render(mesh_ctx, scene->get_ptr<Scene>());
		};
	}

	// ---- Generate light mask -------------------------------------------------

	// setup() is fully generated (pssm.prism's own [RunAlways]).

	mask_render = [this](Passes::Shadows::PSSM::PSSM_GenerateMask::Context& data, FrameGraph::FrameContext& context)
	{
		GBuffer gbuffer = GBufferViewDesc::actualize(data);

		auto& list     = *context.get_list();
		auto& graphics = list.get_graphics();
		auto& compute  = list.get_compute();

		context.graph->set_slot(SlotID::FrameInfo, graphics);
		context.graph->set_slot(SlotID::FrameInfo, compute);

		{
			Slots::Shadows::PSSM::PSSMLighting lighting;
			gbuffer.set_table(lighting.GetGbuffer());
			graphics.set(lighting);
		}

		graphics.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);
		graphics.set_viewport(data.LightMask->get_viewport());
		graphics.set_scissor(data.LightMask->get_scissor());

		{
			RT::Frame::SingleColor rt;
			rt.GetColor() = data.LightMask->render_target;
			graphics.set_rtv(rt);
		}

		graphics.set_pipeline<PSOS::Shadows::PSSM::PSSMMask>();

		{
			Slots::Shadows::PSSM::PSSMData pssmdata;
			pssmdata.GetLight_buffer()  = data.PSSM_Depths->texture_2d_array;
			pssmdata.GetLight_cameras() = data.PSSM_Cameras->structured_buffer;
			graphics.set(pssmdata);
		}

		for (int i = renders_size - 1; i >= 0; i--)
		{
			{
				Slots::Shadows::PSSM::PSSMConstants constants;
				constants.GetLevel() = i;
				constants.GetTime()  = 0;
				graphics.set(constants);
			}
			graphics.draw(4);
		}
	};

	// ---- Combine lighting ----------------------------------------------------

	// setup() is fully generated (pssm.prism's own [RunAlways]).

	combine_render = [this](Passes::Shadows::PSSM::PSSM_Combine::Context& data, FrameGraph::FrameContext& context)
	{
		GBuffer gbuffer = GBufferViewDesc::actualize(data);

		auto& list    = *context.get_list();
		auto& compute = list.get_compute();

		context.graph->set_slot(SlotID::FrameInfo, compute);

		{
			Slots::Shadows::PSSM::PSSMLighting lighting;
			gbuffer.set_table(lighting.GetGbuffer());
			if (data.ShadowMask)
				lighting.GetLight_mask() = data.ShadowMask->texture_2d;
			else
				lighting.GetLight_mask() = data.LightMask->texture_2d;
			lighting.GetResult() = data.ResultTexture->rw_texture_2d;
			compute.set(lighting);
		}

		compute.set_pipeline<PSOS::Shadows::PSSM::PSSMApplyCompute>();
		compute.dispatch(context.graph->get_context<ViewportInfo>().frame_size, ivec2{ 16, 16 });
	};
}
