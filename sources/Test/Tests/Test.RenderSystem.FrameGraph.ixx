module;

// FrameGraph.Base.ixx includes this in the global module, outside its export,
// so importing FrameGraph doesn't make ResourceID nameable. Including it here
// in the purview instead would attach a second, distinct ResourceID to this
// module (link errors on every API taking one).
#include "RenderSystem/FrameGraph/autogen/resource_ids.h"

export module Test.RenderSystem.FrameGraph;

#define TEST_MODULE_ID RSFG

export import Test.Framework;
export import Test.HAL.TextureUtils;

import Core;
import HAL;
import RenderSystem;
import Graphics;
import FrameGraph;

// FrameGraph mechanics, driven through the test pipelines in
// sources/Test/Tests/framegraph_tests.prism. Their passes only clear and copy,
// so what's under test is scheduling, culling, resource lifetimes/aliasing,
// cross-queue sync and the per-backend barriers the graph emits. Every result
// is copied into a passed FGT_Sink texture and checked by CPU readback against
// exact colors.

SETUP_CATEGORY(RenderSystem.FrameGraph, []()
{
	if (!GraphicsSystem::create())
		Test::TestRegistry::Instance().SkipCategory("RenderSystem.FrameGraph", "no suitable GPU device found");
});

TEARDOWN_CATEGORY(RenderSystem.FrameGraph, []()
{
	GraphicsSystem::reset();
});

#include "Test.RenderSystem.FrameGraph.Helpers.h"

export namespace Test
{
	// Direct-queue producer (RTV clear) -> consumer copy.
	TEST(RenderSystem.FrameGraph, ProducerConsumer_Graphics)
	{
		auto sink = make_sink();
		FGT_GraphicsPipeline p;
		p.fGT_ProduceRTV.render_func  = rtv_clear(fA, kGreen);
		p.fGT_CopyAToSink.render_func = copy_to_sink(fA);
		GraphRunner r;
		r.run(p, sink);
		expect_color(*read_sink(sink.get()), kGreen, "sink");
	}

	// Async-compute producer -> direct-queue consumer, on each compute queue.
	// Exercises the cross-queue wait the graph inserts for the hand-off.
	TEST(RenderSystem.FrameGraph, AsyncCompute_ToGraphics_AllQueues)
	{
		check_async_queue<FGT_Async1Pipeline>(kRed,   "Async");
		check_async_queue<FGT_Async2Pipeline>(kGreen, "Async2");
		check_async_queue<FGT_Async3Pipeline>(kBlue,  "Async3");
	}

	// Direct -> async compute -> direct: the compute pass consumes a graphics
	// output and produces the input of a later graphics pass, so both
	// directions of cross-queue sync are needed in one frame.
	TEST(RenderSystem.FrameGraph, CrossQueue_RoundTrip)
	{
		auto sink = make_sink();
		FGT_RoundTripPipeline p;
		p.fGT_ProduceRTV.render_func      = rtv_clear(fA, kBlue);
		p.fGT_ComputeCopyAToB.render_func = [](auto& data, FrameContext& ctx)
		{
			ctx.get_list()->get_copy().copy_texture(data.FGT_B.info->resource, 0, data.FGT_A.info->resource, 0);
		};
		p.fGT_CopyBToSink.render_func     = copy_to_sink(fB);
		GraphRunner r;
		r.run(p, sink);
		expect_color(*read_sink(sink.get()), kBlue, "sink");
	}

	// A pass whose output nobody needs is culled; a [Required] one runs anyway.
	TEST(RenderSystem.FrameGraph, Culling_UnusedVsRequired)
	{
		std::atomic<int> unused = 0, required = 0, used = 0;
		auto sink = make_sink();
		FGT_CullingPipeline p;
		p.fGT_Unused.render_func         = uav_clear(fUnused, kRed, &unused);
		p.fGT_RequiredUnused.render_func = uav_clear(fReqOut, kRed, &required);
		p.fGT_ProduceUAV.render_func     = uav_clear(fA, kGreen, &used);
		p.fGT_CopyAToSink.render_func    = copy_to_sink(fA);
		GraphRunner r;
		r.run(p, sink);
		ASSERT_EQ(0, unused.load());
		ASSERT_EQ(1, required.load());
		ASSERT_EQ(1, used.load());
		expect_color(*read_sink(sink.get()), kGreen, "sink");
	}

