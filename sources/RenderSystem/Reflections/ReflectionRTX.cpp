module Graphics:ReflectionRTX;

import RenderSystem;
import :RTX;
import :Scene;
import :DDGI;
import :SMAA;
import HAL;
import Core;
import Generated.Frame.Common;
import Generated.GI.Common;
import Generated.GI.Voxel.Common;
import Generated.Meshes.Common;
import Generated.Raytrace.MainRTX;
import Generated.Reflections.Common;
import Generated.Reflections.Passes;


using namespace FrameGraph;
using namespace HAL;

// setup() is fully generated (reflections.prism's own [SetupCondition]).

extern "C++" void PassDefault<Passes::Reflections::ReflectionRTXHalf>::render(
	Passes::Reflections::ReflectionRTXHalf::Context& data, FrameContext& context)
{
	auto noisy_output = *data.RTXReflectionNoiseHalf;
	auto dir_and_pdf  = *data.RTXReflectionDirPdfHalf;
	auto& sceneinfo   = context.graph->get_context<SceneInfo>();
	auto& compute     = context.get_list()->get_compute();

	compute.set_signature(RTX::get().rtx.root_sig);
	context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);
	context.graph->set_slot(Slots::Meshes::SceneData::ID, compute);

	{
		Slots::GI::IndirectRTXHalfGBuffer half_gbuffer;
		half_gbuffer.GetDepth()   = data.GBuffer_HalfDepth->texture_2d;
		half_gbuffer.GetNormals() = data.GBuffer_HalfNormals->texture_2d;
		compute.set(half_gbuffer);
	}

	{
		PROFILE_GPU(L"reflection_rtx_half");
		{
			Slots::GI::Voxel::VoxelOutput output;
			output.GetNoise()     = noisy_output.rw_texture_2d;
			output.GetDirAndPdf() = dir_and_pdf.rw_texture_2d;
			output.GetBlueNoise() = data.BlueNoise->texture_2d;
			// DDGI probe-volume feedback term, sampled by TraceReflection
			// (raytracing.hlsl) -- see IndirectRTX.cpp's own comment on the
			// same binding block.
			{
				float3 cam_pos = context.graph->get_context<CameraInfo>().cam->position;
				output.GetDdgi_cascade0() = ddgi_make_info(cam_pos, 0);
				output.GetDdgi_cascade1() = ddgi_make_info(cam_pos, 1);
				output.GetDdgi_cascade2() = ddgi_make_info(cam_pos, 2);
				output.GetDdgi_cascade3() = ddgi_make_info(cam_pos, 3);
				output.GetDdgi_cascade4() = ddgi_make_info(cam_pos, 4);
			}
			ddgi_bind_feedback(output, data, *context.graph);
			compute.set(output);
		}
		RTX::get().render<Reflections::ReflectionRTXHalf>(compute, sceneinfo.scene->raytrace_scene, noisy_output.get_size());
	}
}

// setup() is fully generated (reflections.prism's own [SetupCondition]) -- feeds
// NRD_REBLUR_Execute (REBLUR_SPECULAR, see [[project-nrd-integration]]) and,
// under DLSS-RR, RTXCombine -- gated purely on RTX/hardware support now,
// independent of upscaler (NRD is the only reflection denoiser).

extern "C++" void PassDefault<Passes::Reflections::ReflectionRTX>::render(
	Passes::Reflections::ReflectionRTX::Context& data, FrameContext& context)
{
	auto& command_list = context.get_list();

	GBuffer gbuffer   = GBufferViewDesc::actualize(data);
	auto noisy_output = *data.RTXReflectionNoise;
	auto dir_and_pdf  = *data.RTXReflectionDirPdf;

	auto& sceneinfo = context.graph->get_context<SceneInfo>();

	command_list->get_compute().set_signature(RTX::get().rtx.root_sig);

	auto& compute = command_list->get_compute();

	context.graph->set_slot(Slots::Frame::FrameInfo::ID, compute);
	context.graph->set_slot(Slots::Meshes::SceneData::ID, compute);

	// Slots::GI::Voxel::VoxelScreen is this codebase's only GBuffer-to-raytracing
	// binding path (RTXShadow reuses it the same way, GBuffer only) -- its
	// voxel-texture/cubemap fields are left unset and fall back to [Auto] null
	// views (see the struct in reflections.prism). MyRaygenShaderReflectionRTXOnly
	// never calls GetVoxels()/GetTex_cube(), and Slots::GI::Voxel::VoxelInfo::ID is never
	// bound at all -- this pass touches no voxel data whatsoever.
	{
		Slots::GI::Voxel::VoxelScreen voxel_screen;
		gbuffer.set_table(voxel_screen.GetGbuffer());
		compute.set(voxel_screen);
	}

	{
		Slots::Reflections::ReflectionRTXUpscale upscale;
		upscale.GetNoiseHalf()          = data.RTXReflectionNoiseHalf->texture_2d;
		upscale.GetDirPdfHalf()         = data.RTXReflectionDirPdfHalf->texture_2d;
		upscale.GetTileFlags()          = data.TileClassifyTiles->texture_2d;
		upscale.GetRoughnessTileFlags() = data.TileRoughnessTiles->texture_2d;
		compute.set(upscale);
	}

	{
		PROFILE_GPU(L"reflection_rtx_only");
		{
			Slots::GI::Voxel::VoxelOutput output;
			output.GetNoise()     = noisy_output.rw_texture_2d;
			output.GetDirAndPdf() = dir_and_pdf.rw_texture_2d;
			output.GetCoat()      = data.RTXReflectionCoat->rw_texture_2d;
			output.GetBlueNoise() = data.BlueNoise->texture_2d;
			// See ReflectionRTXHalf's own comment on the same binding block.
			{
				float3 cam_pos = context.graph->get_context<CameraInfo>().cam->position;
				output.GetDdgi_cascade0() = ddgi_make_info(cam_pos, 0);
				output.GetDdgi_cascade1() = ddgi_make_info(cam_pos, 1);
				output.GetDdgi_cascade2() = ddgi_make_info(cam_pos, 2);
				output.GetDdgi_cascade3() = ddgi_make_info(cam_pos, 3);
				output.GetDdgi_cascade4() = ddgi_make_info(cam_pos, 4);
			}
			ddgi_bind_feedback(output, data, *context.graph);
			compute.set(output);
		}
		RTX::get().render<Reflections::ReflectionRTX>(compute, sceneinfo.scene->raytrace_scene, noisy_output.get_size());
	}
}
