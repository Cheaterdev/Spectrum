// The Bloom pass bodies. Members of PassDefault<Passes::Post::Bloom*>, which module FrameGraph owns, so they are
// defined from a FrameGraph unit; the settings come through bloom_settings() (Bloom.cpp).
module FrameGraph;

import RenderSystem;
import Graphics;
import HAL;
import Core;

using namespace FrameGraph;
using namespace HAL;

namespace
{
	constexpr float c_sum_reference_levels = 6.0f;

	// The Variable<>s' values for the frame being recorded (Bloom.cpp), read once per pass.
	BloomSettings g_s;

	// Level 0 is BloomTAA (quarter output), levels 1+ are BloomDown's mips.
	uint used_levels(HAL::Texture2DView& down)
	{
		return std::min<uint>(uint(std::max(int(g_s.levels), 2)), down.get_mip_count() + 1);
	}

	float2 texel_of(ivec2 size) { return float2(1.0f / size.x, 1.0f / size.y); }

	// Downsample + bright pass of the scene into level 0 (quarter output).
	// The 13-tap footprint is sized in output-space texels (half of level 0's
	// texel), not the source's: the source is render resolution, whose ratio
	// to the output depends on the upscaler, and this keeps the filter the
	// same at any ratio (exactly the 2x case at DLSS Performance).
	// ExposureState is Static and written by Tonemap after bloom, so on the frame
	// it is created bloom would threshold against whatever the allocation held
	// (heap memory is reused). Zero is what the downsample shader treats as "no
	// exposure yet" (falls back to 1).
	template<class TContext>
	void reset_exposure_if_new(TContext& data, FrameContext& context)
	{
		if (!data.ExposureState.is_new())
			return;

		float4 zero[1] = {};
		context.get_list()->get_copy().update<float4>(*data.ExposureState, 0, std::span(zero));
	}

	void bloom_level0(HAL::ComputeContext& compute, const HAL::Texture2DView& scene,
		HAL::Texture2DView& target, const auto& exposure, bool unjitter)
	{
		PROFILE(L"bloom_level0");
		compute.set_pipeline<PSOS::Post::BloomDownsample>();

		Slots::Post::BloomDownsample params;
		params.GetSource()         = scene.texture_2d;
		params.GetSource_texel()   = texel_of(target.get_size()) * 0.5f;
		params.GetKaris()          = g_s.karis ? 1u : 0u;
		params.GetThreshold()      = g_s.threshold;
		params.GetKnee()           = g_s.knee;
		params.GetUnjitter()       = unjitter ? 1u : 0u;
		params.GetExposure_state() = exposure;
		params.GetTarget()         = target.rw_texture_2d;
		compute.set(params);
		compute.dispatch(target.get_size(), ivec2{ 8, 8 });
	}

	// Levels 1+, the upsample chain and the lens flare, from level 0.
	// Shared by BloomProcess and BloomBuildPost: both Contexts carry the fields.
	template<class TContext>
	void bloom_process(TContext& data, FrameContext& context)
	{
		auto& compute = context.get_list()->get_compute();
		auto& list    = context.get_list();

		HAL::Texture2DView& level0 = *data.BloomTAA;
		HAL::Texture2DView& down   = *data.BloomDown;
		const uint levels = used_levels(down);

		auto level_size = [&](uint level)
		{
			if (level == 0) return level0.get_size();
			const ivec2 base = down.get_size();
			return ivec2(std::max(base.x >> (level - 1), 1), std::max(base.y >> (level - 1), 1));
		};
		auto level_view = [&](uint level)
		{
			return level == 0 ? level0 : down.create_mip(level - 1, *list);
		};

		{
			PROFILE(L"bloom_downsample");
			compute.set_pipeline<PSOS::Post::BloomDownsample>();

			for (uint level = 1; level < levels; level++)
			{
				Slots::Post::BloomDownsample params;
				params.GetSource()       = level_view(level - 1).texture_2d;
				params.GetSource_texel() = texel_of(level_size(level - 1));
				params.GetKaris()        = 0;
				params.GetThreshold()    = 0;
				params.GetUnjitter()     = 0;
				params.GetTarget()       = down.create_mip(level - 1, *list).rw_texture_2d;
				compute.set(params);
				compute.dispatch(level_size(level), ivec2{ 8, 8 });
			}
		}
		{
			PROFILE(L"bloom_upsample");
			compute.set_pipeline<PSOS::Post::BloomUpsample>();
			HAL::Texture2DView& up = *data.BloomUp;

			// up[k] = level[k] + tent(up[k + 1]), starting from the smallest
			// level itself; up's mip at the last level is never written or read.
			for (int level = int(levels) - 2; level >= 0; level--)
			{
				const bool from_last = level == int(levels) - 2;

				Slots::Post::BloomUpsample params;
				params.GetLow()       = from_last ? level_view(level + 1).texture_2d : up.create_mip(level + 1, *list).texture_2d;
				params.GetHigh()      = level_view(level).texture_2d;
				params.GetTarget()    = up.create_mip(level, *list).rw_texture_2d;
				params.GetLow_texel() = texel_of(level_size(level + 1));
				params.GetRadius()    = g_s.radius;
				params.GetMode()      = Post::BloomMode(g_s.mode);
				params.GetScatter()   = g_s.scatter;
				compute.set(params);
				compute.dispatch(level_size(level), ivec2{ 8, 8 });
			}
		}

		// Flare source: level 0 itself, same size as the Flare* targets.
		lens_flare_build(compute, *list, level0,
			*data.FlareGhosts, *data.FlareStreakA, *data.FlareStreakB, *data.FlareStreaks);
	}