	// [SetupCondition = false] -> Disabled: never renders. [RenderCondition =
	// false] -> IgnoreRender: links its resources but never renders.
	TEST(RenderSystem.FrameGraph, SetupResult_DisabledAndIgnoreRender)
	{
		std::atomic<int> disabled = 0, ignored = 0;
		auto sink = make_sink();
		FGT_SetupResultPipeline p;
		p.fGT_ProduceUAV.render_func   = uav_clear(fA, kYellow);
		p.fGT_Disabled.render_func     = counter(disabled);
		p.fGT_IgnoreRender.render_func = counter(ignored);
		p.fGT_CopyAToSink.render_func  = copy_to_sink(fA);
		GraphRunner r;
		r.run(p, sink);
		ASSERT_EQ(0, disabled.load());
		ASSERT_EQ(0, ignored.load());
		expect_color(*read_sink(sink.get()), kYellow, "sink");
	}

	// [Recreate]: a later pass derives a new version of FGT_A; consumers after
	// it must see the new version, not the one it was recreated from.
	TEST(RenderSystem.FrameGraph, Recreate_ConsumerSeesLatestVersion)
	{
		auto sink = make_sink();
		FGT_RecreatePipeline p;
		p.fGT_ProduceUAV.render_func  = uav_clear(fA, kRed);
		p.fGT_Recreate.render_func    = uav_clear(fANew, kGreen);
		p.fGT_CopyAToSink.render_func = copy_to_sink(fA);
		GraphRunner r;
		r.run(p, sink);
		expect_color(*read_sink(sink.get()), kGreen, "sink");
	}

	// Transient resources with disjoint lifetimes may share memory, one of them
	// on the async queue. Each is written and immediately copied out to its own
	// region of the sink, so a missing aliasing barrier or a wrongly overlapped
	// allocation shows up as the wrong color in some region.
	TEST(RenderSystem.FrameGraph, TransientAliasing_DisjointLifetimes)
	{
		auto sink = make_sink(W * 3, H);
		FGT_AliasingPipeline p;
		p.fGT_ProduceAlias0.render_func = uav_clear(fAlias0, kPalette[0]);
		p.fGT_CopyAlias0.render_func    = copy_to_sink(fAlias0, ivec3(0 * W, 0, 0));
		p.fGT_ProduceAlias1.render_func = uav_clear(fAlias1, kPalette[1]);
		p.fGT_CopyAlias1.render_func    = copy_to_sink(fAlias1, ivec3(1 * W, 0, 0));
		p.fGT_ProduceAlias2.render_func = uav_clear(fAlias2, kPalette[2]);
		p.fGT_CopyAlias2.render_func    = copy_to_sink(fAlias2, ivec3(2 * W, 0, 0));
		GraphRunner r;
		r.run(p, sink);
		auto result = read_sink(sink.get());
		for (int i = 0; i < 3; ++i)
			expect_color(*result, kPalette[i], "region " + std::to_string(i), { i * W, 0 });
	}

	// A Static resource keeps its contents across frames: written in frame 0
	// only (IgnoreRender afterwards), read every frame.
	TEST(RenderSystem.FrameGraph, StaticResource_PersistsAcrossFrames)
	{
		GraphRunner r;
		for (int frame = 0; frame < 3; ++frame)
		{
			auto sink = make_sink();
			FGT_StaticPipeline p;
			p.fGT_WriteStatic.render_func      = uav_clear(fStatic, kBlue);
			p.fGT_CopyStaticToSink.render_func = copy_to_sink(fStatic);
			r.state().write_static = frame == 0;
			r.run(p, sink);
			expect_color(*read_sink(sink.get()), kBlue, "frame " + std::to_string(frame));
		}
	}

