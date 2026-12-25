module Graphics:MeshRenderer;
import RenderSystem;


import :EngineAssets;
import :Materials.UniversalMaterial;
import :MipMapGenerator;
import :QuantaSplat;
import :QuantaResidency;
import :TextureStreaming;

import HAL;

using namespace HAL;

void MeshRenderer::render(MeshRenderContext::ptr mesh_render_context, Scene::ptr scene)
{
	if (!draw_meshes) return;

	auto& graphics = mesh_render_context->list->get_graphics();
	auto& compute = mesh_render_context->list->get_compute();
	auto& copy = mesh_render_context->list->get_copy();
	auto& list = *mesh_render_context->list;
	GBuffer* gbuffer = mesh_render_context->gbuffer;
	PROFILE_GPU(L"mesh_renderer");

	instances_count = 0;
		
	mesh_render_context->begin();

	Slots::Frame::SceneData::Compiled& compiled_scene = scene->compiled_scene;

	uint meshes_count = (uint)scene->command_ids[(int)mesh_render_context->render_mesh].size();
	graphics.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::LIST);


	std::map<size_t, Materials::Pipeline::ptr> pipelines_local;
	std::map<size_t, Materials::Pipeline::ptr>* pipelines_ptr = &pipelines_local;

	pipelines_ptr = &scene->pipelines;

	std::map<size_t, Materials::Pipeline::ptr>& pipelines = *pipelines_ptr;

	if (meshes_count == 0) return;
	// The GPU-driven draws below are mesh/amplification dispatches. Without mesh shaders the GBuffer pass
	// draws its meshes directly through a vertex stage; the other passes (depth, voxelization) have no
	// such path and their targets keep their clear, same as an empty scene.
	if (!RenderSystem::get().get_device().is_mesh_shader_supported())
	{
		if (gbuffer && mesh_render_context->render_type == RenderType::Pixel)
			render_vertex_front_end(mesh_render_context, scene);
		return;
	}

	commands_boxes->reserve(list, meshes_count);
	visible_boxes->reserve(list, meshes_count);
	meshes_ids->reserve(list, meshes_count);
	meshes_invisible_ids->reserve(list, meshes_count);
	for (int i = 0; i < 8; i++)
		commands_buffer[i]->reserve(list, meshes_count);

	graphics.set(compiled_scene);
	compute.set(compiled_scene);

	// Only the GBuffer draw is "what the main view rendered"; the same renderer
	// also runs voxelization and depth-only passes.
	bool capturing = capture && capture->capturing && gbuffer && mesh_render_context->render_type == RenderType::Pixel;
	if (capturing)
	{
		PROFILE_GPU(L"cull_capture_prepare");
		capture->prepare(list);
	}
	auto capture_stage = [&](CullCapture::Stage stage) { return capturing ? std::optional(stage) : std::nullopt; };
	// Same GBuffer-only scope as the capture: the hierarchy is walked for the
	// main view's own camera, and the gather must hand out the matching args.
	// A depth pass opts in with a threshold of its own, and only for Quanta's cut (the legacy hierarchy keeps drawing
	// full detail in the shadows).
	bool lod = (cluster_lod && gbuffer && mesh_render_context->render_type == RenderType::Pixel)
		|| (mesh_render_context->render_type == RenderType::Depth && mesh_render_context->lod_threshold > 0 && Quanta::draw_enabled());

	if (!gbuffer || !use_gpu_occlusion)
	{
		// No first stage to cull for it: the scene BVH narrows the scan to what the camera can see (voxelization is
		// not culled by the camera at all).
		bvh_used = use_scene_bvh && mesh_render_context->render_type != RenderType::Voxel && bvh_cull(mesh_render_context, scene);
		if (bvh_used)
			render_meshes(mesh_render_context, scene, pipelines, bvh_culler.gather, true, &bvh_culler.args, 0, false, capture_stage(CullCapture::First), lod);
		else
			// Scene mesh count is CPU-known — direct dispatch, no indirect args.
			render_meshes(mesh_render_context, scene, pipelines, scene->compiled_gather[(int)mesh_render_context->render_mesh], (mesh_render_context->render_type != RenderType::Voxel), nullptr, meshes_count, false, capture_stage(CullCapture::First), lod);
		return;
	}

	{

		PROFILE_GPU(L"first stage");
		// No Hi-Z read declared here, unlike stage 2 below.
		//
		// GBuffer_HiZ_UAV is created WITHOUT ResourceFlags::Static, so it is a
		// transient: allocated (and aliased) fresh every frame. At stage 1 it
		// has not been built yet this frame -- build_hiz_pyramid runs a few
		// lines below -- so declaring an SRV read of it here was reading
		// whatever the transient heap last held, every frame, not just the
		// first. Stage 2's identical-looking hint IS valid, because stage 1
		// genuinely builds the pyramid it reads.
		//
		// That also means stage 1's per-meshlet occlusion test has no
		// previous-frame pyramid to test against: the persistent copy is
		// GBuffer_HiZ (Static), which write_to_depth fills, while MainHiZ is
		// wired to this transient (main.cpp). Worth resolving separately.

		// Stage 1 walks the full scene list (CPU-known count, direct dispatch), or what the scene BVH leaves
		// inside the frustum (sized on the GPU).
		bvh_used = use_scene_bvh && bvh_cull(mesh_render_context, scene);
		if (bvh_used)
			generate_boxes(mesh_render_context, bvh_culler.gather, &bvh_culler.args, 0);
		else
			generate_boxes(mesh_render_context, scene->compiled_gather[(int)mesh_render_context->render_mesh], nullptr, meshes_count);

		draw_boxes(mesh_render_context, scene);
		gather_rendered_boxes(mesh_render_context, scene, true);

		render_meshes(mesh_render_context, scene, pipelines, gather_visible, false, &render_args, 0, false, capture_stage(CullCapture::First), lod);
		MipMapGenerator::get().downsample_depth(compute, gbuffer->depth, gbuffer->half_buffer.hiz_depth_uav);
		// Coarser mips on top of mip 0, for the AS's per-meshlet test below.
		// Skipped with the toggle off so disabling it is a clean baseline.
		if (use_meshlet_hiz_occlusion)
			MipMapGenerator::get().build_hiz_pyramid(compute, gbuffer->half_buffer.hiz_depth_uav);
		MipMapGenerator::get().write_to_depth(graphics, gbuffer->half_buffer.hiz_depth_uav, gbuffer->half_buffer.hiz_depth);
	}


	{
		PROFILE_GPU(L"second stage");
		// Same as stage 1: stage 1 left the pyramid in UNORDERED_ACCESS.
	//	if (use_meshlet_hiz_occlusion)
	//		list.add_resource_usage(gbuffer->half_buffer.hiZ_depth_uav.resource, HAL::ResourceStates::SHADER_RESOURCE);
		// Stage 2 retests the invisible list: sized by retest_args, written by
		// stage 1's GatherMeshes.
		generate_boxes(mesh_render_context, gather_invisible, &retest_args, 0);

		draw_boxes(mesh_render_context, scene);
		gather_rendered_boxes(mesh_render_context, scene, false);

		render_meshes(mesh_render_context, scene, pipelines, gather_visible, false, &render_args, 0, use_meshlet_hiz_occlusion, capture_stage(CullCapture::Retest), lod);

		MipMapGenerator::get().downsample_depth(compute, gbuffer->depth, gbuffer->half_buffer.hiz_depth_uav);
		// Coarser mips on top of mip 0, for the AS's per-meshlet test below.
		// Skipped with the toggle off so disabling it is a clean baseline.
		if (use_meshlet_hiz_occlusion)
			MipMapGenerator::get().build_hiz_pyramid(compute, gbuffer->half_buffer.hiz_depth_uav);
		MipMapGenerator::get().write_to_depth(graphics, gbuffer->half_buffer.hiz_depth_uav, gbuffer->half_buffer.hiz_depth);

	}


}

