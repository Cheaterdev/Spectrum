export module Test.RTX;

#define TEST_MODULE_ID RTX

export import Test.Framework;
export import Test.HAL.TextureUtils;

import Core;
import HAL;
import RenderSystem;
import Graphics;
import FrameGraph;
import Generated.Frame.Common;
import Generated.FrameGraphTests;
import Generated.Meshes.Common;
import Generated.Raytrace.Common;
import Generated.Raytrace.MainRTX;
import Generated.Meshes.Passes;
import Generated.Raytrace.Dev.Passes;
import Generated.RenderSystem.Resources;

SETUP_CATEGORY(Core.RTX, []()
{
	if (!GraphicsSystem::create())
	{
		Test::TestRegistry::Instance().SkipCategory("Core.RTX", "no suitable GPU device found");
		return;
	}
	if (!RenderSystem::get().get_device().is_rtx_supported())
		Test::TestRegistry::Instance().SkipCategory("Core.RTX", "RTX not supported on this device");
});

TEARDOWN_CATEGORY(Core.RTX, []()
{
	GraphicsSystem::reset();
});

// Acceleration structures + inline RayQuery: available without ray tracing
// pipelines (Vulkan, for now), so a category of its own.
SETUP_CATEGORY(Core.RayQuery, []()
{
	if (!GraphicsSystem::create())
	{
		Test::TestRegistry::Instance().SkipCategory("Core.RayQuery", "no suitable GPU device found");
		return;
	}
	if (!RenderSystem::get().get_device().is_ray_query_supported())
		Test::TestRegistry::Instance().SkipCategory("Core.RayQuery", "ray queries not supported on this device");
});

TEARDOWN_CATEGORY(Core.RayQuery, []()
{
	GraphicsSystem::reset();
});