	// [PrevFor]: the prev resource must hold the current resource's contents
	// from the previous frame.
	TEST(RenderSystem.FrameGraph, History_PrevHoldsLastFrame)
	{
		GraphRunner r;
		for (int frame = 0; frame < 4; ++frame)
		{
			auto sink = make_sink();
			FGT_HistoryPipeline p;
			p.fGT_WriteHist.render_func          = uav_clear(fHist, kPalette[frame]);
			p.fGT_CopyHistPrevToSink.render_func = copy_to_sink(fHistPrv);
			r.run(p, sink);
			// Frame 0's prev has no history yet.
			if (frame > 0)
				expect_color(*read_sink(sink.get()), kPalette[frame - 1], "frame " + std::to_string(frame));
		}
	}

	// Transient sizes change every frame, as the viewport does while the
	// window is being resized.
	TEST(RenderSystem.FrameGraph, Resize_EveryFrame)
	{
		const ivec2 sizes[] = { { 64, 64 }, { 96, 48 }, { 33, 17 }, { 128, 128 }, { 64, 64 } };
		GraphRunner r;
		for (int frame = 0; frame < (int)std::size(sizes); ++frame)
		{
			const ivec2 size  = sizes[frame];
			const Color color = kPalette[frame % std::size(kPalette)];
			auto sink = make_sink(size.x, size.y);
			FGT_Async1Pipeline p;
			p.fGT_ProduceUAV.render_func  = uav_clear(fA, color);
			p.fGT_CopyAToSink.render_func = copy_to_sink(fA, ivec3(0, 0, 0), ivec3(size, 1));
			r.run(p, sink, size);
			expect_color(*read_sink(sink.get()), color, "frame " + std::to_string(frame), {}, size);
		}
	}

	// Several frames submitted back to back without waiting, as the app does
	// with frames in flight: transient memory and command lists from frame N
	// must not be recycled while frame N is still on the GPU.
	TEST(RenderSystem.FrameGraph, FramesInFlight_NoWait)
	{
		constexpr int frames = 6;
		std::vector<std::shared_ptr<HAL::TextureResource>> sinks;
		std::vector<HAL::FenceWaiter> fences;

		GraphRunner r;
		for (int frame = 0; frame < frames; ++frame)
		{
			sinks.push_back(make_sink());
			FGT_Async1Pipeline p;
			p.fGT_ProduceUAV.render_func  = uav_clear(fA, kPalette[frame]);
			p.fGT_CopyAToSink.render_func = copy_to_sink(fA);
			fences.push_back(r.run(p, sinks.back(), ivec2(W, H), false));
		}
		for (auto& f : fences)
			f.wait();

		for (int frame = 0; frame < frames; ++frame)
			expect_color(*read_sink(sinks[frame].get()), kPalette[frame], "frame " + std::to_string(frame));
	}

	// After the GPU finishes a frame, the queue's thread still runs the readback callbacks and then releases what the
	// command lists tracked, descriptors of the graph's own pool included. Destroying the graph has to wait for that.
	TEST(RenderSystem.FrameGraph, Destroy_WaitsForQueueCleanup)
	{
		std::atomic<bool> cleaned_up = false;
		HAL::StructuredBufferView<uint> buffer(RenderSystem::get().get_device(), 1);
		auto sink = make_sink();
		{
			FGT_GraphicsPipeline p;
			p.fGT_ProduceRTV.render_func  = rtv_clear(fA, kGreen);
			p.fGT_CopyAToSink.render_func = [&](auto& data, FrameContext& ctx)
			{
				copy_to_sink(fA)(data, ctx);
				ctx.get_list()->get_copy().read_buffer(buffer.resource.get(), 0, sizeof(uint), [&](std::span<std::byte>)
				{
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
					cleaned_up = true;
				});
			};
			GraphRunner r;
			r.run(p, sink);
		}
		const bool waited = cleaned_up;
		RenderSystem::get().get_device().wait_idle();   // the callback uses this function's locals
		ASSERT_TRUE(waited);
	}