void  MeshRenderer::gather_rendered_boxes(MeshRenderContext::ptr mesh_render_context, Scene::ptr scene, bool invisible_too)
{
	PROFILE_GPU(L"gather_rendered_boxes");

	auto& graphics = mesh_render_context->list->get_graphics();
	auto& compute = mesh_render_context->list->get_compute();

	if (invisible_too)
	{
		// Counter only: stage 2 reads the list strictly counter-bounded (the
		// GatherPipelineGlobal binding is gather_boxes_commands / list counters),
		// so entries past the counter are never touched — the old full-buffer
		// 999 clear of the DATA was defensive armor for the wrong-count bug.
		compute.clear_counter(meshes_invisible_ids->buffer);

		// Zero the stage-2 retest args this dispatch is about to bump (CLEAR
		// sync -> real barrier before the COMPUTE producer).
		compute.clear(retest_args);
	}

	{

		compute.set_pipeline<PSOS::Meshes::GatherMeshes>(PSOS::Meshes::GatherMeshes::Invisible.use(invisible_too));
		// Bound check must be the commands_boxes counter (what the indirect
		// dispatch was sized from) — binding the scene's total mesh count lets
		// the tail threads of the last group read stale BoxInfo entries past
		// the counter and append garbage mesh ids.
		compute.set(gather_boxes_commands);
		compute.set(gather_neshes_boxes_compiled);

		graphics.exec_indirect(gather_meshes_args, 1);
	}

}