export namespace Test
{
	// Shoots a primary ray per pixel from the camera against the mitsuba-sphere
	// (material_tester) with a gray metallic material, then traces a shadow ray
	// from each hit point toward the sun.  Writes the Lambertian color result
	// directly to the output UAV — no GBuffer, no PSSM, no FSR.
	// indirect: launch through ExecuteIndirect(DISPATCH_RAYS) with a record
	// written here, the way DDGIProbeTrace launches, instead of dispatch_rays.
	std::shared_ptr<HAL::TextureResource> render_material_tester(bool indirect)
	{
		auto& device = RenderSystem::get().get_device();
		constexpr uint W = kReferenceWidth, H = kReferenceHeight;

		// Scene: material_tester sphere with the custom material.
		auto mesh_inst = std::make_shared<MeshAssetInstance>(EngineAssets::material_tester.get_asset());
			auto plane_inst = std::make_shared<MeshAssetInstance>(EngineAssets::plane.get_asset());

		auto scene = std::make_shared<Scene>();
		scene->add_child(mesh_inst);
		scene->add_child(plane_inst);

		// Camera looking at the sphere from the same angle AssetRenderer uses.
		Camera cam;
		cam.position = vec3(30, 10, 30).normalize() * 10.0f;
		cam.target   = vec3(0, 0, 0);
		cam.set_projection_params(math::pi / 4, kReferenceAspect, 0.5f, 200.0f);
		cam.update();

		// FrameGraph setup.
		FrameGraph::Graph graph;
		uint frame_idx = 0;

		{
			auto& vp = graph.get_context<ViewportInfo>();
			vp.frame_size   = {W, H};
			vp.upscale_size = {W, H};
		}
		{
			auto& si = graph.get_context<SceneInfo>();
			si.scene    = scene;
			si.renderer = nullptr;
		}
		graph.get_context<CameraInfo>().cam = &cam;
		graph.get_context<SkyInfo>().sun_dir = float3(-1, 1, 1).normalize();
		graph.get_context<TimeInfo>() = {};  // time = 0

		graph.start_new_frame();
		scene->update_transforms();
		scene->update(*graph.builder.current_frame);

		// FrameInfo slot: camera, sun, BRDF LUT.
		graph.add_slot_generator([](FrameGraph::Graph& g)
		{
			auto& sky = g.get_context<SkyInfo>();
			auto& ti  = g.get_context<TimeInfo>();
			auto& ci  = g.get_context<CameraInfo>();

			Slots::Frame::FrameInfo fi;
			fi.GetSunDir().xyz = sky.sun_dir;
			fi.GetTime()       = {ti.time, ti.total_time, 0, 0};
			fi.GetCamera()     = ci.cam->camera_cb.current;
			fi.GetPrevCamera() = ci.cam->camera_cb.prev;
			fi.GetBrdf()           = EngineAssets::brdf.get_asset()->get_texture()->texture_3d().texture_3d;
			fi.GetBestFitNormals() = EngineAssets::best_fit_normals.get_asset()->get_texture()->texture_2d().texture_2d;
			g.register_slot_setter(fi.compile(*g.builder.current_frame));
		});

		// SceneData slot: vertex/index buffers for hit shaders.
		graph.add_slot_generator([](FrameGraph::Graph& g)
		{
			g.register_slot_setter(g.get_context<SceneInfo>().scene->compiled_scene);
		});

		RTX::get().update();

		// Pass 1: build TLAS + prepare RTX hit-group table.
		graph.add_library_pass<Passes::Meshes::PreScene>(
			PassDefault<Passes::Meshes::PreScene>::setup,
			PassDefault<Passes::Meshes::PreScene>::render,
			PassDefault<Passes::Meshes::PreScene>::flags);

		// Pass 2: primary-ray color pass — no GBuffer, writes to ColorOutput.
		// The generated need_always()/create_always() link `scene` (PreScene)
		// and create ColorOutput at ViewportInfo::frame_size. ColorOutput can't
		// be supplied via pass_texture: create_always() replaces the passed
		// handler, leaving the pass writing through a null UAV. Required keeps
		// the pass alive with no consumer; the output is read back below.
		const ivec2 rtx_size {W, H};
		// Captured during render: ColorOutput is transient, so the graph no
		// longer holds it once the frame is committed.
		std::shared_ptr<HAL::TextureResource> color_output;
		auto dispatch_args = std::make_shared<HAL::StructuredBufferView<DispatchRaysArguments>>(device, 1);
		graph.add_library_pass<Passes::Raytrace::Dev::RTXColorPass>(
			[](auto&, FrameGraph::TaskBuilder&) -> FrameGraph::SetupResult { return true; },
			[&](auto& data, FrameGraph::FrameContext& ctx)
			{
				color_output = std::dynamic_pointer_cast<HAL::TextureResource>(data.ColorOutput.info->resource);

				auto& compute    = ctx.get_list()->get_compute();
				auto& scene_info = ctx.graph->get_context<SceneInfo>();

				// Switch to the RTX root signature for the dispatch.
				compute.set_signature(RTX::get().rtx.root_sig);

				ctx.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);
				ctx.graph->set_slot(Slots::Meshes::SceneData::ID,  compute);

				// Bind the output UAV through the dedicated ColorRTXOutput slot.
				Slots::Raytrace::ColorRTXOutput output;
				output.GetOutput() = data.ColorOutput->rw_texture_2d;
				compute.set(output);

				if (!indirect)
				{
					RTX::get().render<Raytrace::Dev::ColorRTX>(compute,
						scene_info.scene->raytrace_scene, rtx_size);
					return;
				}

				auto& rtx = RTX::get().rtx;
				DispatchRaysArguments args{};
				args.ray_gen_start_address    = rtx.raygen_address<Raytrace::Dev::ColorRTX>().get_ptr();
				args.ray_gen_size_in_bytes     = sizeof(HAL::ShaderIdentifier);
				args.miss_start_address      = rtx.miss_ids.get_resource_address().get_ptr();
				args.miss_stride_in_bytes     = sizeof(HAL::ShaderIdentifier);
				args.miss_size_in_bytes       = args.miss_stride_in_bytes * rtx.miss_ids.get_count();
				args.hit_group_start_address  = rtx.hitgroup_ids->buffer.get_resource_address().get_ptr();
				args.hit_group_stride_in_bytes = sizeof(std::remove_cvref_t<decltype(rtx)>::HitType);
				args.hit_group_size_in_bytes   = args.hit_group_stride_in_bytes * rtx.hitgroup_ids->max_size();
				args.width  = rtx_size.x;
				args.height = rtx_size.y;
				args.depth  = 1;
				ctx.get_list()->get_copy().update<DispatchRaysArguments>(*dispatch_args, 0, std::span(&args, 1));

				Slots::Raytrace::Raytracing raytracing;
				raytracing.GetScene() = scene_info.scene->raytrace_scene->get_handle();
				compute.set(raytracing);
				compute.set_pipeline(rtx.dxr_state_object);
				compute.exec_indirect<DispatchRaysArguments>(*dispatch_args, 1, 0,
					&rtx.raygen_slots<Raytrace::Dev::ColorRTX>());			},
			FrameGraph::PassFlags::Compute | FrameGraph::PassFlags::Required);