	// Mip 0 written on the direct queue, mips 1..3 on async compute, each
	// through its own single-mip UAV: the graph and the HAL must track the mips
	// separately and hand the half-written texture across queues.
	TEST(RenderSystem.FrameGraph, Mips_PerMipWritesAcrossQueues)
	{
		constexpr uint mips = 4;
		auto sink = make_sink(W, H, 1, mips);
		FGT_MipsPipeline p;
		p.fGT_WriteMip0.render_func = [](auto& data, FrameContext& ctx)
		{
			ctx.get_list()->clear_uav(data.FGT_Mips->create_mip(0, *ctx.get_list()).rw_texture_2d, kPalette[0].linear());
		};
		p.fGT_WriteUpperMips.render_func = [](auto& data, FrameContext& ctx)
		{
			for (uint m = 1; m < mips; ++m)
				ctx.get_list()->clear_uav(data.FGT_Mips->create_mip(m, *ctx.get_list()).rw_texture_2d, kPalette[m].linear());
		};
		p.fGT_CopyMipsToSink.render_func = copy_subresources_to_sink(fMips, mips);
		GraphRunner r;
		r.run(p, sink);

		auto subs = read_sink_subresources(sink.get());
		for (uint m = 0; m < mips; ++m)
			expect_color(*subs[m], kPalette[m], "mip " + std::to_string(m), {}, { W >> m, H >> m });
	}

	// Slices 0..1 written as UAVs on async compute, slice 2 as a render target
	// on the direct queue: one resource in two different layouts at once.
	TEST(RenderSystem.FrameGraph, ArraySlices_UAVAndRTVAcrossQueues)
	{
		constexpr uint slices = 3;
		auto sink = make_sink(W, H, slices, 1);
		FGT_ArrayPipeline p;
		p.fGT_WriteSlicesUAV.render_func = [](auto& data, FrameContext& ctx)
		{
			for (uint s = 0; s < 2; ++s)
				ctx.get_list()->clear_uav(data.FGT_Array->create_2d_slice(s, *ctx.get_list()).rw_texture_2d, kPalette[s].linear());
		};
		p.fGT_WriteSliceRTV.render_func = [](auto& data, FrameContext& ctx)
		{
			HAL::CompiledRT rt;
			rt.table_rtv = data.FGT_Array->create_2d_slice(2, *ctx.get_list()).render_target;
			ctx.get_list()->get_graphics().set_rtv(rt,
				HAL::RTOptions::Default | HAL::RTOptions::ClearColor, 0.0f, 0, kPalette[2].linear());
		};
		p.fGT_CopyArrayToSink.render_func = copy_subresources_to_sink(fArray, slices);
		GraphRunner r;
		r.run(p, sink);

		auto subs = read_sink_subresources(sink.get());
		for (uint s = 0; s < slices; ++s)
			expect_color(*subs[s], kPalette[s], "slice " + std::to_string(s));
	}

	// Each cube face cleared through its own face UAV, copied face by face into
	// a 6-slice sink.
	TEST(RenderSystem.FrameGraph, CubeFaces_PerFaceWrites)
	{
		constexpr int size = 32;
		auto sink = make_sink(size, size, 6, 1);
		FGT_CubePipeline p;
		p.fGT_WriteCubeFaces.render_func = [](auto& data, FrameContext& ctx)
		{
			for (uint f = 0; f < 6; ++f)
				ctx.get_list()->clear_uav(data.FGT_Cube->faces[f].rw_texture_2d, kPalette[f].linear());
		};
		p.fGT_CopyCubeToSink.render_func = copy_subresources_to_sink(fCube, 6);
		GraphRunner r;
		r.run(p, sink);

		auto subs = read_sink_subresources(sink.get());
		for (uint f = 0; f < 6; ++f)
			expect_color(*subs[f], kPalette[f], "face " + std::to_string(f), {}, { size, size });
	}

