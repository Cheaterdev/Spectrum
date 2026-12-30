module Graphics:NRD_IndirectCombine;

import RenderSystem;
import :Context;
import HAL;
import Core;
import Generated.Denoise.NRD;
import Generated.Frame.Common;


using namespace FrameGraph;
using namespace HAL;

// The FSR/DLSS-side equivalent of the indirect term RTXCombine computes for
// DLSS-RR (see [[project-nrd-integration]]). Runs exactly in the
// complementary case to RTXCombine (which handles DLSS-RR itself).
// setup() is fully generated (nrd_sig_test.prism's own [SetupCondition]).

extern "C++" void PassDefault<Passes::Denoise::NRD::NRD_IndirectCombine>::render(
	Passes::Denoise::NRD::NRD_IndirectCombine::Context& data, FrameContext& context)
{
	auto& command_list = context.get_list();
	GBuffer gbuffer     = GBufferViewDesc::actualize(data);
	auto  target_tex    = *data.ResultTexture;
	auto  sz            = target_tex.get_size();
	auto& compute       = command_list->get_compute();

	context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);

	compute.set_pipeline<PSOS::Denoise::NRD::NRD_IndirectCombine>();

	{
		Slots::Denoise::NRD::NRD_IndirectCombineParams params;
		gbuffer.set_table(params.GetGbuffer());
		params.GetIndirect() = data.RTXIndirectDenoised->texture_2d;
		params.GetTarget()   = data.ResultTexture->rw_texture_2d;
		compute.set(params);
	}

	compute.dispatch(sz);
}
