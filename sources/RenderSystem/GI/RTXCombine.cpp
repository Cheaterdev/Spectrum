module Graphics:RTXCombine;

import RenderSystem;
import :Context;
import :UpscalingDLSS;
import HAL;
import Core;
import Generated.Frame.Common;
import Generated.GI.Common;
import Generated.GI.PSO;
import Generated.Meshes.Common;
import Generated.GI.Passes;


using namespace FrameGraph;
using namespace HAL;

// setup() is fully generated (gi.prism's own [SetupCondition]) -- same
// gate as its three producers (ReflectionRTX/IndirectRTX/ShadowRTX), runs
// instead of ReflCombine whenever the user has picked DLSS-RR (and it's
// actually available).

extern "C++" void PassDefault<Passes::GI::RTXCombine>::render(
	Passes::GI::RTXCombine::Context& data, FrameContext& context)
{
	auto& command_list = context.get_list();
	auto  target_tex   = *data.ResultTextureRTXNoise;
	GBuffer gbuffer    = GBufferViewDesc::actualize(data);
	auto  sz           = target_tex.get_size();
	auto& compute      = command_list->get_compute();

	context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);
	context.graph->set_slot(Slots::Meshes::SceneData::ID, compute);

	compute.set_pipeline<PSOS::GI::RTXCombine>();

	{
		Slots::GI::RTXCombine combine;
		gbuffer.set_table(combine.GetGbuffer());
		combine.GetReflection() = data.RTXReflectionNoise->texture_2d;
		combine.GetCoat()       = data.RTXReflectionCoat->texture_2d;
		combine.GetSpecular_out() = data.RTXCombineSpecular->rw_texture_2d;
		combine.GetIndirect()   = data.RTXIndirectNoise->texture_2d;
		combine.GetShadow()     = data.RTXShadowNoise->texture_2d;
		combine.GetTarget()     = data.ResultTextureRTXNoise->rw_texture_2d;
		compute.set(combine);
	}

	compute.dispatch(sz);
}