	// CPU data uploaded into a transient structured buffer on the direct queue,
	// copied into a Static one on async compute, read back after the frame.
	TEST(RenderSystem.FrameGraph, Buffer_UploadThenCopyAcrossQueues)
	{
		constexpr uint count = 256;
		std::vector<uint> expected(count);
		for (uint i = 0; i < count; ++i)
			expected[i] = i * 3 + 7;

		HAL::Resource::ptr result;
		auto sink = make_sink();   // unused by this pipeline; the runner always passes one
		FGT_BufferPipeline p;
		p.fGT_UploadBuffer.render_func = [&](auto& data, FrameContext& ctx)
		{
			ctx.get_list()->get_copy().update<uint>(*data.FGT_BufA, 0, std::span<uint>(expected));
		};
		p.fGT_CopyBuffer.render_func = [&](auto& data, FrameContext& ctx)
		{
			result = data.FGT_BufB.info->resource;
			ctx.get_list()->get_copy().copy_buffer(data.FGT_BufB.info->resource.get(), 0,
				data.FGT_BufA.info->resource.get(), 0, count * sizeof(uint));
		};
		GraphRunner r;
		r.run(p, sink);
		ASSERT_TRUE(result != nullptr);

		std::vector<uint> actual(count);
		auto list = RenderSystem::get().get_device().get_upload_list();
		auto done = list->get_copy().read_buffer(result.get(), 0, count * sizeof(uint), [&](std::span<std::byte> bytes)
		{
			std::memcpy(actual.data(), bytes.data(), std::min(bytes.size(), actual.size() * sizeof(uint)));
		});
		list->execute_and_wait();
		done.wait();

		for (uint i = 0; i < count; ++i)
			if (actual[i] != expected[i])
				throw Test::TestFailure("element " + std::to_string(i) + " is " + std::to_string(actual[i])
					+ ", expected " + std::to_string(expected[i]));
	}

	// MipMapGenerator::generate on async compute over a pattern uploaded into
	// mip 0. Every mip is checked against a CPU box filter, and against a
	// golden image (D3D12 reference, for comparing other backends).
	TEST(RenderSystem.FrameGraph, MipGeneration_2D)
	{
		constexpr int size = W;
		constexpr uint mips = 7;   // 64 -> 1
		const Image level0 = mip_pattern(size, 0);

		auto sink = make_sink(size, size, 1, mips);
		FGT_MipGenPipeline p;
		p.fGT_UploadMipPattern.render_func = [&](auto& data, FrameContext& ctx)
		{
			ctx.get_list()->get_copy().update_texture(data.FGT_MipChain.info->resource, ivec3(0, 0, 0),
				ivec3(size, size, 1), 0, reinterpret_cast<const char*>(level0.data()), size * 4);
		};
		p.fGT_GenerateMips.render_func = [](auto& data, FrameContext& ctx)
		{
			MipMapGenerator::get().generate(ctx.get_list()->get_compute(), *data.FGT_MipChain);
		};
		p.fGT_CopyMipChainToSink.render_func = copy_subresources_to_sink(fMipChain, mips);
		GraphRunner r;
		r.run(p, sink, ivec2(size, size));

		auto subs = read_sink_subresources(sink.get());
		Image expected = level0;
		for (uint m = 0; m < mips; ++m)
		{
			const int mip_size = size >> m;
			if (m > 0)
				expected = box_downsample(expected, mip_size * 2);
			expect_image(*subs[m], expected, mip_size, "mip " + std::to_string(m));
			Test::check_texture_data_reference(subs[m], "fg_mipgen_2d_mip" + std::to_string(m));
		}
	}