bool  MeshRenderer::bvh_cull(MeshRenderContext::ptr mesh_render_context, Scene::ptr scene)
{
	if (!mesh_render_context->cam)
		return false;

	return bvh_culler.cull(*mesh_render_context->list, *scene, mesh_render_context->render_mesh, mesh_render_context->cam->camera_cb.current.frustum);
}

void  MeshRenderer::generate_boxes(MeshRenderContext::ptr mesh_render_context, Slots::Meshes::GatherPipelineGlobal::Compiled& gather_data, HAL::StructuredBufferView<DispatchArguments>* dispatch_args, uint direct_count)
{
	PROFILE_GPU(L"generate_boxes");

	auto& graphics = mesh_render_context->list->get_graphics();
	auto& compute = mesh_render_context->list->get_compute();


	{
		compute.clear_counter(commands_boxes->buffer);
		compute.clear_counter(meshes_ids->buffer);

		// Zero the args this stage's producers bump (box draw / gather /
		// render). clear_uav carries CLEAR sync, so the tracker emits a real
		// barrier before the COMPUTE producers — a reset dispatch would be
		// same-state UAV->UAV and race. Producers restore the constant
		// components (y/z=1, IndexCount=36). Replaces InitDispatch + the
		// counter->InstanceCount copy.
		compute.clear(draw_boxes_first);
		compute.clear(gather_meshes_args);
		compute.clear(render_args);


		compute.set_pipeline<PSOS::Meshes::GatherBoxes>();
		compute.set(gather_boxes_compiled);
		compute.set(gather_data);

		{
			PROFILE_GPU(L"dispatch");
			if (dispatch_args)
				graphics.exec_indirect(*dispatch_args, 1);
			else
				compute.dispatch((int)math::divide_by_multiple(direct_count, 64), 1, 1);
		}



	}


}

