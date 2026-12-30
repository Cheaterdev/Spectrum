module Graphics:FrameGraphContext;

import :RTX;
import :Scene;
import FrameGraph;
import HAL;

import Core;
import Generated.Frame.Common;
import Generated.GI.Voxel.Common;
import Generated.Meshes.Common;
import Generated.Raytrace.Common;
import Generated.Raytrace.MainRTX;
import Generated.Shadows.Common;
import Generated.Shadows.PSO;
import Generated.Shadows.Screen.Common;
import Generated.Dev.Passes;
import Generated.Raytrace.Dev.Passes;
import Generated.Raytrace.Passes;
import Generated.Renderer.Passes;
import Generated.Shadows.Passes;

#include "bend_sss_cpu.h"
using namespace FrameGraph;

// ── WorkGraph emulation — FlowGraph nodes ──────────────────────────────────

using TileBufView = HAL::StructuredBufferView<Table::Shadows::TileRecord>;

struct WGContext : FlowGraph::GraphContext
{
	FrameContext& frame_ctx;
	ComputeContext& compute;
	const Bend::DispatchData& entry;
	int yz_base;
	int yz_count;
	Handlers::ByteAdressBuffer& wg_buffer;

	WGContext(FrameContext& fc, ComputeContext& c, const Bend::DispatchData& e,
			  int yzb, int yzc, Handlers::ByteAdressBuffer& buf)
		: frame_ctx(fc), compute(c), entry(e), yz_base(yzb), yz_count(yzc), wg_buffer(buf)
	{}
};

struct ClassifyFlowNode : FlowGraph::GraphNode<WGContext>
{
	ClassifyFlowNode() { register_output("tiles"); }

	void operator()(WGContext* ctx) override
	{
		auto tile_buf = ctx->wg_buffer->resource->create_view<TileBufView>(
			*ctx->frame_ctx.frame,
			HAL::StructuredBufferViewDesc{ 0, Constants::Shadows::WG_TileSection, CounterType::Self });

		ctx->compute.clear_counter(tile_buf);

		Slots::Shadows::WorkGR_ClassifyPixels_NodeEmulation slot;
		slot.GetGraphInput().GetDispatch_grid() = vec3(ctx->entry.WaveCount[0], ctx->entry.WaveCount[1], ctx->entry.WaveCount[2]);
		slot.GetGraphInput().GetWaveOffset()    = int2(ctx->entry.WaveOffset_Shader[0], ctx->entry.WaveOffset_Shader[1]);
		slot.GetYZBase()                        = ctx->yz_base;
		slot.GetShadows_Node()                  = tile_buf.append_structured_buffer;

		ctx->compute.set_pipeline<PSOS::Shadows::WorkGR_ClassifyPixels_Node>();
		ctx->compute.set(slot);
		ctx->compute.dispatch(ctx->entry.WaveCount[0], ctx->yz_count, 1);

		get_output(0)->put(tile_buf);
	}
};

struct ShadowsFlowNode : FlowGraph::GraphNode<WGContext>
{
	ShadowsFlowNode() { register_input("tiles"); }

	void operator()(WGContext* ctx) override
	{
		auto tile_buf   = get_input(0)->get<TileBufView>();
		auto& disp_args = ctx->frame_ctx.get_indirect_dispatch_args();

		ctx->frame_ctx.get_list()->get_copy().copy_buffer(
			disp_args.resource.get(), 0,
			tile_buf.get_counter_buffer().get(), tile_buf.get_counter_offset(), 4);

		Slots::Shadows::WorkGR_Shadows_NodeEmulation slot;
		slot.GetInput() = tile_buf.consume_structured_buffer;

		ctx->compute.set_pipeline<PSOS::Shadows::WorkGR_Shadows_Node>();
		ctx->compute.set(slot);
		ctx->compute.exec_indirect(disp_args, 1);

		ctx->frame_ctx.get_list()->get_copy().read_counter(tile_buf, [](uint remaining)
		{
			ASSERT(remaining == 0);
		});
	}
};

// ── ResultCreation -----------------------------------------------------------
// setup() is fully generated (main_pipeline.prism). Clears the freshly created ResultTexture: its memory is reused, so a
// pixel no lighting pass writes would otherwise show last frame's image.