	// MipMapGenerator::generate_cube: one dispatch per batch covers all six
	// faces (face in Z), a separate code path from the 2D generator. Each face
	// gets a different pattern so a face mix-up shows.
	TEST(RenderSystem.FrameGraph, MipGeneration_Cube)
	{
		constexpr int size = 32;
		constexpr uint mips = 6;   // 32 -> 1
		std::vector<Image> level0;
		for (int f = 0; f < 6; ++f)
			level0.push_back(mip_pattern(size, f));

		auto sink = make_sink(size, size, 6, mips);
		FGT_CubeMipGenPipeline p;
		p.fGT_UploadCubeMipPattern.render_func = [&](auto& data, FrameContext& ctx)
		{
			for (uint f = 0; f < 6; ++f)
				ctx.get_list()->get_copy().update_texture(data.FGT_CubeMipChain.info->resource, ivec3(0, 0, 0),
					ivec3(size, size, 1), f * mips, reinterpret_cast<const char*>(level0[f].data()), size * 4);
		};
		p.fGT_GenerateCubeMips.render_func = [](auto& data, FrameContext& ctx)
		{
			MipMapGenerator::get().generate_cube(ctx.get_list()->get_compute(), *data.FGT_CubeMipChain);
		};
		p.fGT_CopyCubeMipChainToSink.render_func = copy_subresources_to_sink(fCubeMipChain, 6 * mips);
		GraphRunner r;
		r.run(p, sink);

		auto subs = read_sink_subresources(sink.get());
		for (uint f = 0; f < 6; ++f)
		{
			Image expected = level0[f];
			for (uint m = 0; m < mips; ++m)
			{
				const int  mip_size = size >> m;
				const uint sub      = m + f * mips;
				const auto what     = "face " + std::to_string(f) + " mip " + std::to_string(m);
				if (m > 0)
					expected = box_downsample(expected, mip_size * 2);
				expect_image(*subs[sub], expected, mip_size, what);
				Test::check_texture_data_reference(subs[sub],
					"fg_mipgen_cube_f" + std::to_string(f) + "_mip" + std::to_string(m));
			}
		}
	}

	// The real sky bake: CubeSky renders the atmosphere into sky_cubemap
	// (SkyRender's render function, PreSetup sun-direction diff),
	// CubeMapDownsample builds its mips, CubeMapEnviromentProcessor filters the
	// specular and diffuse IBL cubes. Mip 0 of every face of both is compared
	// against D3D12 goldens, tonemapped to 8 bits.
	TEST(RenderSystem.FrameGraph, Effect_SkyBake)
	{
		// The two filtered cubes differ in size (sky.prism: 64 specular, 16 diffuse), so each is read back
		// into a sink of its own size.
		auto bake = [](int size, bool diffuse)
		{
			auto sink = make_sink(size, size, 6, 1, HAL::Format::R11G11B10_FLOAT);

			FGT_SkyPipeline p;
			SkyRender sky(p);
			p.fGT_CopySkyToSink.render_func = [diffuse](auto& data, FrameContext& ctx)
			{
				auto& copy = ctx.get_list()->get_copy();
				const auto& cube = diffuse ? data.sky_cubemap_filtered_diffuse.info->resource : data.sky_cubemap_filtered.info->resource;
				const uint mips = cube->get_desc().as_texture().mip_levels;
				for (uint f = 0; f < 6; ++f)
					copy.copy_texture(data.FGT_Sink.info->resource, f, cube, f * mips);
			};

			GraphRunner r;
			r.graph.get_context<SkyInfo>().sun_dir = float3(0.3f, 0.6f, 0.4f).normalize();
			r.on_frame = add_frame_info;
			r.run(p, sink, ivec2(size, size));

			return read_sink_subresources(sink.get());
		};

		auto specular = bake(64, false);
		auto diffuse  = bake(16, true);
		const Test::TextureCompare hdr{ .tolerance = 4, .float_encoding = Test::FloatEncoding::Tonemapped, .exposure = 1.0f };
		for (uint f = 0; f < 6; ++f)
		{
			Test::check_texture_data_reference(specular[f], "fg_sky_specular_f" + std::to_string(f), hdr);
			Test::check_texture_data_reference(diffuse[f],  "fg_sky_diffuse_f" + std::to_string(f), hdr);
		}
	}