void  MeshRenderer::draw_boxes(MeshRenderContext::ptr mesh_render_context, Scene::ptr scene)
{
	PROFILE_GPU(L"draw_boxes");

	auto& graphics = mesh_render_context->list->get_graphics();
	GBuffer* gbuffer = mesh_render_context->gbuffer;

	graphics.set_rtv(gbuffer->half_buffer.compiled);

	graphics.set_pipeline<PSOS::Meshes::RenderBoxes>();
	graphics.set_index_buffer(index_buffer.get_index_buffer_view());
	graphics.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::LIST);

	// visible_boxes sentinel (999) is initialized per candidate by CS_boxes —
	// no full-buffer clear here. InstanceCount was bumped there too.

	graphics.set(draw_boxes_compiled);

	graphics.exec_indirect(draw_boxes_first, 1);


	graphics.set_rtv(gbuffer->compiled);
}
// QuantaFeedback is one slot for both reports: the Quanta draw's pages, and the textures the main view's pixel shaders
// sample. A draw that has only one of them gets the other's field pointed at a buffer it never touches.
static void set_draw_feedback(HAL::GraphicsContext& graphics, bool quanta_draw, bool stream_feedback)
{
	Slots::Meshes::QuantaFeedback feedback;
	if (quanta_draw)
	{
		feedback.GetPages() = Quanta::Residency::get().feedback();
		feedback.GetEpoch() = Quanta::Residency::get().epoch();
	}
	else
	{
		feedback.GetPages() = TextureStreaming::Manager::get().feedback().rw_structured_buffer;
	}

	feedback.GetTextures() = stream_feedback ? TextureStreaming::Manager::get().feedback().rw_structured_buffer : feedback.GetPages();
	feedback.GetStream_debug() = stream_feedback ? static_cast<uint32_t>(TextureStreaming::Manager::get_debug_view()) : 0u;
	feedback.GetTexture_epoch() = stream_feedback ? TextureStreaming::Manager::get().epoch() : 0u;
	graphics.set(feedback);
}