		// RTXColorPass [Always]-needs sky_cubemap_filtered to pull in the sky
		// chain, which this graph doesn't have. FrameInfo.Sky is left unset
		// above, so the miss shader never samples it -- it only has to exist.
		auto sky_stub = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R11G11B10_FLOAT, {1, 1}, 6, 1),
			HAL::HeapType::DEFAULT);
		graph.builder.pass_texture(Resources::sky_cubemap_filtered, sky_stub);

		// PreScene's [PreSetup] hook (raytrace_scene->new_frame()); a Pipeline
		// runs it via run_pre_setups(), a hand-built graph has to call it.
		// Without it the TLAS stays empty and every ray misses.
		PassDefault<Passes::Meshes::PreScene>::pre_setup(graph);

		graph.setup();
		graph.compile(frame_idx++);
		graph.render();

		graph.commit_command_lists().wait();

		graph.reset();
		return color_output;
	}

	TEST(Core.RTX, MaterialTester)
	{
		// The first render after start-up sees assets still loading, so which image it gives depends on what ran
		// before in the process; the second one is stable.
		render_material_tester(false);
		auto color_output = render_material_tester(false);
		ASSERT_TRUE(color_output != nullptr);
		// A handful of pixels shift with texture re-bakes (texture-cache rebuild
		// moved one shading sample); 0.1% keeps real regressions visible.
		ASSERT_TEXTURE_EX(color_output.get(), "rtx_material_tester",
			.max_mismatch_fraction = 0.001, .float_encoding = Test::FloatEncoding::Encoded);
	}

	// Same image, launched the way DDGIProbeTrace launches.
	TEST(Core.RTX, MaterialTester_IndirectDispatch)
	{
		render_material_tester(true);   // warm-up, see MaterialTester
		auto color_output = render_material_tester(true);
		ASSERT_TRUE(color_output != nullptr);
		ASSERT_TEXTURE_EX(color_output.get(), "rtx_material_tester",
			.max_mismatch_fraction = 0.001, .float_encoding = Test::FloatEncoding::Encoded);
	}

	void skip_without_ray_hits()
	{
#ifdef SPECTRUM_PLATFORM_ANDROID
		// On Adreno 830 every ray misses: the traversal ends on its first Proceed(). The build inputs, addresses and
		// alignments check out; cause not found (no validation layer on the phone).
		throw Test::TestSkipped("ray queries find no hits on Adreno (unresolved)");
#endif
	}

	// One triangle BLAS and instances of it at different x offsets and depths, traced with an inline RayQuery straight
	// down -Z (fgt_ray_query.hlsl).
	struct RayQueryTriangles
	{
		static constexpr uint size = 128;
		static constexpr float vertices[3][3] = { { -0.3f, -0.4f, 0.0f }, { 0.3f, -0.4f, 0.0f }, { 0.0f, 0.4f, 0.0f } };   // CCW in xy

		// An empty placement is an instance without a BLAS, which no ray hits.
		struct Placement { float x, z; };
		using Placements = std::vector<std::optional<Placement>>;

		HAL::Device& device = RenderSystem::get().get_device();
		HAL::StructuredBufferView<float3> vb{ device, 3 };
		HAL::StructuredBufferView<uint> ib{ device, 3 };
		std::shared_ptr<HAL::RaytracingAccelerationStructure> blas;

		RayQueryTriangles()
		{
			float3 verts[3];
			for (int i = 0; i < 3; ++i) verts[i] = float3(vertices[i][0], vertices[i][1], vertices[i][2]);
			uint indices[3] = { 0, 1, 2 };

			auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
			list->begin(L"RayQuery BLAS");
			list->get_copy().update(vb, 0, std::span<float3>(verts));
			list->get_copy().update(ib, 0, std::span<uint>(indices));

			HAL::GeometryDesc geom = {};
			geom.type                = HAL::GeometryType::TRIANGLES;
			geom.flags               = HAL::GeometryFlags::OPAQUE;
			geom.index_buffer         = ib.get_resource_address();
			geom.index_count          = 3;
			geom.index_format         = HAL::Format::R32_UINT;
			geom.vertex_buffer        = vb.get_resource_address();
			geom.vertex_count         = 3;
			geom.vertex_format        = HAL::Format::R32G32B32_FLOAT;
			geom.vertex_stride_in_bytes = sizeof(float3);
			blas = std::make_shared<HAL::RaytracingAccelerationStructure>(device, std::vector{ geom }, list);
			list->execute_and_wait();
		}

		std::vector<HAL::InstanceDesc> instances(const Placements& placements) const
		{
			std::vector<HAL::InstanceDesc> result(placements.size());
			for (uint i = 0; i < placements.size(); ++i)
			{
				if (!placements[i]) continue;
				auto& inst = result[i];
				for (int r = 0; r < 3; ++r)
					for (int c = 0; c < 4; ++c)
						inst.transform[r][c] = r == c ? 1.0f : 0.0f;
				inst.transform[0][3] = placements[i]->x;
				inst.transform[2][3] = placements[i]->z;
				inst.instance_id = i;
				inst.mask = 0xFF;
				inst.acceleration_structure = blas->get_gpu_address().get_ptr();
			}
			return result;
		}

		// The hit distance per texel, 0 on a miss.
		static std::vector<float> trace(HLSL::RaytracingAccelerationStructure scene)
		{
			auto& device = RenderSystem::get().get_device();
			auto output = std::make_shared<HAL::TextureResource>(device,
				HAL::ResourceDesc::tex2d(HAL::Format::R32_FLOAT, { size, size }, 1, 1, HAL::ResFlags::UnorderedAccess),
				HAL::HeapType::DEFAULT);

			auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
			list->begin(L"RayQuery trace");
			HAL::Texture2DView output_view(output, *list);
			auto& compute = list->get_compute();
			{
				Slots::FrameGraphTests::FGTRayQuery rq;
				rq.GetSize()   = uint2(size, size);
				rq.GetScene()  = scene;
				rq.GetOutput() = output_view.rw_texture_2d;
				compute.set(rq);
			}
			compute.set_pipeline<PSOS::FrameGraphTests::FGTRayQuery>();
			compute.dispatch(ivec2(size, size), ivec2(8, 8));
			list->execute_and_wait();

			auto data = Test::readback_texture(output.get());
			auto& mip = data->array[0]->mips[0];
			std::vector<float> result;
			for (uint y = 0; y < size; ++y)
			{
				auto row = reinterpret_cast<const float*>(mip->data.data() + (size_t)y * mip->width_stride);
				result.insert(result.end(), row, row + size);
			}
			return result;
		}

		// Checks each texel against the CPU: 1 - depth inside an instance's triangle, 0 outside.
		static void check(HLSL::RaytracingAccelerationStructure scene, const Placements& placements)
		{
			const auto hits = trace(scene);

			// Signed distance to the triangle's edges (positive inside); texels within
			// two texels of an edge are rasterization-rule territory and go unchecked.
			auto inside_distance = [](float x, float y)
			{
				float d = std::numeric_limits<float>::max();
				for (int e = 0; e < 3; ++e)
				{
					auto& a = vertices[e];
					auto& b = vertices[(e + 1) % 3];
					const float ex = b[0] - a[0], ey = b[1] - a[1];
					d = std::min(d, (ex * (y - a[1]) - ey * (x - a[0])) / std::sqrt(ex * ex + ey * ey));
				}
				return d;
			};
			const float margin = 2.0f * 2.0f / size;

			size_t checked_hits = 0, checked_misses = 0;
			for (uint py = 0; py < size; ++py)
				for (uint px = 0; px < size; ++px)
				{
					const float x = (px + 0.5f) / size * 2 - 1;
					const float y = -((py + 0.5f) / size * 2 - 1);

					float expected = 0;
					bool  ambiguous = false;
					for (auto& pl : placements)
					{
						if (!pl) continue;
						const float d = inside_distance(x - pl->x, y);
						if (std::abs(d) < margin) ambiguous = true;
						else if (d > 0) expected = 1.0f - pl->z;
					}
					if (ambiguous) continue;

					const float got = hits[py * size + px];
					if (std::abs(got - expected) > 1e-4f)
						throw Test::TestFailure("texel (" + std::to_string(px) + "," + std::to_string(py) + ") hit distance "
							+ std::to_string(got) + ", expected " + std::to_string(expected));
					(expected > 0 ? checked_hits : checked_misses)++;
				}

			ASSERT_TRUE(checked_hits > 500);
			ASSERT_TRUE(checked_misses > 1000);
		}
	};

	// Exercises the BLAS/TLAS builds, instance transforms, the instance -> BLAS reference and the TLAS descriptor.
	TEST(Core.RayQuery, RayQuery_InstancedTriangles)
	{
		skip_without_ray_hits();
		RayQueryTriangles triangles;
		const RayQueryTriangles::Placements placements{ { { -0.45f, 0.0f } }, { { 0.45f, -0.5f } } };
		HAL::RaytracingAccelerationStructure tlas(triangles.device, triangles.instances(placements));   // builds and waits
		triangles.check(tlas.get_handle(), placements);
	}

	// The TLAS across frames: refitted when the instances only moved, built again when a slot empties, fills or is added,
	// kept when the frame does not build. The traced image has to follow the instances in every case.
	TEST(Core.RayQuery, RayQuery_TlasRefit)
	{
		skip_without_ray_hits();
		using Build = HAL::RaytracingAccelerationStructure::Build;
		RayQueryTriangles triangles;
		auto& device = triangles.device;

		HAL::RaytracingAccelerationStructure tlas(device, triangles.instances({ { { -0.45f, 0.0f } }, { { 0.45f, -0.5f } } }));
		HAL::StructuredBufferView<HAL::InstanceDesc> buffer(device, 3);

		auto frame = [&](const RayQueryTriangles::Placements& placements, bool same_instances, Build expected)
		{
			auto instances = triangles.instances(placements);
			tlas.new_frame(true);
			auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
			list->begin(L"TLAS update");
			list->get_copy().update(buffer, 0, std::span<HAL::InstanceDesc>(instances));
			const auto build = tlas.update(list, static_cast<uint>(instances.size()), buffer.get_resource_address(), same_instances);
			list->execute_and_wait();
			ASSERT_TRUE(build == expected);
			triangles.check(tlas.get_handle(), placements);
		};

		frame({ { { -0.45f, -0.2f } }, { { 0.45f, 0.0f } } }, true, Build::Refit);
		frame({ { { 0.45f, 0.3f } }, { { -0.45f, -0.7f } } }, true, Build::Refit);   // a refit of a refit, across the scene
		frame({ { { 0.45f, 0.3f } }, std::nullopt }, false, Build::Full);
		frame({ { { 0.0f, 0.1f } }, std::nullopt }, true, Build::Refit);
		frame({ { { 0.0f, 0.1f } }, { { 0.65f, -0.4f } } }, false, Build::Full);
		frame({ { { 0.0f, 0.1f } }, { { 0.65f, -0.4f } }, { { -0.65f, 0.2f } } }, true, Build::Full);   // the count alone forces it

		tlas.new_frame(false);
		triangles.check(tlas.get_handle(), { { { 0.0f, 0.1f } }, { { 0.65f, -0.4f } }, { { -0.65f, 0.2f } } });
	}

	// The same through a Scene: what its objects do decides how its structure is updated, and a removed object is gone.
	TEST(Core.RayQuery, RayQuery_SceneUpdates)
	{
		skip_without_ray_hits();
		using Build = HAL::RaytracingAccelerationStructure::Build;
		auto& device = RenderSystem::get().get_device();

		auto scene = std::make_shared<Scene>();
		auto object = std::make_shared<MeshAssetInstance>(EngineAssets::material_tester.get_asset());

		auto frame = [&]
		{
			scene->update_transforms();
			scene->begin_raytracing_frame();
			auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
			list->begin(L"Scene raytracing");
			SceneFrameManager::get().prepare(list, *scene);
			scene->update_raytracing(list);
			list->execute_and_wait();
			return scene->last_raytracing_build;
		};
		auto move = [](SceneObject& target, float x)
		{
			auto transform = target.local_transform;
			transform[3][0] = x;
			target.set_local_transform(transform);
		};
		auto hits = [&]
		{
			auto distances = RayQueryTriangles::trace(scene->raytrace_scene->get_handle());
			return static_cast<size_t>(std::ranges::count_if(distances, [](float d) { return d > 0; }));
		};

		ASSERT_TRUE(frame() == Build::None);   // nothing in the scene

		scene->add_child(object);
		ASSERT_TRUE(frame() == Build::Full);
		ASSERT_TRUE(frame() == Build::None);
		const size_t visible = hits();
		ASSERT_TRUE(visible > 100);

		move(*object, 100);
		ASSERT_TRUE(frame() == Build::Refit);
		ASSERT_EQ(hits(), size_t(0));
		move(*object, 0);
		ASSERT_TRUE(frame() == Build::Refit);
		ASSERT_EQ(hits(), visible);
		ASSERT_TRUE(frame() == Build::None);

		scene->remove_child(object);
		ASSERT_TRUE(frame() == Build::Full);
		ASSERT_EQ(hits(), size_t(0));
	}
}