	// The real Tonemap pass (histogram build, auto-exposure adapt, AgX apply) in
	// place on a synthetic HDR ResultTexture. Bloom is off, so Tonemap creates
	// ExposureState itself; auto exposure snaps on first use (Tonemap.cpp's
	// g_reset), so one frame is deterministic. Checked for what any display
	// tonemap must guarantee -- output in [0, 1], monotonic along each luminance
	// ramp -- and against a D3D12 golden.
	TEST(RenderSystem.FrameGraph, Effect_Tonemap)
	{
		constexpr int w = kReferenceWidth, h = kReferenceHeight;
		const auto input = hdr_ramp_image(w, h);
		auto sink = make_sink(w, h, 1, 1, HAL::Format::R16G16B16A16_FLOAT);

		FGT_TonemapPipeline p;
		p.fGT_UploadHDR.render_func = [&](auto& data, FrameContext& ctx)
		{
			ctx.get_list()->get_copy().update_texture(data.ResultTexture.info->resource, ivec3(0, 0, 0),
				ivec3(w, h, 1), 0, reinterpret_cast<const char*>(input.data()), w * 4 * sizeof(uint16_t));
		};
		p.fGT_CopyResultToSink.render_func = [](auto& data, FrameContext& ctx)
		{
			ctx.get_list()->get_copy().copy_texture(data.FGT_Sink.info->resource, 0, data.ResultTexture.info->resource, 0);
		};

		GraphRunner r;
		r.graph.get_context<Table::Post::BloomSelectors>().enabled = false;
		r.graph.get_context<ViewportInfo>().frame_size   = { w, h };
		r.graph.get_context<ViewportInfo>().upscale_size = { w, h };
		r.run(p, sink, ivec2(w, h));

		auto result = read_sink(sink.get());

		// Linear readback of the FP16 output for the range/monotonic checks.
		auto& mip = result->array[0]->mips[0];
		auto  lum = [&](int x, int y)
		{
			auto px = reinterpret_cast<const uint16_t*>(mip->data.data() + (size_t)y * mip->width_stride) + x * 4;
			auto half = [](uint16_t v) { return std::bit_cast<float>(((v & 0x8000u) << 16) | (((v >> 10) & 0x1Fu) ? ((((v >> 10) & 0x1Fu) + 112u) << 23) : 0u) | ((v & 0x3FFu) << 13)); };
			return 0.2126f * half(px[0]) + 0.7152f * half(px[1]) + 0.0722f * half(px[2]);
		};
		for (int band = 0; band < 3; ++band)
		{
			const int y = band * h / 3 + h / 6;
			float prev = -1.0f;
			for (int x = 0; x < w; ++x)
			{
				const float l = lum(x, y);
				if (l < 0.0f || l > 1.001f)
					throw Test::TestFailure("band " + std::to_string(band) + " x " + std::to_string(x)
						+ ": tonemapped luminance " + std::to_string(l) + " outside [0, 1]");
				if (l + 1e-3f < prev)
					throw Test::TestFailure("band " + std::to_string(band) + " x " + std::to_string(x)
						+ ": tonemapped luminance drops from " + std::to_string(prev) + " to " + std::to_string(l));
				prev = l;
			}
		}

		Test::check_texture_data_reference(result, "fg_tonemap_agx");
	}

