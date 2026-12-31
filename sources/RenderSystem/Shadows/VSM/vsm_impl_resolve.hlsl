#include "vsm_impl.hlsl"

// Non-penumbra fallback (VSM.ixx's use_vsm_penumbra toggle off) -- fixed
// single-tap-per-corner 3x3 hardware-PCF, no blocker search/blur/denoiser at
// all. Also used by VoxelGI's Lighting pass (voxel_lighting.hlsl's
// get_shadow(), via the lean VSMShadowLookup payload -- see that struct's
// own comment, vsm.prism), which runs before VSM_ShadowResolve/VSM_Combine in
// the frame (main_pipeline.prism's MainPipeline ordering) and so has no other shadow
// signal available yet. When penumbra is ON, VSM_Combine (VSM.hlsl's
// combine_result, the only other caller) doesn't run at all -- stage 3
// (VSM_ShadowResolve) does its own per-pixel resolve instead, denoised by
// NRD_SIGMA_Execute (see vsm_shadow_resolve.hlsl).
float get_shadow_vsm_simple(VSMConstants c, VSMLighting lighting, float3 wpos, float3 normal, float3 light_dir)
{
	// Normal-offset bias (see vsm_normal_offset_pos's own comment) needs a
	// texel-size estimate, which needs a resolved level -- cheap first pass
	// on the TRUE position just to size the offset, then wpos is reassigned
	// and EVERYTHING below (level/slot resolution included) uses the offset
	// position consistently. Offsetting only the final compare while
	// resolving level/slot from the true position let the offset walk into
	// a neighboring page's territory while still sampling the original
	// page's camera -- a real light leak, not a fixed one.
	{
		float2 probe_pos_ls = mul(c.GetLight_view(), float4(wpos, 1)).xy;
		int probe_level = get_vsm_level(c, probe_pos_ls);
		if (probe_level < 0)
			return 1.0;
		float probe_texel_world_size = c.GetLevel_info(probe_level).z / c.GetPage_size();
		wpos = vsm_normal_offset_pos(wpos, normal, light_dir, probe_texel_world_size);
	}

	float2 pos_ls = mul(c.GetLight_view(), float4(wpos, 1)).xy;
	int level = get_vsm_level(c, pos_ls);
	if (level < 0)
		return 1.0;

	int resolved_level = level;
	uint slot = get_vsm_slot(c, lighting.GetPage_table(), pos_ls, level, resolved_level);
	if (slot == VSM_INVALID_SLOT)
		return 1.0;
	level = resolved_level;

	Camera page_cam = lighting.GetPage_cameras()[slot];
	float4 pos_l = mul(page_cam.GetViewProj(), float4(wpos, 1));
	float2 light_tc = pos_l.xy * float2(0.5, -0.5) + float2(0.5, 0.5);

	if (pos_l.z < 0 || pos_l.z > 1 || any(light_tc < 0) || any(light_tc > 1))
		return 1.0;

	// See vsm_depth_bias_ndc's own comment (VSM_impl.hlsl) -- closes light
	// leaks near contact shadows/grazing geometry. Replaces the old flat
	// `pos_l.z * 0.9999` (a pure floating-point-exactness epsilon, not a
	// real geometric bias). Applied on top of the normal offset above, not
	// instead of it.
	float texel_world_size = c.GetLevel_info(level).z / c.GetPage_size();
	float4 vsm_depth_range_p0 = mul(page_cam.GetInvProj(), float4(0, 0, 0, 1));
	float4 vsm_depth_range_p1 = mul(page_cam.GetInvProj(), float4(0, 0, 1, 1));
	float depth_range = abs(vsm_depth_range_p1.z / vsm_depth_range_p1.w - vsm_depth_range_p0.z / vsm_depth_range_p0.w);
	float biased_z = saturate(pos_l.z - vsm_depth_bias_ndc(normal, light_dir, texel_world_size, depth_range));

	// Still averaged over a 3x3 grid of manually offset taps (Texture2DArray
	// has no SampleCmp overload taking a raw texel offset the way SampleLevel
	// does, so int2 offset here comes from re-deriving the UV per tap rather
	// than an offset param) -- four-tap hardware PCF per sample point, times
	// nine sample points, for a wider soft edge than a single hardware-PCF
	// tap alone would give.
	float2 texel_size = 1.0 / float2(c.GetPage_size(), c.GetPage_size());
	float shadow = 0;
	[unroll]
	for (int oy = -1; oy <= 1; oy++)
	{
		[unroll]
		for (int ox = -1; ox <= 1; ox++)
		{
			float2 tc = light_tc + float2(ox, oy) * texel_size;
			shadow += lighting.GetVsm_atlas().SampleCmpLevelZero(vsmShadowSampler, float3(tc, (float)slot), biased_z);
		}
	}
	return shadow / 9.0;
}