void  MeshRenderer::render_meshes(MeshRenderContext::ptr mesh_render_context, Scene::ptr scene, std::map<size_t, Materials::Pipeline::ptr>& pipelines, Slots::Meshes::GatherPipelineGlobal::Compiled& gather_data, bool need_culling, HAL::StructuredBufferView<DispatchArguments>* dispatch_args, uint direct_count, bool hiz_occlusion, std::optional<CullCapture::Stage> capture_stage, bool walk_lod)
{
	PROFILE_GPU(L"render_meshes");

	auto& graphics = mesh_render_context->list->get_graphics();
	auto& compute = mesh_render_context->list->get_compute();

	uint meshes_count = (uint)scene->command_ids[(int)mesh_render_context->render_mesh].size();

	// Must agree with Materials::PipelinePasses::set: the draws and the gather both need the Quanta permutation.
	const bool quanta_draw = walk_lod && Quanta::draw_enabled();

	Slots::Meshes::GatherPipeline gather;

	// Translucent pipelines are left out of every raster pass (GBuffer, depth,
	// voxelization): the gather drops draws whose pipeline id isn't listed,
	// and TranslucentRTX draws them instead.
	std::vector<Materials::Pipeline*> batch_pipelines;
	for (auto& [id, pip] : pipelines)
		if (pip->get_transparency_mode() != Meshes::TransparencyMode::Translucent)
			batch_pipelines.push_back(pip.get());

	graphics.set_index_buffer(HAL::Views::IndexBuffer());// universal_index_manager::get().buffer->get_index_buffer_view(true));
	for (size_t batch_start = 0; batch_start < batch_pipelines.size(); batch_start += 8)
	{
		int total = (int)std::min<size_t>(8, batch_pipelines.size() - batch_start);
		{
			PROFILE_GPU(L"first 8");
			for (int i = 0; i < total; i++)
			{
				reinterpret_cast<uint*>(gather.GetPip_ids())[i] = batch_pipelines[batch_start + i]->get_id();
				gather.GetCommands()[i] = commands_buffer[i]->buffer;
			}
		}
		
				   {
			PROFILE_GPU(L"last 8");
		for (int i = total; i < 8; i++)
		{
			reinterpret_cast<uint*>(gather.GetPip_ids())[i] = std::numeric_limits<uint>::max();
			gather.GetCommands()[i] = commands_buffer[i]->buffer;
		}

		}


		{
			PROFILE_GPU(L"clear");
			for (int i = 0; i < total; i++)
				compute.clear_counter(commands_buffer[i]->buffer);
		}



		{
			PROFILE_GPU(L"GatherMats");

			compute.set_pipeline<PSOS::Meshes::GatherPipeline>(
				PSOS::Meshes::GatherPipeline::CheckFrustum.use(need_culling) |
				PSOS::Meshes::GatherPipeline::CaptureVisibility.use(capture_stage.has_value()) |
				PSOS::Meshes::GatherPipeline::ClusterLod.use(walk_lod) |
				PSOS::Meshes::GatherPipeline::Quanta.use(quanta_draw));
			compute.set(gather_data);
			compute.set(gather);
			if (capture_stage)
			{
				Slots::Meshes::CullCaptureWrite write;
				write.GetStamps() = capture->stamps->buffer;
				write.GetStamp()  = capture->stamp(*capture_stage);
				compute.set(write);
			}

			{
				PROFILE_GPU(L"dispatch");

				if (dispatch_args)
					compute.exec_indirect(*dispatch_args, 1);
				else
					compute.dispatch((int)math::divide_by_multiple(direct_count, 64), 1, 1);
			}

		}

		//if(0)
		{
			PROFILE_GPU(L"YO");
			int current = 0;

{
					PROFILE_GPU(L"compile");

					if (mesh_render_context->render_type == RenderType::Voxel)
						graphics.set(mesh_render_context->voxelization_compiled);

					if (capture_stage)
					{
						Slots::Meshes::MeshletCaptureWrite write;
						write.GetMasks() = UniversalMeshletMaskManager::get().buffer;
						write.GetFrame()  = capture->frame;
						graphics.set(write);
					}

					const bool stream_feedback = mesh_render_context->render_type == RenderType::Pixel && TextureStreaming::Manager::supported();
					if (quanta_draw || stream_feedback)
						set_draw_feedback(graphics, quanta_draw, stream_feedback);
				}

			for (int i = 0; i < total; i++, current++)
			{
				bool bound = true;
				{
					PROFILE_GPU(L"flush");

					auto* pipeline = batch_pipelines[batch_start + i];
					// A material's PSO variants are created on first use: until the one this draw needs is built, its
					// meshes are left out of this pass (the gathered commands are dropped).
					if (auto* passes = dynamic_cast<Materials::PipelinePasses*>(pipeline))
						bound = passes->bind(mesh_render_context->render_type, mesh_render_context->render_mesh, graphics, hiz_occlusion, capture_stage.has_value(), walk_lod);
					else
						pipeline->set(mesh_render_context->render_type, mesh_render_context->render_mesh, graphics, hiz_occlusion, capture_stage.has_value(), walk_lod);
				}

				if (!bound)
					continue;

				{
					PROFILE_GPU(L"execute_indirect");

					exec_draw_mesh_indirect(graphics, commands_buffer[current]->buffer, meshes_count);

				}
			}
		}
	}
}
void MeshRenderer::iterate(MeshType mesh_type, std::function<void(SceneObject::ptr&)> f)
{

}