	// The real bloom chain (BloomBuild: threshold downsample + temporal resolve,
	// BloomProcess: down/up chain + lens flare, BloomComposite: add onto
	// ResultTexture) on a dim scene with three small, very bright squares. One
	// frame: the temporal step resets on its first frame, and ExposureState is
	// zeroed when created, so the threshold is deterministic. Checked for a halo
	// around each bright square (energy where the input was dim) and against a
	// D3D12 golden of the HDR result, tonemapped.
	TEST(RenderSystem.FrameGraph, Effect_Bloom)
	{
		constexpr int w = kReferenceWidth, h = kReferenceHeight;
		constexpr float background = 0.05f;
		// Positions/sizes as fractions of the image: bloom's radius scales with
		// resolution (it works on upscale_size / 4 and below), so this keeps the
		// scene the same at any reference size.
		struct Spot { int x, y; vec3 color; };
		// Rounded in double: int(h * 0.70f) truncates 755.99998 on MSVC but 756.0 on Clang, which
		// moved the spot by a pixel between platforms.
		const auto at = [](int n, float fraction) { return int(std::lround(double(n) * fraction)); };
		const Spot spots[] = {
			{ at(w, 0.19f), at(h, 0.31f), vec3(60.0f,  8.0f,  4.0f) },
			{ at(w, 0.50f), at(h, 0.50f), vec3(40.0f, 40.0f, 40.0f) },
			{ at(w, 0.78f), at(h, 0.70f), vec3( 4.0f, 10.0f, 60.0f) },
		};
		const int spot_half = std::max(3, h / 40);
		const int halo_gap  = std::max(8, h / 16);

		std::vector<uint16_t> input((size_t)w * h * 4);
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x)
			{
				vec3 c(background, background, background);
				for (auto& s : spots)
					if (std::abs(x - s.x) <= spot_half && std::abs(y - s.y) <= spot_half)
						c = s.color;
				uint16_t* p = &input[((size_t)y * w + x) * 4];
				p[0] = float_to_half(c.x); p[1] = float_to_half(c.y); p[2] = float_to_half(c.z); p[3] = float_to_half(1.0f);
			}

		auto sink = make_sink(w, h, 1, 1, HAL::Format::R16G16B16A16_FLOAT);

		FGT_BloomPipeline p;
		p.fGT_UploadHDR.render_func = [&](auto& data, FrameContext& ctx)
		{
			ctx.get_list()->get_copy().update_texture(data.ResultTexture.info->resource, ivec3(0, 0, 0),
				ivec3(w, h, 1), 0, reinterpret_cast<const char*>(input.data()), w * 4 * sizeof(uint16_t));
		};
		p.fGT_ProduceBloomInputs.render_func = [](auto& data, FrameContext& ctx)
		{
			HAL::CompiledRT rt;
			rt.table_rtv = data.GBuffer_Speed->render_target;
			rt.table_dsv = data.GBuffer_Depth->depth_stencil;
			ctx.get_list()->get_graphics().set_rtv(rt,
				HAL::RTOptions::Default | HAL::RTOptions::ClearColor | HAL::RTOptions::ClearDepth, 0.0f, 0, vec4(0, 0, 0, 0));
		};
		p.fGT_CopyResultToSink.render_func = [](auto& data, FrameContext& ctx)
		{
			ctx.get_list()->get_copy().copy_texture(data.FGT_Sink.info->resource, 0, data.ResultTexture.info->resource, 0);
		};

		GraphRunner r;
		r.graph.get_context<ViewportInfo>().frame_size   = { w, h };
		r.graph.get_context<ViewportInfo>().upscale_size = { w, h };
		r.on_frame = add_frame_info;
		r.run(p, sink, ivec2(w, h));

		auto result = read_sink(sink.get());

		auto& mip = result->array[0]->mips[0];
		auto  lum = [&](int x, int y)
		{
			auto px = reinterpret_cast<const uint16_t*>(mip->data.data() + (size_t)y * mip->width_stride) + x * 4;
			auto half = [](uint16_t v) { return std::bit_cast<float>(((v & 0x8000u) << 16) | (((v >> 10) & 0x1Fu) ? ((((v >> 10) & 0x1Fu) + 112u) << 23) : 0u) | ((v & 0x3FFu) << 13)); };
			return 0.2126f * half(px[0]) + 0.7152f * half(px[1]) + 0.0722f * half(px[2]);
		};
		for (int i = 0; i < 3; ++i)
		{
			// Just outside the square the input is pure background; bloom must
			// have spread energy there.
			const float halo = lum(spots[i].x + spot_half + halo_gap, spots[i].y);
			if (!(halo > background * 1.5f))
				throw Test::TestFailure("no bloom halo next to spot " + std::to_string(i) + ": luminance "
					+ std::to_string(halo) + " vs background " + std::to_string(background));
		}

		Test::check_texture_data_reference(result, "fg_bloom",
			Test::TextureCompare{ .float_encoding = Test::FloatEncoding::Tonemapped, .exposure = 1.0f });
	}
}