// Debug: raw sampled atlas depth at the page this world pos maps to (0 if
// out of range). Reversed-Z, clear=0 -- if this is 0 everywhere, nothing was
// ever rasterized into the atlas at that page; a real surface written there
// will read as a small-to-large positive value depending on distance from
// the light.
float get_vsm_debug_raw_depth(VSMConstants c, VSMLighting lighting, float3 wpos)
{
	float2 pos_ls = mul(c.GetLight_view(), float4(wpos, 1)).xy;
	int level = get_vsm_level(c, pos_ls);
	if (level < 0)
		return 0;

	// Unused here (this debug helper never looks anything up by level after
	// resolving slot) -- required by get_vsm_slot's signature regardless.
	int unused_resolved_level = level;
	uint slot = get_vsm_slot(c, lighting.GetPage_table(), pos_ls, level, unused_resolved_level);
	if (slot == VSM_INVALID_SLOT)
		return 0;

	Camera page_cam = lighting.GetPage_cameras()[slot];
	float4 pos_l = mul(page_cam.GetViewProj(), float4(wpos, 1));
	pos_l /= pos_l.w;
	float2 light_tc = pos_l.xy * float2(0.5, -0.5) + float2(0.5, 0.5);

	return lighting.GetVsm_atlas().SampleLevel(pointClampSampler, float3(light_tc, (float)slot), 0);
}

// Debug heatmap: one flat color per clipmap level, for visually confirming
// page/level coverage (Phase 1a "done" criterion).
float3 get_vsm_debug_color(VSMConstants c, float3 wpos)
{
	float2 pos_ls = mul(c.GetLight_view(), float4(wpos, 1)).xy;
	int level = get_vsm_level(c, pos_ls);
	if (level < 0)
		return float3(0, 0, 0);

	static const float3 palette[8] = {
		float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1), float3(1, 1, 0),
		float3(0, 1, 1), float3(1, 0, 1), float3(1, 0.5, 0), float3(0.5, 0, 1)
	};
	return palette[level % 8];
}

// Debug view: same one-flat-color-per-level palette as get_vsm_debug_color
// above, but ALSO darkened on a checkerboard by (page_x + page_y) parity
// within that level -- makes page seams visible as a brightness step, not
// just level boundaries. Built to check whether a visual artifact (e.g. a
// thin line inside an otherwise-uniformly-classified Hi-Z region) actually
// lines up with a real page/level boundary.
float3 get_vsm_debug_page_grid_color(VSMConstants c, float3 wpos)
{
	float2 pos_ls = mul(c.GetLight_view(), float4(wpos, 1)).xy;
	int level = get_vsm_level(c, pos_ls);
	if (level < 0)
		return float3(0, 0, 0);

	float4 info = c.GetLevel_info(level);
	int2 page = int2(floor((pos_ls - info.xy) / max(info.z, 0.0001)));

	static const float3 palette[8] = {
		float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1), float3(1, 1, 0),
		float3(0, 1, 1), float3(1, 0, 1), float3(1, 0.5, 0), float3(0.5, 0, 1)
	};
	bool checker = ((page.x + page.y) & 1) != 0;
	return palette[level % 8] * (checker ? 0.5 : 1.0);
}