extern "C++" void PassDefault<Passes::Renderer::ResultCreation>::render(Passes::Renderer::ResultCreation::Context& data, FrameGraph::FrameContext& context)
{
	RT::Frame::SingleColor rt;
	rt.GetColor() = data.ResultTexture->render_target;
	context.get_list()->get_graphics().set_rtv(rt, HAL::RTOptions::Default | HAL::RTOptions::ClearColor);
}

// ---- Profiler ---------------------------------------------------------------
// setup() is fully generated (scene.prism's [RenderCondition = `false`]) --
// this pass never actually renders itself (some other UI/overlay pass owns
// the real profiler drawing), it exists purely to keep itself graph-tracked.

extern "C++" void PassDefault<Passes::Dev::Profiler>::render(
	Passes::Dev::Profiler::Context&, FrameGraph::FrameContext&) {}

// ---- RTXShadow --------------------------------------------------------------
// setup() is fully generated (shadow_rtx.prism's own [RenderCondition]).

extern "C++" void PassDefault<Passes::Shadows::RTXShadow>::render(
	Passes::Shadows::RTXShadow::Context& data, FrameGraph::FrameContext& context)
{
	auto& scene_ctx  = context.graph->get_context<SceneInfo>();
	auto& camera_ctx = context.graph->get_context<CameraInfo>();
	auto& sky_ctx    = context.graph->get_context<SkyInfo>();
	auto& frame      = context.graph->get_context<ViewportInfo>();

	auto& compute = context.get_list()->get_compute();

	if (data.ShadowMask.is_new())
		context.get_list()->clear_uav(data.ShadowMask->rw_texture_2d);

	context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);
	context.graph->set_slot(Slots::Meshes::SceneData::ID, compute);

	GBuffer gbuffer = GBufferViewDesc::actualize(data);

	{
		Slots::Raytrace::Raytracing rtx;
		rtx.GetScene() = scene_ctx.scene->raytrace_scene->get_handle();
		compute.set(rtx);
	}
	{
		Slots::GI::Voxel::VoxelScreen voxel_screen;
		gbuffer.set_table(voxel_screen.GetGbuffer());
		voxel_screen.GetPrev_depth() = gbuffer.depth_prev_mips;
		compute.set(voxel_screen);
	}

	// Debug reference mode (see RTX::debug_full_reference_shadow's own
	// comment in RTX.ixx): skip the normal Bend/FFX hybrid-shadow-denoiser
	// dispatch entirely and instead fire a genuine 16-ray soft-shadow
	// reference directly into ShadowMask -- a ground truth to compare VSM's
	// PCSS approximation against, entirely independent of VSM's own code.
	// FrameInfo/SceneData/Raytracing are already bound above, same as the
	// normal path needs them.
	if (RTX::get().debug_full_reference_shadow)
	{
		Slots::Shadows::RTXShadowReference reference;
		gbuffer.set_table(reference.GetGbuffer());
		reference.GetOutput() = data.ShadowMask->rw_texture_2d;
		compute.set(reference);

		compute.set_pipeline<PSOS::Shadows::RTXShadowReferenceCompute>();
		compute.dispatch(ivec2(data.ShadowMask->get_size().x, data.ShadowMask->get_size().y), ivec2{ 16, 16 });
		return;
	}

	auto light = float4(sky_ctx.sun_dir, 0) * camera_ctx.cam->get_view_proj();

	Bend::DispatchList res = Bend::BuildDispatchList(
		{ light.x, light.y, light.z, light.w },
		{ data.ShadowMask->get_size().x, data.ShadowMask->get_size().y },
		{ 0, 0 },
		{ data.ShadowMask->get_size().x, data.ShadowMask->get_size().y },
		false, 64);

	Slots::Shadows::Screen::DispatchParameters dispatch_parameters;
	dispatch_parameters.GetDepthTexture()    = gbuffer.depth.texture_2d;
	dispatch_parameters.GetOutputTexture()   = data.ShadowMask->rw_texture_2d;
	dispatch_parameters.GetLightCoordinate() = float4(
		res.LightCoordinate_Shader[0], res.LightCoordinate_Shader[1],
		res.LightCoordinate_Shader[2], res.LightCoordinate_Shader[3]);
	dispatch_parameters.FarDepthValue       = 0;
	dispatch_parameters.NearDepthValue      = 1;
	dispatch_parameters.InvDepthTextureSize = float2(
		1.0f / data.ShadowMask->get_size().x,
		1.0f / data.ShadowMask->get_size().y);

	dispatch_parameters.SurfaceThickness  =0.001;
	// render_size / upscale_size - keeps the shadow's screen-space search
	// reach a constant fraction of the DISPLAY resolution, regardless of
	// DLSS's current render scale (frame.frame_size varies, upscale_size
	// doesn't). See PixelStepScale's doc comment in SS_Shadow.prism.
	dispatch_parameters.GetPixelStepScale() = float(frame.frame_size.x) / float(frame.upscale_size.x);
	compute.set(dispatch_parameters);

	// Build the emulation FlowGraph once per render call.
	// graph::start() resets all parameter values on each call, so the same
	// graph instance is safe to start() once per YZ chunk.
	FlowGraph::Graph wg_graph;

	auto classify = std::make_shared<ClassifyFlowNode>();
	auto shadows  = std::make_shared<ShadowsFlowNode>();

	wg_graph.register_node(classify);
	wg_graph.register_node(shadows);
	classify->get_output(0)->link(shadows->get_input(0));

	// WaveCount[0] is always 64 (fixed wave size). Split YZ into chunks of 16.
	constexpr int max_yz_chunk = 16;

	for (int i = 0; i < res.DispatchCount; i++)
	{
		auto& e        = res.Dispatch[i];
		int   total_yz = e.WaveCount[1] * e.WaveCount[2];

		for (int yz_base = 0; yz_base < total_yz; yz_base += max_yz_chunk)
		{
			int yz_count = std::min(max_yz_chunk, total_yz - yz_base);
			WGContext wg_ctx(context, compute, e, yz_base, yz_count, data.WorkGraphBuffer);
			wg_graph.start(&wg_ctx);
		}
	}
}

