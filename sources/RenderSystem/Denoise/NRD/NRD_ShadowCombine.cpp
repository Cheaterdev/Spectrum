module Graphics:NRD_ShadowCombine;

import RenderSystem;
import :Context;
import HAL;
import Core;
import Generated.Denoise.NRD;
import Generated.Frame.Common;


using namespace FrameGraph;
using namespace HAL;

// Composites NRD's denoised RTX-reference shadow onto ResultTexture, sibling
// of NRD_IndirectCombine.cpp -- OVERWRITES the shadow term (see
// nrd_shadow_combine.hlsl) rather than adding, since it's redoing the same
// direct-lighting term VSM's own passes would otherwise have written. Runs
// only when Shadows::VSM::ShadowSource::RTXReference is selected outside DLSS-RR (see
// [[project-nrd-integration]]).
// setup() is fully generated (nrd_sig_test.prism's own [SetupCondition]).

extern "C++" void PassDefault<Passes::Denoise::NRD::NRD_ShadowCombine>::render(
	Passes::Denoise::NRD::NRD_ShadowCombine::Context& data, FrameContext& context)
{
	auto& command_list = context.get_list();
	GBuffer gbuffer     = GBufferViewDesc::actualize(data);
	auto  target_tex    = *data.ResultTexture;
	auto  sz            = target_tex.get_size();
	auto& compute       = command_list->get_compute();

	context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);

	compute.set_pipeline<PSOS::Denoise::NRD::NRD_ShadowCombine>();

	{
		Slots::Denoise::NRD::NRD_ShadowCombineParams params;
		gbuffer.set_table(params.GetGbuffer());
		params.GetShadow_denoised() = data.VSM_ShadowDenoised->texture_2d;
		params.GetTarget()          = data.ResultTexture->rw_texture_2d;
		compute.set(params);
	}

	compute.dispatch(sz);
}