MeshRenderer::MeshRenderer() :VariableContext(L"mesh_renderer")
{
	best_fit_normals = EngineAssets::best_fit_normals.get_asset();

	uint max_meshes = 1024 * 1024;

	commands_boxes = std::make_shared<VirtualGPUBuffer<Table::Meshes::BoxInfo>>(RenderSystem::get().get_device(), max_meshes, CounterType::HelpBuffer, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);
	visible_boxes = std::make_shared<VirtualGPUBuffer<uint>>(RenderSystem::get().get_device(), max_meshes, CounterType::None, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);
	meshes_ids = std::make_shared<VirtualGPUBuffer<uint>>(RenderSystem::get().get_device(), max_meshes, CounterType::HelpBuffer, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);
	meshes_invisible_ids = std::make_shared<VirtualGPUBuffer<uint>>(RenderSystem::get().get_device(), max_meshes, CounterType::HelpBuffer, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);
	for (int i = 0; i < 8; i++)
		commands_buffer[i] = std::make_shared<VirtualGPUBuffer<DrawMeshCommand>>(RenderSystem::get().get_device(), max_meshes, CounterType::HelpBuffer, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);

		auto list = (RenderSystem::get().get_device().get_upload_list());
			
	//meshes_ids->buffer->get_native()->SetName(L"meshes_ids");
	{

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
		vec3 v0(-0.5, -0.5, 0.5);
		vec3 v1(0.5, 0.5, 0.5);
		verts[0] = vec4(-1.0f, 1.0f, -1.0f, 0);
		verts[1] = vec4(1.0f, 1.0f, -1.0f, 0);
		verts[2] = vec4(1.0f, 1.0f, 1.0f, 0);
		verts[3] = vec4(-1.0f, 1.0f, 1.0f, 0);
		verts[4] = vec4(-1.0f, -1.0f, -1.0f, 0);
		verts[5] = vec4(1.0f, -1.0f, -1.0f, 0);
		verts[6] = vec4(1.0f, -1.0f, 1.0f, 0);
		verts[7] = vec4(-1.0f, -1.0f, 1.0f, 0);
		index_buffer = Helpers::make_buffer<unsigned int>(RenderSystem::get().get_device(), data);

		index_buffer.resource->set_name("mesh_renderer::index_buffer");
		vertex_buffer = HAL::StructuredBufferView<vec4>(RenderSystem::get().get_device(), 8);

			vertex_buffer.resource->set_name("mesh_renderer::vertex_buffer");
		list->get_copy().update(vertex_buffer, 0, verts);

		// Written by CS_boxes (InterlockedMax on InstanceCount, IndexCount
		// restored alongside), zeroed per stage via clear_uav — needs UAV.
		draw_boxes_first = HAL::StructuredBufferView<DrawIndexedArguments>(RenderSystem::get().get_device(), 1, CounterType::None, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);

	}


	{
		gather_meshes_args = HAL::StructuredBufferView<DispatchArguments>(RenderSystem::get().get_device(), 1, CounterType::None, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);
		render_args        = HAL::StructuredBufferView<DispatchArguments>(RenderSystem::get().get_device(), 1, CounterType::None, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);
		retest_args        = HAL::StructuredBufferView<DispatchArguments>(RenderSystem::get().get_device(), 1, CounterType::None, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);
	}
	{
		Slots::Meshes::GatherPipelineGlobal gather;
		gather.GetCommands() = meshes_ids->buffer.structured_buffer;

		gather.GetMeshes_count() = meshes_ids->buffer.counter_view;

		gather_visible = gather.compile(RenderSystem::get().get_device().get_static_gpu_data());
		//	gather_visible = meshes_ids->buffer->help_buffer->get_resource_address();
	}

	{
		Slots::Meshes::GatherPipelineGlobal gather;
		gather.GetCommands() = meshes_invisible_ids->buffer.structured_buffer;
		gather.GetMeshes_count() = meshes_invisible_ids->buffer.counter_view;
		gather_invisible = gather.compile(RenderSystem::get().get_device().get_static_gpu_data());
		//	gather_invisible = meshes_invisible_ids->buffer->help_buffer->get_resource_address();
	}

	{
		Slots::Meshes::GatherPipelineGlobal gather;
		gather.GetMeshes_count() = commands_boxes->buffer.counter_view;

		//gather.GetCommands() = // supposed to be null
		gather_boxes_commands = gather.compile(RenderSystem::get().get_device().get_static_gpu_data());
		//gather_boxes_commands = commands_boxes->buffer->help_buffer->get_resource_address();
	}

	{
		Slots::Meshes::GatherMeshesBoxes gather_neshes_boxes;
		gather_neshes_boxes.GetInput_meshes() = commands_boxes->buffer;
		gather_neshes_boxes.GetVisible_boxes() = visible_boxes->buffer;

		gather_neshes_boxes.GetVisibleMeshes() = meshes_ids->buffer;
		gather_neshes_boxes.GetVisibleCount() = meshes_ids->buffer.counter_view;
		gather_neshes_boxes.GetRenderArgs() = render_args;

		gather_neshes_boxes.GetInvisibleMeshes() = meshes_invisible_ids->buffer;
		gather_neshes_boxes.GetInvisibleCount() = meshes_invisible_ids->buffer.counter_view;
		gather_neshes_boxes.GetRetestArgs() = retest_args;

		gather_neshes_boxes_compiled = gather_neshes_boxes.compile(RenderSystem::get().get_device().get_static_gpu_data());
	}

	{
		Slots::Meshes::DrawBoxes draw_boxes;
		draw_boxes.GetInput_meshes() = commands_boxes->buffer;
		draw_boxes.GetVisible_meshes() = visible_boxes->buffer;
		draw_boxes.GetVertices() = vertex_buffer;

		draw_boxes_compiled = draw_boxes.compile(RenderSystem::get().get_device().get_static_gpu_data());
	}
	{
		Slots::Meshes::GatherBoxes gather;
		gather.GetCulledMeshes() = commands_boxes->buffer;
		gather.GetCulledCount() = commands_boxes->buffer.counter_view;
		gather.GetVisible_boxes() = visible_boxes->buffer;
		gather.GetDrawBoxesArgs() = draw_boxes_first;
		gather.GetGatherMeshesArgs() = gather_meshes_args;

		gather.GetVisibleMeshes() = meshes_ids->buffer;
		gather.GetVisibleCount() = meshes_ids->buffer.counter_view;
		gather.GetRenderArgs() = render_args;

		gather_boxes_compiled = gather.compile(RenderSystem::get().get_device().get_static_gpu_data());
	}


			list->execute_and_wait();

}