// ── RTXColorPass — full-scene ray-traced color view ────────────────────────
// Casts primary camera rays via the ColorRTX raygen (ColorPass hit/miss) and
// writes the traced color to ColorOutput. On-demand: only enabled when a
// consumer (the debug view) needs ColorOutput.
// setup() is fully generated (raytracing.prism's own [SetupCondition]).

extern "C++" void PassDefault<Passes::Raytrace::Dev::RTXColorPass>::render(
	Passes::Raytrace::Dev::RTXColorPass::Context& data, FrameGraph::FrameContext& context)
{
	auto& sceneinfo = context.graph->get_context<SceneInfo>();
	auto& compute   = context.get_list()->get_compute();

	compute.set_signature(RTX::get().rtx.root_sig);
	context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);
	context.graph->set_slot(Slots::Meshes::SceneData::ID, compute);

	{
		Slots::Raytrace::ColorRTXOutput output;
		output.GetOutput() = data.ColorOutput->rw_texture_2d;
		compute.set(output);
	}

	RTX::get().render<Raytrace::Dev::ColorRTX>(compute, sceneinfo.scene->raytrace_scene, data.ColorOutput->get_size());
}

// ── TranslucentRTX — glass/water over the lit scene ────────────────────────
// setup() is fully generated (raytracing.prism's own [SetupCondition]).

extern "C++" void PassDefault<Passes::Raytrace::TranslucentRTX>::render(
	Passes::Raytrace::TranslucentRTX::Context& data, FrameGraph::FrameContext& context)
{
	auto& sceneinfo = context.graph->get_context<SceneInfo>();
	auto& compute   = context.get_list()->get_compute();

	{
		PROFILE(L"translucent_rtx_bind");
		compute.set_signature(RTX::get().rtx.root_sig);
		context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);
		context.graph->set_slot(Slots::Meshes::SceneData::ID, compute);

		Slots::Raytrace::TranslucentRTXData params;
		params.GetDepth()       = data.GBuffer_Depth->texture_2d;
		params.GetScene_color() = data.ResultTexture->texture_2d;
		params.GetOutput()      = data.ResultTextureNew->rw_texture_2d;
		compute.set(params);
	}

	{
		PROFILE_GPU(L"translucent_rtx_trace");
		RTX::get().render<Raytrace::TranslucentRaygen>(compute, sceneinfo.scene->raytrace_scene, data.ResultTextureNew->get_size());
	}
}
