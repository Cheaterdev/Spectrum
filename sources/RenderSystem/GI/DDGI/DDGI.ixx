// DDGI probe-volume GI (see [[project-ddgi]] planning notes) -- v1 scaffold.
// See ddgi.prism's PassNode doc comments for the pass shape itself.
export module Graphics:DDGI;

import HAL;
import FrameGraph;
import Core;
import Generated.GI.DDGI.Common;
import Generated.GI.Voxel.Common;
import Generated.GI.DDGI.Passes;

export class VSM;

// Shared by DDGIGraph.cpp's own passes and IndirectRTX.cpp's per-pixel
// feedback sample (raytracing.hlsl's TraceIndirectDiffuse) -- both need the
// exact same grid_min/probe_spacing/probe_counts/atlas_info every frame, or
// the per-pixel sample would read probe positions inconsistent with where
// DDGIProbeTrace/DDGIProbeConvolve actually wrote them. camera_pos recenters
// the grid every frame (snapped to whole probe-spacing steps) -- every call
// site must pass THIS frame's camera position, not a stale one. cascade_index
// selects which of the DDGI_CascadeCount (5) levels to build -- spacing
// doubles per level (cascade 0 = finest, cascade 4 = coarsest), all centered
// on the same camera_pos; see ddgi.prism's own comment on DDGIInfo::cascade_info
// for the buffer/atlas offsets this also fills in.
export Slots::GI::DDGI::DDGIInfo ddgi_make_info(float3 camera_pos, uint32_t cascade_index);

// The probe-volume feedback inputs of a ray tracing pass that samples DDGI
// (IndirectRTX*, ReflectionRTX*), after ddgi_make_info filled the cascades.
// Its DDGI_* resources are [Optional = DDGISelectors::enabled] (voxel.prism):
// with DDGI off nothing creates them, so they stay at the members' null
// fallback and every cascade's sampling flag is cleared instead.
export template<class Data>
void ddgi_bind_feedback(Slots::GI::Voxel::VoxelOutput& output, Data& data, FrameGraph::Graph& graph)
{
	if (graph.get_context<Table::GI::DDGI::DDGISelectors>().enabled)
	{
		output.GetDdgi_irradiance()        = data.DDGI_ProbeIrradiance->texture_2d_array;
		output.GetDdgi_visibility()        = data.DDGI_ProbeVisibility->texture_2d_array;
		output.GetDdgi_residency()         = data.DDGI_ProbeResidency->structured_buffer;
		output.GetDdgi_residency_pending() = data.DDGI_ProbeResidencyPending->rw_structured_buffer;
		return;
	}
	output.GetDdgi_cascade0().GetFlags().x = 0;
	output.GetDdgi_cascade1().GetFlags().x = 0;
	output.GetDdgi_cascade2().GetFlags().x = 0;
	output.GetDdgi_cascade3().GetFlags().x = 0;
	output.GetDdgi_cascade4().GetFlags().x = 0;
}

// Mirrors DDGIGraph.cpp's own free-standing Variable<bool>s (no owning DDGI
// instance exists yet, see DDGISelectors' own comment, ddgi.prism) into
// Table::GI::DDGI::DDGISelectors for the generated setups below to read. Must run
// before graph.setup(), same reasoning as VoxelGI::update_frame() -- called
// from main.cpp next to voxel_gi->update_frame(graph).
export void ddgi_update_selectors(FrameGraph::Graph& graph);

// Diagnostic (see [[project-ddgi]] planning notes): "Disable sky fallback"
// -- read by main.cpp when filling the shared FrameInfo (frame.prism's
// debugFlags, Frame::Dev::RTXDebugFlags::DisableSkyFallback bit) each frame, so
// MyMissShader (raytracing.hlsl) can return flat black instead of the sky
// cubemap on a miss. Lives here (a DDGI-motivated toggle) even though its
// effect isn't DDGI-exclusive -- every RayPayload-based ColorPass consumer
// in the engine shares the one miss shader.
export bool ddgi_sky_fallback_disabled();

// [Multiple=5] pass render bodies (ddgi.prism) -- plain free functions, not
// PassDefault<T>::render specializations, because [Multiple] passes are
// runtime-wired via render_funcs[N] arrays, not the [Static] generated-
// specialization path (see PSSM_Cascade/PSSM.ixx's own template ctor, the
// reference for this exact pattern). No per-instance captured state is
// needed -- each call reads its own cascade index from data.pass_index --
// so the same function is assigned into every array slot.
export void ddgi_probe_select_render(Passes::GI::DDGI::DDGIProbeSelect::Context& data, FrameGraph::FrameContext& context);
export void ddgi_probe_residency_mark_render(Passes::GI::DDGI::DDGIProbeResidencyMark::Context& data, FrameGraph::FrameContext& context);
export void ddgi_probe_dispatch_args_build_render(Passes::GI::DDGI::DDGIProbeDispatchArgsBuild::Context& data, FrameGraph::FrameContext& context);
export void ddgi_probe_trace_render(Passes::GI::DDGI::DDGIProbeTrace::Context& data, FrameGraph::FrameContext& context, const VSM& vsm);
export void ddgi_probe_convolve_render(Passes::GI::DDGI::DDGIProbeConvolve::Context& data, FrameGraph::FrameContext& context);

// Called once at startup (main.cpp, next to VoxelGI's own construction) to
// wire the three [Multiple=5] passes' render_funcs arrays. Templated on the
// concrete Pipeline type for the same reason VoxelGI/PSSM's own registration
// constructors are (that type is only known in main.cpp's own translation
// unit, via the generated pipeline header it includes).
// `vsm` must outlive the pipeline: DDGIProbeTrace fills its
// VSMShadowLookupData from it every frame.
export template<typename TPipeline>
void ddgi_register_passes(TPipeline& pipeline, const VSM& vsm)
{
	for (uint32_t i = 0; i < 5; i++)
	{
		pipeline.dDGIProbeSelect.render_funcs[i]             = ddgi_probe_select_render;
		pipeline.dDGIProbeResidencyMark.render_funcs[i]      = ddgi_probe_residency_mark_render;
		pipeline.dDGIProbeDispatchArgsBuild.render_funcs[i]  = ddgi_probe_dispatch_args_build_render;
		pipeline.dDGIProbeTrace.render_funcs[i]              = [&vsm](Passes::GI::DDGI::DDGIProbeTrace::Context& data, FrameGraph::FrameContext& context)
		{
			ddgi_probe_trace_render(data, context, vsm);
		};
		pipeline.dDGIProbeConvolve.render_funcs[i]           = ddgi_probe_convolve_render;
	}
}