SceneRenderer::~SceneRenderer()
{
}

void MainRenderer::register_renderer(SceneRenderer::ptr r)
{
    renderers.insert(r);
}

void MainRenderer::render(MeshRenderContext::ptr c, Scene::ptr obj)
{
    for (auto && r : renderers)
        r->render(c, obj);
}

void MainRenderer::iterate(MeshType mesh_type, std::function<void(SceneObject::ptr&)> f)
{
    for (auto && r : renderers)
        r->iterate(mesh_type, f);
}

bool MeshRenderer::add_object(Graphics::Renderable* obj)
{
    return true;
}



void MeshRenderer::render_vertex_front_end(MeshRenderContext::ptr mesh_render_context, Scene::ptr scene)
{
	PROFILE(L"mesh_vertex_front_end");
	PROFILE_GPU(L"mesh_vertex_front_end");

	auto& graphics = mesh_render_context->list->get_graphics();

	graphics.set(scene->compiled_scene);
	graphics.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::LIST);
	if (TextureStreaming::Manager::supported())
		set_draw_feedback(graphics, false, true);

	for (auto* instance : scene->mesh_objects)
		for (auto& part : instance->rendering)
		{
			auto* material = dynamic_cast<Materials::UniversalMaterial*>(part.material);
			if (!material)
				continue;

			auto pipeline = material->get_pipeline();
			if (!pipeline || !pipeline->has_vertex_front_end())
				continue;

			// Translucent materials are drawn by their own pass, not into the GBuffer.
			if (pipeline->get_transparency_mode() == Meshes::TransparencyMode::Translucent)
				continue;

			// Skipped until its vertex-stage GBuffer variant is built (created on first use).
			auto* passes = dynamic_cast<Materials::PipelinePasses*>(pipeline.get());
			if (!passes || !passes->bind_vertex_front_end(graphics))
				continue;

			// A direct draw reads this draw's tables from their slots (IndirectDraw == draw_id_none).
			graphics.set(material->compiled_material_info);
			graphics.set(part.compiled_mesh_info);
			graphics.set(part.mesh_instance_info);
			graphics.set_index_buffer(part.index_buffer_view.get_index_buffer_view());
			graphics.draw_indexed(part.draw_arguments.index_count_per_instance, 0, 0);
		}
}