	// Last frame BloomBuild's temporal resolve ran, to detect a gap (bloom off,
	// DLSS-RR path, first frame) after which the history is stale.
	uint64_t g_last_temporal_frame = ~0ull;
	ivec2    g_last_temporal_size  = ivec2(0, 0);
}

// setup() is fully generated for all four (bloom.prism's own [SetupCondition]s).
void PassDefault<Passes::Post::BloomBuild>::render(Passes::Post::BloomBuild::Context& data, FrameContext& context)
{
	g_s = bloom_settings();
	auto& compute = context.get_list()->get_compute();
	compute.set_signature(Layouts::DefaultLayout);
	// camera.jitter for the unjitter, camera/prevCamera for sky reprojection.
	context.graph->set_slot(SlotID::FrameInfo, compute);

	HAL::Texture2DView& current = *data.BloomCurrent;
	HAL::Texture2DView& taa     = *data.BloomTAA;
	HAL::Texture2DView& history = *data.BloomTAAHistory;

	reset_exposure_if_new(data, context);
	bloom_level0(compute, *data.ResultTexture, current, data.ExposureState->structured_buffer, true);

	const uint64_t frame = context.graph->get_context<TimeInfo>().frame;
	const bool reset = !g_s.temporal
		|| g_last_temporal_frame + 1 != frame
		|| g_last_temporal_size != taa.get_size();
	g_last_temporal_frame = frame;
	g_last_temporal_size  = taa.get_size();

	{
		PROFILE(L"bloom_temporal");
		compute.set_pipeline<PSOS::Post::BloomTemporal>();

		Slots::Post::BloomTemporal params;
		params.GetCurrent()        = current.texture_2d;
		params.GetHistory()        = history.texture_2d;
		params.GetDepth()          = data.GBuffer_Depth->texture_2d;
		params.GetMotion()         = data.GBuffer_Speed->texture_2d;
		params.GetTarget()         = taa.rw_texture_2d;
		params.GetHistory_weight() = g_s.temporal_weight;
		params.GetReset()          = reset ? 1u : 0u;
		compute.set(params);
		compute.dispatch(taa.get_size(), ivec2{ 8, 8 });
	}
	{
		PROFILE(L"bloom_history_copy");
		compute.set_pipeline<PSOS::Post::BloomCopy>();

		Slots::Post::BloomCopy params;
		params.GetSource() = taa.texture_2d;
		params.GetTarget() = history.rw_texture_2d;
		compute.set(params);
		compute.dispatch(history.get_size(), ivec2{ 8, 8 });
	}
}

void PassDefault<Passes::Post::BloomProcess>::render(Passes::Post::BloomProcess::Context& data, FrameContext& context)
{
	g_s = bloom_settings();
	auto& compute = context.get_list()->get_compute();
	compute.set_signature(Layouts::DefaultLayout);
	// BloomDownsample declares FrameInfo (level 0's unjitter); levels 1+ never
	// read it, but the PSO's slot check can't know that.
	context.graph->set_slot(SlotID::FrameInfo, compute);
	bloom_process(data, context);
}

void PassDefault<Passes::Post::BloomBuildPost>::render(Passes::Post::BloomBuildPost::Context& data, FrameContext& context)
{
	g_s = bloom_settings();
	auto& compute = context.get_list()->get_compute();
	compute.set_signature(Layouts::DefaultLayout);
	context.graph->set_slot(SlotID::FrameInfo, compute);

	reset_exposure_if_new(data, context);
	bloom_level0(compute, *data.ResultTexture, *data.BloomTAA, data.ExposureState->structured_buffer, false);
	bloom_process(data, context);
}

void PassDefault<Passes::Post::BloomComposite>::render(Passes::Post::BloomComposite::Context& data, FrameContext& context)
{
	g_s = bloom_settings();
	PROFILE(L"bloom_composite");

	auto& compute = context.get_list()->get_compute();
	auto& list    = context.get_list();
	compute.set_signature(Layouts::DefaultLayout);
	compute.set_pipeline<PSOS::Post::BloomComposite>();

	HAL::Texture2DView& up = *data.BloomUp;
	const LensFlareCompositeSettings flare = lens_flare_composite_settings();

	Slots::Post::BloomComposite params;
	params.GetScene()            = data.ResultTexture->texture_2d;
	params.GetBloom()            = up.create_mip(0, *list).texture_2d;
	params.GetTarget()           = data.ResultTextureNew->rw_texture_2d;
	params.GetBloom_texel()      = texel_of(up.get_size());
	params.GetRadius()           = g_s.radius;
	params.GetAdditive()         = (Post::BloomMode(g_s.mode) == Post::BloomMode::Sum || g_s.threshold > 0.0f) ? 1u : 0u;
	params.GetIntensity()        = g_s.intensity;
	switch (Post::BloomMode(g_s.mode))
	{
	case Post::BloomMode::Sum:     params.GetBloom_scale() = 1.0f / c_sum_reference_levels; break;
	// BloomUp has one level per bloom level (level 0 included), so its mip
	// count bounds the chain the same way BloomDown's + 1 does in processing.
	case Post::BloomMode::Average: params.GetBloom_scale() = 1.0f / float(std::min<uint>(uint(std::max(int(g_s.levels), 2)), up.get_mip_count())); break;
	default:                       params.GetBloom_scale() = 1.0f; break;
	}
	params.GetFlare_ghosts()     = data.FlareGhosts->texture_2d;
	params.GetFlare_streaks()    = data.FlareStreaks->texture_2d;
	params.GetUse_ghosts()       = flare.ghosts ? 1u : 0u;
	params.GetUse_streaks()      = flare.streaks ? 1u : 0u;
	params.GetStreak_intensity() = flare.streak_intensity;
	compute.set(params);
	compute.dispatch(data.ResultTextureNew->get_size(), ivec2{ 8, 8 });
}
