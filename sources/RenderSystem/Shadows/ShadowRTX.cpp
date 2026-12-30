module Graphics:ShadowRTX;

import RenderSystem;
import :PSSM;
import :RTX;
import :UpscalingDLSS;
import HAL;
import Core;
import Generated.Frame.Common;
import Generated.GI.Voxel.Common;
import Generated.Meshes.Common;
import Generated.Raytrace.MainRTX;
import Generated.Shadows.Passes;


using namespace FrameGraph;
using namespace HAL;

// setup() is fully generated (shadow_rtx.prism's own [SetupCondition]) -- feeds
// RTXCombine (DLSS-RR) unconditionally, and additionally feeds
// NRD_SIGMA_Execute/NRD_ShadowCombine via VSM_ShadowNoise whenever
// Shadows::VSM::ShadowSource::RTXReference is selected outside DLSS-RR (see
// [[project-nrd-integration]]). Gated the same as ReflectionRTX/IndirectRTX
// now -- always warm on RTX-capable hardware, independent of which
// shadow source is actually selected.

extern "C++" void PassDefault<Passes::Shadows::ShadowRTX>::render(
	Passes::Shadows::ShadowRTX::Context& data, FrameContext& context)
{
	auto& command_list = context.get_list();

	GBuffer gbuffer   = GBufferViewDesc::actualize(data);
	auto noisy_output = *data.RTXShadowNoise;

	auto& sceneinfo = context.graph->get_context<SceneInfo>();

	command_list->get_compute().set_signature(RTX::get().rtx.root_sig);

	auto& compute = command_list->get_compute();

	context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);
	context.graph->set_slot(Slots::Meshes::SceneData::ID, compute);

	// Slots::GI::Voxel::VoxelScreen is this codebase's only GBuffer-to-raytracing
	// binding path -- see ReflectionRTX.cpp's comment on the same. Its
	// voxel-texture/cubemap fields are left unset; MyRaygenShaderShadowRTXOnly
	// never reads them.
	{
		Slots::GI::Voxel::VoxelScreen voxel_screen;
		gbuffer.set_table(voxel_screen.GetGbuffer());
		compute.set(voxel_screen);
	}

	{
		PROFILE_GPU(L"shadow_rtx_only");
		{
			Slots::GI::Voxel::VoxelOutput output;
			output.GetNoise() = noisy_output.rw_texture_2d;
			output.GetShadow_noise() = data.VSM_ShadowNoise->rw_texture_2d;
			compute.set(output);
		}
		RTX::get().render<Shadows::ShadowRTX>(compute, sceneinfo.scene->raytrace_scene, noisy_output.get_size());
	}
}
