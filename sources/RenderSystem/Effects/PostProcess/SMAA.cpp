module Graphics:SMAA;


import :FrameGraphContext;
import :TextureAsset;
import :UpscalingDLSS;

import HAL;

#define STRINGIFY(x) #x
#define PPCAT_NX(A, B) A ## B

#define SMAA_TEXTURE(name) \
    EngineAsset<TextureAsset> name(PPCAT_NX(L,#name), [] { \
		return new TextureAsset(to_path(L"textures/" STRINGIFY(name) ".dds")); \
    })

namespace EngineAssets
{
	SMAA_TEXTURE(AreaTex);
	SMAA_TEXTURE(SearchTex);
}

SMAA::SMAA()
{
	area_tex   = EngineAssets::AreaTex.get_asset()->get_texture();
	search_tex = EngineAssets::SearchTex.get_asset()->get_texture();

	// ---- Pass function members ------------------------------------------------

	// setup() is fully generated (smaa.prism's own [SetupCondition]).

	m_smaa_render = [this](Passes::Post::AA::SMAA::Context& data, FrameGraph::FrameContext& context)
	{
		auto& frame   = context.graph->get_context<ViewportInfo>();
		auto& compute = context.get_list()->get_compute();
		ivec2 size    = frame.frame_size;

		// SMAA_Global (Instance0) is bound once, like the original single
		// graphics.set(slot_global) before the first draw: SMAA_RT_METRICS is
		// referenced by all three shaders (SMAA_impl.hlsl reads it at global
		// scope), and the same root-signature slot persists across the pipeline
		// switches below since none of them rebind Instance0.
		compute.set_pipeline<PSOS::Post::AA::EdgeDetectCompute>();
		{
			Slots::Post::AA::SMAA_Global slot_global;
			slot_global.GetColorTex()         = data.ResultTexture->texture_2d;
			slot_global.GetSubsampleIndices() = float4(0, 0, 0, 0);
			slot_global.GetSMAA_RT_METRICS()  = float4(1.0f / size.x, 1.0f / size.y, size);
			slot_global.GetEdgesOut()         = data.SMAA_edges->rw_texture_2d;
			compute.set(slot_global);
		}
		compute.dispatch(size, ivec2{ 16, 16 });

		// Instance1 is reused between SMAA_Weights and SMAA_Blend, same as the
		// original code's two graphics.set() calls for the same slot.
		compute.set_pipeline<PSOS::Post::AA::BlendWeightCompute>();
		{
			Slots::Post::AA::SMAA_Weights slot_edges;
			slot_edges.GetSearchTex() = search_tex->texture_2d().texture_2d;
			slot_edges.GetAreaTex()   = area_tex->texture_2d().texture_2d;
			slot_edges.GetEdgesTex()  = data.SMAA_edges->texture_2d;
			slot_edges.GetBlendOut()  = data.SMAA_blend->rw_texture_2d;
			compute.set(slot_edges);
		}
		compute.dispatch(size, ivec2{ 16, 16 });

		compute.set_pipeline<PSOS::Post::AA::BlendingCompute>();
		{
			Slots::Post::AA::SMAA_Blend slot_blend;
			slot_blend.GetBlendTex()  = data.SMAA_blend->texture_2d;
			slot_blend.GetResultOut() = data.ResultTextureNew->rw_texture_2d;
			compute.set(slot_blend);
		}
		compute.dispatch(size, ivec2{ 16, 16 });
	};
}
