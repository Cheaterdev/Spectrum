module Graphics:VSM;

import :VSM;
import :BRDF;
import :EngineAssets;
import :FrameGraphContext;
import :QuantaSplat;
import :QuantaResidency;

import HAL;

import :Materials.UniversalMaterial;
import :SceneFrameRenderer;

// Bend Studio's CPU-side dispatch-list builder for its screen-space shadow
// march -- pure, stateless math, reused as-is (same header PassDefaults.cpp's
// RTXShadow already includes unmodified, same "#include after the imports it
// needs, no global module fragment" shape). VSM_ScreenSpaceShadow's own GPU
// shader is a deliberately separate copy, not shared -- see its own comment
// in vsm.prism.
#include "../../FrameGraph/bend_sss_cpu.h"

using namespace FrameGraph;
using namespace HAL;

float3 VSM::get_position()
{
	pos_mutex.lock();
	auto p = position;
	pos_mutex.unlock();
	return p;
}

void VSM::set_position(float3 p)
{
	pos_mutex.lock();
	bool changed = position.x != p.x || position.y != p.y || position.z != p.z;
	position = p;
	if (changed)
		light_change_pending.fill(true);
	pos_mutex.unlock();
}

namespace
{
	// Shared by every page's render() and by combine(): the rotation-only
	// light-space view used purely to classify "which page/level is this
	// world position in", built the same way PSSM builds its shadow camera.
	Camera make_light_view_camera(float3 position)
	{
		Camera light_cam;
		light_cam.set_projection_params(0, 1, 0, 1, 1, 1000);
		light_cam.position = position;
		light_cam.up = (float3(0.01, 1, 0.023)).normalize();
		light_cam.update();
		return light_cam;
	}

	// Phase 5.15: flat per-frame collections renderpages_render's process
	// phase fills before executing each GPU-command type in its own pass
	// (see there). File-scope, not local-to-the-lambda: a local class type
	// used as a std::vector element passed through a cross-module template
	// (CopyContext::update<T>, defined in HAL) hit real deduction failures
	// under this toolset's C++20 modules implementation -- file scope sidesteps
	// it and matches this file's own existing convention for shared helpers.
	struct PageCameraUpdate { int slot; Camera cam; };
	struct RowUpdate { int level; std::vector<uint32_t> row; };

	// Cutout draws skipped for a material PSO variant not created yet. Process-wide: with several VSM instances,
	// only the first to plan after a creation redraws its pages.
	PSOSkipRecord& material_variant_skips()
	{
		static PSOSkipRecord record;
		return record;
	}
}

void VSM::attach_scene(std::shared_ptr<Scene> scene)
{
	// Per-page invalidation (Phase 2): map a touched object's world AABB to
	// the (level, page) bits it overlaps, via the same light-view-space
	// projection/clamp math VSMClipmap already uses for page selection --
	// world_to_page's edge-clamp means an object slightly outside a coarse
	// level's grid still marks that level's nearest edge page (conservative,
	// not a correctness bug).
	tracker.attach(scene,
	[this](SceneObject* object)
	{
		// on_element_add: object->get_min()/get_max() aren't reliably valid
		// yet here. on_add() (SceneObject.cpp) fires this event immediately
		// on insertion, before update_transforms() has necessarily run for
		// the new object -- occluder::min/max are cached fields only ever
		// set by apply_transform(), which update_transforms() only calls
		// when its own change-detection fires. Worse,
		// MeshAssetInstance::update_transforms() gates its entire bounds
		// computation (and the on_moved firing that would otherwise
		// self-correct this) behind `res || need_update_mats`, and
		// need_update_mats starts false -- so a freshly added object whose
		// very first computed transform happens not to trip that check
		// never gets a correcting on_moved at all. Rather than trust a
		// possibly-default (0,0,0) AABB, just mark every currently-active
		// level fully dirty -- object adds are rare, not a per-frame cost.
		PROFILE(L"vsm_on_element_add");
		for (int level = 0; level < VSM::max_levels; level++)
			if (level_initialized[level])
				tracker.mark_level_full(level);
	},
	[this](SceneObject* object)
	{
		vec3 wmin = object->get_min();
		vec3 wmax = object->get_max();

		auto mark_bounds = [this](vec3 mn, vec3 mx) { mark_world_bounds(mn, mx); };

		mark_bounds(wmin, wmax);

		// A fast-moving object can clear a page's footprint entirely between
		// two on_moved events -- only marking its CURRENT bounds then leaves
		// the page it just LEFT never invalidated, so that page's cached
		// content keeps showing the object's shadow at its old position
		// forever (nothing else will ever redraw that page). Track each
		// object's last-marked world bounds and also mark those on a change,
		// so the vacated page gets a redraw too.
		std::lock_guard<std::mutex> g(bounds_mutex);
		auto it = last_marked_bounds.find(object);
		if (it != last_marked_bounds.end() && (it->second.first != wmin || it->second.second != wmax))
			mark_bounds(it->second.first, it->second.second);
		last_marked_bounds[object] = { wmin, wmax };
	});
}

// Marks the (level, page) bits a world AABB overlaps, in every level that has rendered.
void VSM::mark_world_bounds(vec3 mn, vec3 mx)
{
	Camera light_view_cam = make_light_view_camera(get_position());
	box bounds_ls = light_view_cam.get_points(mn, mx).get_bounds_in(light_view_cam.get_view());
	float2 ls_min(bounds_ls.left, bounds_ls.top);
	float2 ls_max(bounds_ls.right, bounds_ls.bottom);

	for (int level = 0; level < VSM::max_levels; level++)
	{
		// A level that hasn't rendered yet has no meaningful
		// cached_origin -- it'll get a full-mask render (recentered)
		// the first time it does run, so there's nothing useful to
		// mark here yet. Also true of any level currently outside
		// [active_min, active_max] -- plan_frame() never planned it.
		if (!level_initialized[level])
			continue;

		ivec2 p0 = page_table.clipmap.world_to_page(level, ls_min, cached_origin[level]);
		ivec2 p1 = page_table.clipmap.world_to_page(level, ls_max, cached_origin[level]);

		uint32_t mask = 0;
		for (int py = p0.y; py <= p1.y; py++)
			for (int px = p0.x; px <= p1.x; px++)
				mask |= 1u << (py * page_table.clipmap.pages_per_level + px);

		tracker.mark_pages(level, mask);
	}
}

// A Quanta mesh's shadow depends on which of its pages are resident, so a page cached with an older cut is stale
// once the streamer shows or hides one of them.
void VSM::invalidate_quanta_cuts(Scene& scene)
{
	std::unordered_map<const void*, uint32_t> seen;
	for (MeshAssetInstance* instance : scene.mesh_objects)
	{
		uint32_t generation = 0;
		for (auto& resident : instance->quanta_residents)
			if (resident)
				generation += resident->cut_generation();

		auto it = quanta_cut_generations.find(instance);
		if (it == quanta_cut_generations.end() || it->second != generation)
			mark_world_bounds(instance->get_min(), instance->get_max());
		seen[instance] = generation;
	}
	quanta_cut_generations = std::move(seen);
}

void VSM::build_atlas_views()
{
	std::call_once(atlas_views_once, [this]
	{
		auto& storage = RenderSystem::get().get_device().get_static_gpu_data();
		int physical_slots = page_table.physical_page_count;

		atlas_slot_views.resize(physical_slots);
		for (int slot = 0; slot < physical_slots; slot++)
			atlas_slot_views[slot] = HAL::Texture2DView(vsm_atlas_tex->resource, storage,
				HAL::TextureViewDesc{ 0, 1, (uint)slot, 1 });

		atlas_array_view = HAL::Texture2DView(vsm_atlas_tex->resource, storage,
			HAL::TextureViewDesc{ 0, 1, 0, (uint)physical_slots });
	});
}

void VSM::build_page_hiz_views(Passes::Shadows::VSM::VSM_HiZRebuild::Context& data, int pyramid_mip_count)
{
	std::call_once(page_hiz_views_once, [this, &data, pyramid_mip_count]
	{
		auto& storage = RenderSystem::get().get_device().get_static_gpu_data();

		page_hiz_mip_array_views.resize(pyramid_mip_count);
		for (int mip = 0; mip < pyramid_mip_count; mip++)
			page_hiz_mip_array_views[mip] = data.VSM_PageHiZ->create_mip(mip, storage);
	});
}

void VSM::update_frame(FrameGraph::Graph& graph)
{
	// One write per frame instead of the three that used to sit inside
	// m_shadowresolve_setup/m_combine_setup/m_debugoverlay_setup: those
	// mirrored the same values from whichever of the three happened to run
	// first, which only worked while no OTHER pass's enable decision read them.
	// Now every VSM pass's generated setup does, and nothing orders one pass's
	// setup before another's.
	auto& sel = graph.get_context<Table::Shadows::VSM::VSMSelectors>();
	sel.supported              = enabled;
	sel.use_vsm_penumbra       = use_vsm_penumbra;
	sel.use_vsm_contact_shadow = use_vsm_contact_shadow;
	sel.vsm_debug_view         = vsm_debug_view;
}

// The five indirect-dispatch argument buffers the penumbra path consumes.
// Allocated once, up front: this used to be a lazy null-check inside
// VSM_BlockerClassify's setup, which meant an execute_and_wait() on the upload
// queue in the middle of graph setup on the first penumbra frame.
void VSM::init_penumbra_dispatch_buffers()
{
	if (lit_tiles_dispatch.resource) return;

	auto& device = RenderSystem::get().get_device();
	lit_tiles_dispatch           = HAL::StructuredBufferView<DispatchArguments>(device, 1);
	dark_tiles_dispatch          = HAL::StructuredBufferView<DispatchArguments>(device, 1);
	search_tiles_dispatch        = HAL::StructuredBufferView<DispatchArguments>(device, 1);
	confirmed_lit_tiles_dispatch = HAL::StructuredBufferView<DispatchArguments>(device, 1);
	blur_tiles_dispatch          = HAL::StructuredBufferView<DispatchArguments>(device, 1);

	DispatchArguments init{ 0, 1, 1 };
	auto upload = device.get_upload_list();
	upload->get_copy().update(lit_tiles_dispatch, 0, std::span{ &init, 1 });
	upload->get_copy().update(dark_tiles_dispatch, 0, std::span{ &init, 1 });
	upload->get_copy().update(search_tiles_dispatch, 0, std::span{ &init, 1 });
	upload->get_copy().update(confirmed_lit_tiles_dispatch, 0, std::span{ &init, 1 });
	upload->get_copy().update(blur_tiles_dispatch, 0, std::span{ &init, 1 });
	upload->execute_and_wait();
}

bool VSM::atlas_resident()
{
	return !RenderSystem::get().get_device().is_tiled_depth_supported();
}

void VSM::pass_data(FrameGraph::TaskBuilder& builder)
{
	if (!vsm_atlas_tex)
	{
		// Sparse: max_physical_slots slices reserved, only the slots the page table hands out get memory. Without
		// sparse depth textures the atlas is an ordinary texture holding exactly the pages the table can hand out.
		const bool resident = atlas_resident();
		const uint slices = resident ? (uint)page_table.physical_page_count : (uint)max_physical_slots;
		HAL::ResFlags flags = HAL::ResFlags::DepthStencil | HAL::ResFlags::ShaderResource;
		if (!resident)
			flags = flags | HAL::ResFlags::Virtual;
		vsm_atlas_tex.reset(new HAL::Texture(RenderSystem::get().get_device(), HAL::ResourceDesc::tex2d(HAL::Format::R32_TYPELESS, uint2(page_table.page_size, page_table.page_size), slices, 1, flags)));
	}
	builder.pass_texture(FrameGraph::ResourceID::VSM_Atlas, vsm_atlas_tex->resource);
}

void VSM::fill_shadow_lookup_constants(Table::Shadows::VSM::VSMShadowLookup& out, float3 cam_world_pos) const
{
	out.GetActive_min()      = active_min;
	out.GetActive_max()      = active_max;
	out.GetPage_size()       = page_table.page_size;
	out.GetPages_per_level() = page_table.clipmap.pages_per_level;

	Camera light_cam = make_light_view_camera(frame_light_pos);
	out.GetLight_view() = light_cam.get_view();

	float2 cam_pos_ls = (float4(cam_world_pos, 1) * light_cam.get_view()).xy;
	for (int level = 0; level < page_table.clipmap.level_count; level++)
	{
		float2 origin = page_table.clipmap.grid_origin(level, cam_pos_ls);
		out.GetLevel_info()[level] = float4(origin.x, origin.y, page_table.clipmap.page_world_size(level), 0.0f);
	}
}

void VSM::plan_frame(FrameGraph::Graph& graph)
{
	// Propagates into RTXShadow::render (PassDefaults.cpp) via the RTX
	// singleton -- see debug_full_reference_shadow's own comment in RTX.ixx
	// for why it lives there instead of a VSM-local flag. Set unconditionally
	// here, before either of this function's own early-returns below, since
	// this must keep updating every frame regardless of debug mode or
	// whether VSM_Combine itself runs this frame -- VSM_Combine no longer
	// runs at all when use_vsm_penumbra is on (see its own PassNode comment
	// in vsm.prism), which used to be the only place this was set.
	if (RenderSystem::get().get_device().is_rtx_supported())
		RTX::get().debug_full_reference_shadow = (vsm_debug_view == Shadows::VSM::VSMDebugView::RtxReference);

	// Single-threaded, once per frame, strictly before any level's render()
	// is dispatched (see the LevelPlan comment in VSM.ixx for why this has
	// to live here and not in m_level_render).
	auto& sceneinfo = graph.get_context<SceneInfo>();
	auto& caminfo   = graph.get_context<CameraInfo>();
	auto  cam       = caminfo.cam;
	auto  scene     = sceneinfo.scene;
	if (!scene)
		return;

	// No early return for non-Final debug views: VoxelGI's Lighting pass
	// need()s VSM_Atlas/PageTable/PageCameras in every DebugMode, so
	// VSM_RenderPages is never culled there, and freezing planning here left it
	// rendering stale plans (the VoxelTrace-mode freeze). If the old
	// pages-evicted-on-return-to-Final bug comes back, that early return is
	// what it guarded against.

	// Re-enabling after a period with the pyramid un-rebuilt: any page
	// redrawn while disabled has stale Hi-Z content that no longer matches
	// its current atlas depth. Force the same full-level invalidation a
	// light move already causes, so every resident page gets a real
	// rebuild before anything trusts its pyramid again.
	if (hiz_culling_enabled && !hiz_culling_enabled_prev)
		light_change_pending.fill(true);
	hiz_culling_enabled_prev = hiz_culling_enabled;

	// A cutout material skipped while its PSO variant was being created: once one has been created, redraw the
	// rendered levels the way an added object does (its bounds are not known here).
	if (material_variant_skips().take_redo())
	{
		PROFILE(L"vsm_material_variant_redo");
		for (int level = 0; level < VSM::max_levels; level++)
			if (level_initialized[level])
				tracker.mark_level_full(level);
	}

	// The gather and the draw passes of this frame both follow this, so it is read once. Switching it, or the
	// error it stops at, changes what every cached page holds: redraw them all.
	{
		const bool quanta = Quanta::draw_enabled() && RenderSystem::get().get_device().is_mesh_shader_supported();
		const float lod_px = quanta ? Quanta::shadow_lod_pixels() : 0.0f;
		if (quanta != frame_quanta || lod_px != frame_quanta_lod_px)
		{
			light_change_pending.fill(true);
			quanta_cut_generations.clear();
		}
		frame_quanta = quanta;
		frame_quanta_lod_px = lod_px;
		if (frame_quanta)
			invalidate_quanta_cuts(*scene);
	}

	float3 current_light_pos = get_position();
	frame_light_pos = current_light_pos;
	Camera light_view_cam = make_light_view_camera(current_light_pos);
	float2 cam_pos_ls = (float4(cam->position, 1) * light_view_cam.get_view()).xy;

	auto min = scene->get_min();
	auto max = scene->get_max();
	auto points_all = cam->get_points(min, max);
	auto bounds_all = points_all.get_bounds_in(light_view_cam.get_view());

	// Z range overridden with fixed constants (see VSM_LIGHT_Z_NEAR/FAR's
	// own comment) -- NOT derived from the scene at all, so it can't drift
	// frame to frame or need changing if a bigger scene loads later. XY
	// (left/right/top/bottom) stays the real per-frame value from above --
	// that's about which pages are currently needed, not about Z
	// comparability, and SHOULD track the live scene.
	bounds_all.znear = vsm_light_z_near;
	bounds_all.zfar  = vsm_light_z_far;

	uint64_t tick = ++frame_id;

	const int pages_side      = page_table.clipmap.pages_per_level;
	const int pages_per_level = pages_side * pages_side;
	uint32_t  all_pages_mask  = (1u << pages_per_level) - 1;

	// Phase 5.7: compute this frame's active window first, then plan exactly
	// the levels inside it -- one uniform loop, no more separate adaptive/
	// regular passes. Finest-active-first: acquire_slot_with_priority only
	// ever steals from a level STRICTLY coarser than the requester, so
	// processing in this order means a fine level always gets first pick of
	// whatever's free this frame, and can reclaim an already-resident
	// coarser page if it has to -- never the other way around.
	update_active_window(cam->z_far);
	for (int level = active_min; level <= active_max; level++)
		plan_level(level, cam_pos_ls, bounds_all, tick, pages_side, pages_per_level, all_pages_mask);
	for (int level = 0; level < VSM::max_levels; level++)
		if (level < active_min || level > active_max)
			level_plans[level].valid = false;
}

void VSM::update_active_window(float z_far)
{
	float measured = std::bit_cast<float>(measured_texel_size_bits.load(std::memory_order_relaxed));

	// active_max: correctness floor, driven purely by z_far (CPU-only,
	// zero-latency, can never under-cover based on what happened to be
	// visible in the depth-analysis sample region this/last frame).
	// radius(level) = 2 * base_page_world_size * 2^(level - level_zero_slot)
	// -- smallest level whose radius covers z_far.
	float base = page_table.clipmap.base_page_world_size;
	int   zero = page_table.clipmap.level_zero_slot;
	int required_max = zero + (int)std::ceil(std::log2(std::max(z_far, 1.0f) / (2.0f * base)));
	required_max = std::clamp(required_max, zero, VSM::max_levels - 1);

	// active_min: quality knob, driven by the depth-analysis MIN-texel
	// signal (same readback Phase 5.6 already built) -- finest level whose
	// texel density is still <= measured. No valid measurement (FLT_MAX)
	// clamps naturally to level_zero_slot: no gratuitous fine levels
	// without evidence there's anything nearby to resolve.
	int required_min = zero;
	if (measured < std::numeric_limits<float>::max() * 0.5f && measured > 0.0f)
		required_min = zero + (int)std::floor(std::log2(measured * (float)page_table.page_size / base));
	required_min = std::clamp(required_min, 0, zero);

	// Instant grow, debounced shrink -- both bounds. "Grow" for active_max
	// means numerically larger (more coverage); "grow" for active_min means
	// numerically smaller (more/finer detail).
	if (required_max > active_max) { active_max = required_max; max_shrink_run = 0; }
	else if (required_max < active_max) { if (++max_shrink_run >= shrink_frames) { active_max = required_max; max_shrink_run = 0; } }
	else max_shrink_run = 0;

	if (required_min < active_min) { active_min = required_min; min_shrink_run = 0; }
	else if (required_min > active_min) { if (++min_shrink_run >= shrink_frames) { active_min = required_min; min_shrink_run = 0; } }
	else min_shrink_run = 0;

	// Active-window diagnostic: whether the computed window tracks
	// z_far/measured sensibly. Throttled to every 120 frames.
	{
		static uint64_t diag_frame = 0;
		if ((diag_frame++ % 120) == 0)
		{
			Log::get() << (std::string("VSM active window diag: measured=") + std::to_string(measured)
				+ " z_far=" + std::to_string(z_far)
				+ " active_min=" + std::to_string(active_min)
				+ " active_max=" + std::to_string(active_max)
				+ " required_min=" + std::to_string(required_min)
				+ " required_max=" + std::to_string(required_max)) << Log::endl;
		}
	}

}

void VSM::plan_level(int level, float2 cam_pos_ls, const box& bounds_all, uint64_t tick,
                      int pages_side, int pages_per_level, uint32_t all_pages_mask)
{
	LevelPlan plan;
	plan.origin     = page_table.clipmap.grid_origin(level, cam_pos_ls);
	plan.bounds_all = bounds_all;
	plan.valid      = true;

	// Recentered = this level's local page indices now mean a different
	// world region than they did last frame -- the indirection ROW must
	// be rewritten either way (it's indexed by local position), even on
	// frames where every page it now points to happens to already be
	// cached. Also true, correctly, the first frame an adaptive tier
	// activates (level_initialized[level] is still false then).
	bool recentered = !level_initialized[level] || plan.origin.x != cached_origin[level].x || plan.origin.y != cached_origin[level].y;

	// Read-and-clear this level's sticky flag (see VSM.ixx).
	pos_mutex.lock();
	bool light_moved = light_change_pending[level];
	light_change_pending[level] = false;
	pos_mutex.unlock();

	// Combine this frame's freshly-marked dirty pages with whatever's still
	// pending from an earlier frame because it wasn't resident yet (see the
	// pending_scene_mask member comment in VSM.ixx).
	uint32_t scene_mask = (tracker.take_dirty(level) & all_pages_mask) | pending_scene_mask[level];

	// A page that has scrolled entirely off this level's grid (recenter
	// moved past it) isn't covered by any local cell below any more, so
	// the per-cell "not needed" evict never gets a chance to see it --
	// left alone it's a permanent orphan for level 0 specifically
	// (nothing is finer, so nothing can ever steal it back). Sweep it
	// here, every frame, before this level tries to allocate anything;
	// harmless no-op when nothing actually left the grid.
	{
		ivec2 grid_min = page_table.clipmap.abs_page(level, ivec2(0, 0), plan.origin);
		ivec2 grid_max = grid_min + ivec2(pages_side, pages_side);
		page_table.evict_outside_range(level, grid_min, grid_max);
	}

	// Resolve every local cell's physical slot by page IDENTITY (level +
	// abs_page), not by local position -- a page that stays in view
	// keeps its slot and its rendered content across a recenter.
	//
	// Residency culling: a page whose light-space footprint misses
	// bounds_all (the camera-frustum-clipped scene) can't be
	// contributing to anything the camera sees right now -- skip
	// allocating it, freeing budget for pages that matter. Conservative
	// (bounds_all is an AABB, a superset of the true frustum), never a
	// hole.
	uint32_t newly_allocated_mask = 0;
	for (int local = 0; local < pages_per_level; local++)
	{
		ivec2 page      = ivec2(local % pages_side, local / pages_side);
		float2 page_min = page_table.clipmap.page_min(level, page, plan.origin);
		float2 page_max = page_min + float2(page_table.clipmap.page_world_size(level));
		ivec2 abs_page  = page_table.clipmap.abs_page(level, page, plan.origin);

		bool needed = page_max.x >= bounds_all.left && page_min.x <= bounds_all.right
		           && page_max.y >= bounds_all.top  && page_min.y <= bounds_all.bottom;

		if (!needed)
		{
			plan.slots[local] = (int)vsm_invalid_slot;
			// The allocator's reclaim path: a page the camera has
			// panned away from gives its slot back so it's available
			// for whatever's actually needed this frame. Safe to do
			// unconditionally (not just when scene-dirty) because this
			// whole pass is single-threaded -- nothing else is touching
			// the allocator right now.
			page_table.evict_page(level, abs_page);
			continue;
		}

		auto alloc = page_table.allocate_or_touch(level, abs_page, tick);
		plan.slots[local] = (int)alloc.slot;

		if (alloc.slot != vsm_invalid_slot)
			plan.resident_mask |= (1u << local);

		if (alloc.newly_allocated)
		{
			newly_allocated_mask |= (1u << local);
			allocation_exhausted.store(false, std::memory_order_relaxed);
		}
		else if (alloc.slot == vsm_invalid_slot)
		{
			// Pool exhausted AND nothing coarser than this level to
			// steal from either. Log the start of an episode, then only
			// a periodic reminder while it persists, not once per
			// failed cell per frame.
			uint64_t failed = total_failed_allocations.fetch_add(1, std::memory_order_relaxed) + 1;
			bool was_exhausted = allocation_exhausted.exchange(true, std::memory_order_relaxed);
			if (!was_exhausted || (failed % 300 == 0))
			{
				Log::get() << (std::string("VSM: page pool exhausted (physical_page_count=")
					+ std::to_string(page_table.physical_page_count) + "), level=" + std::to_string(level)
					+ ", total failed allocations=" + std::to_string(failed)
					+ " -- affected pages fall back to a coarser level") << Log::endl;
			}
		}
	}

	// A bit for a page that isn't resident THIS frame (not needed yet, or
	// needed but the pool was exhausted) would otherwise be lost forever --
	// nothing else ever re-marks it, since newly_allocated_mask only fires
	// the frame an allocation actually succeeds, not retroactively for a
	// scene-change that happened while the page was unavailable. Keep it in
	// pending_scene_mask instead of routing it back through
	// VSMInvalidationTracker (see that member's comment in VSM.ixx).
	pending_scene_mask[level] = scene_mask & ~plan.resident_mask;

	// newly_allocated/light_moved invalidate that specific page (not the
	// whole level -- a page whose slot/content survived the recenter
	// needs neither); scene_mask adds whatever VSMInvalidationTracker
	// actually marked. Masked to resident_mask: a page with no valid
	// slot this frame -- not needed, or needed but the pool was
	// exhausted -- is never drawn into a slot it doesn't have.
	plan.dirty_mask          = (newly_allocated_mask | scene_mask | (light_moved ? all_pages_mask : 0u)) & plan.resident_mask;
	// A newly-allocated slot has no Hi-Z history; light_moved makes
	// every resident page's existing pyramid stale too (built under the
	// old light projection). hiz_culling_enabled==false forces every
	// resident page into this state -- the pyramid is never rebuilt for
	// any of them (see renderpages_render), so none ever have valid
	// history to test against.
	plan.skip_occlusion_mask = (newly_allocated_mask | (light_moved || !hiz_culling_enabled ? all_pages_mask : 0u)) & plan.resident_mask;

	// Indirection row is stale if local->slot changed for ANY cell --
	// recenter, a residency flip, or a priority steal reassigning a
	// slot this level was pointing at.
	bool row_changed = recentered;
	for (int local = 0; local < pages_per_level; local++)
	{
		if (cached_slots[level][local] != plan.slots[local])
			row_changed = true;
		cached_slots[level][local] = plan.slots[local];
	}
	plan.row_changed = row_changed;

	level_initialized[level] = true;
	cached_origin[level]     = plan.origin;

	level_plans[level] = plan;
}

VSM::VSM() : VariableContext(L"VSM")
{
	position = float3(200, 400, 200);

	init_penumbra_dispatch_buffers();

	// Phase 5.7: level_count is now just the fixed storage budget (MaxLevels,
	// 26 slots) -- which of those slots are actually planned/rendered each
	// frame is the dynamically-computed [active_min, active_max] window
	// (see update_active_window()), not a compile-time split. level_zero_slot
	// (12) is the fixed index whose size equals base_page_world_size=32;
	// slots below are progressively finer, above progressively coarser (see
	// VSMClipmap::page_world_size) -- geometry outside every active level's
	// grid clamps into an unrelated page (shadows vanishing with distance --
	// see also the out-of-range check in get_shadow_vsm, which returns
	// unshadowed instead of clamp-sampling). active_min/active_max both
	// start at level_zero_slot (VSM.ixx's in-class initializers), matching
	// today's default behavior before any real measurement/z_far arrives.
	page_table.clipmap.level_count = VSM::max_levels;
	page_table.clipmap.level_zero_slot = VSM::level_zero_slot;
	page_table.clipmap.pages_per_level = Constants::Shadows::VSM::VSM_PagesPerLevelSide;
	page_table.clipmap.base_page_world_size = 32.0f;
	// page_size (texels/page) is the resolution lever. The atlas is an array
	// of page_size^2 slices, so the old 16-viewport cap on pages_per_level is
	// gone. physical_page_count no longer needs to cover every level's full
	// grid at once (level_count * pages_per_level^2 = 96 at 6 levels) --
	// residency culling (the `needed` test in m_level_render) keeps most of
	// each coarse level's ring outside the camera's frustum and never allocated.
	// Measured against a large/dense scene, 64 wasn't enough even with
	// culling active (a wide FOV or a lot of visible geometry can still
	// leave demand near or over supply) -- allocate_or_touch now fails
	// closed rather than evicting under pressure (see VSMPageTable), so
	// running out shows as coarser-level fallback, not corruption, but
	// still means less resolution than intended.
	//
	// 256 (raised from 128 -- Phase 5.7): the unified active window can
	// legitimately span more simultaneously-active levels than the old
	// fixed-6-regular-plus-occasional-tier system did -- active_min can sit
	// several levels below level_zero_slot AND active_max still has to
	// reach z_far's coverage floor at the same time, so worst case is
	// (active_max - active_min + 1) levels all wanting up to 16 pages each
	// at once, confirmed via the "VSM: page pool exhausted" log actually
	// firing at the coarse end (levels active_max-3..active_max) under a
	// normal test scene at the old 128 budget. VRAM cost is committed for
	// every slot regardless of use (atlas + Hi-Z pyramid together run
	// ~2.6MB/slot at page_size=512, so 256 ~= 670MB). Push this higher only
	// after checking it's actually still hitting vsm_invalid_slot (a debug
	// counter would be the honest way to know, not currently wired up). A
	// scene that genuinely needs far more resident pages than that wants
	// this backed by a reserved/tiled resource instead (commit memory only
	// for slices actually in use), not just a bigger committed array -- see
	// the class comment on VSM_Atlas's creation below.
	page_table.page_size = Constants::Shadows::VSM::VSM_PageSize;
	page_table.physical_page_count = Constants::Shadows::VSM::VSM_PhysicalPageCount;

	const int pages_side       = page_table.clipmap.pages_per_level;
	const int pages_per_level  = pages_side * pages_side;

	// One Hi-Z pyramid slice per physical page, mip chain down to 1x1.
	// Used to floor at 8x8 (1x1 "wastes dispatches/VRAM for no real
	// occluder benefit") back when this only served occlusion culling.
	// Phase 5.18 Part A's blocker-search classification (VSM_impl_search.
	// hlsl's vsm_search_blocker) needs deeper mips too: its rect_in_page
	// guard already caps the search radius it will ever classify at half
	// the page width (a wider disc always fails that check, at any mip
	// depth), which works out to needing mip index up to log2(page_size)
	// -- i.e. a chain reaching all the way to 1x1 for a 512 page. Stopping
	// at 8x8 left that last stretch (mips 7/8/9) permanently unavailable,
	// which showed up live as classification silently falling back to a
	// mip finer than the coverage guarantee needs -- a missed blocker, a
	// shadow that should exist vanishing. The extra 3 mips are tiny
	// (4x4+2x2+1x1 per slot) so the old VRAM/dispatch-count worry doesn't
	// really apply at this depth.
	int pyramid_mip_count = 1;
	for (int s = page_table.page_size; s > 1; s >>= 1)
		pyramid_mip_count++;

	// ---- Page rendering (Phase 5.8: ONE pass, one exec_indirect() call
	// covering every active+dirty level's every mesh, instead of one
	// Multiple-slot pass per level) ------------------------------------------

	// setup() is fully generated (vsm.prism's own [RunAlways]).

	// setup() is fully generated (vsm.prism's own [RunAlways]).

	// Phase 5.17: the async-compute Hi-Z rebuild pass. need()s VSM_Atlas
	// (read, establishes "runs after VSM_RenderPages' draw") and
	// VSM_PageHiZ (write, for the per-frame rebuild -- VSM_RenderPages
	// still owns create() for the cold-start clear, see its own setup()).
	// VSM_DirtySlots moves here entirely since only this pass's dispatches
	// consume it now.
	// setup() is fully generated (vsm.prism's own [RunAlways]).

	gatherdispatch_render = [this, pages_side, pages_per_level](Passes::Shadows::VSM::VSM_GatherDispatch::Context& data, FrameGraph::FrameContext& context)
	{
		// GPU-driven replacement (Phase 5.12) for the old CPU
		// scene->iterate_meshes() walk -- builds one small per-level info
		// entry per active+dirty level (bounded by level count, same as the
		// VSMPageBatch CBs already compiled per level), uploads it, and
		// dispatches a compute shader that tests every scene mesh's AABB
		// against every entry and Append()s a VSMDispatchCommandData for
		// each overlap. plan_frame() already decided which levels are dirty
		// (level_plans[]) -- this only decides which meshes matter for them.
		auto& command_list = context.get_list();
		auto& compute       = command_list->get_compute();
		compute.set_signature(Layouts::DefaultLayout);

		auto& sceneinfo = context.graph->get_context<SceneInfo>();
		auto  scene     = sceneinfo.scene;

		// Always reset, even if nothing ends up appended this frame --
		// otherwise a stale count from a previous frame would make
		// VSM_RenderPages' exec_indirect replay old entries.
		compute.clear_counter(*data.VSM_DispatchCommands);

		if (!scene)
			return;

		level_dispatch_info.clear();
		for (int level = 0; level < VSM::max_levels; level++)
		{
			const LevelPlan& plan = level_plans[level];
			if (!plan.valid || plan.dirty_mask == 0)
				continue;

			// One per-level page-batch CB (level/dirty_mask/skip_occlusion),
			// compiled here (not in VSM_RenderPages) since the gather
			// shader needs a valid pointer to embed in every entry it
			// appends for this level -- reused as-is by VSM_RenderPages'
			// exec_indirect later this same frame (a compiled CB is just an
			// index into per-frame dynamic-constant storage, valid from
			// either context).
			Slots::Shadows::VSM::VSMPageBatch batch;
			batch.GetLevel()          = level;
			batch.GetDirty_mask()     = (int)plan.dirty_mask;
			batch.GetSkip_occlusion() = (int)plan.skip_occlusion_mask;
			auto compiled_batch = batch.compile(compute);

			// This level's overall grid extent in light-space (not per-page
			// -- the gather shader only decides "does this mesh matter for
			// this LEVEL at all"; the AS still does per-page/per-meshlet
			// culling exactly as before).
			float2 level_min = page_table.clipmap.page_min(level, ivec2(0, 0), plan.origin);
			float2 level_max = level_min + float2(page_table.clipmap.page_world_size(level) * pages_side);

			Table::Shadows::VSM::VSMLevelDispatchInfo info;
			info.page_batch_cb = compiled_batch.compiled();
			info.bounds_min = level_min;
			info.bounds_max = level_max;
			info.lod_threshold = frame_quanta ? frame_quanta_lod_px / (float)page_table.page_size : 0.0f;
			level_dispatch_info.push_back(info);
		}

		if (level_dispatch_info.empty())
			return;

		command_list->get_copy().update(*data.VSM_LevelDispatchInfo, 0, std::span{ level_dispatch_info });

		uint mesh_count = (uint)scene->command_ids[(int)MeshType::All].size();
		if (mesh_count == 0)
			return;

		Camera light_view_cam = make_light_view_camera(frame_light_pos);

		auto bind_gather = [&](uint level_base, uint level_count)
		{
			Slots::Shadows::VSM::VSMGatherDispatchData gather_data;
			gather_data.GetLevels()            = data.VSM_LevelDispatchInfo->structured_buffer;
			gather_data.GetLevel_count()       = level_count;
			gather_data.GetLevel_base()        = level_base;
			gather_data.GetDispatch_commands() = data.VSM_DispatchCommands->append_structured_buffer;
			gather_data.GetLight_view()        = light_view_cam.get_view();

			compute.set(gather_data);
			compute.set(scene->compiled_scene);
		};
		auto set_gather_pipeline = [&]
		{
			compute.set_pipeline<PSOS::Shadows::VSM::VSMGatherDispatch>(PSOS::Shadows::VSM::VSMGatherDispatch::Quanta.use(frame_quanta));
		};

		// A level is a slab of the light's view: its rectangle in the light's XY plane, unbounded along the light. As
		// a volume for the BVH cull, that is four inward-pointing planes in world space, and two that never reject.
		auto level_volume = [&](const Table::Shadows::VSM::VSMLevelDispatchInfo& level)
		{
			const mat4x4 view = light_view_cam.get_view();
			auto to_light = [&](float3 p) { float4 r = float4(p, 1) * view; return float3(r.x, r.y, r.z) / r.w; };
			const float3 origin = to_light(float3(0, 0, 0));
			const float3 ex = to_light(float3(1, 0, 0)) - origin;
			const float3 ey = to_light(float3(0, 1, 0)) - origin;
			const float3 ez = to_light(float3(0, 0, 1)) - origin;

			// lpos.x = dot(world, (ex.x, ey.x, ez.x)) + origin.x, and the same for y.
			const float3 nx = float3(ex.x, ey.x, ez.x);
			const float3 ny = float3(ex.y, ey.y, ez.y);

			Table::Frame::Frustum volume;
			volume.planes[0] = float4(nx, origin.x - level.bounds_min.x);
			volume.planes[1] = float4(-nx, level.bounds_max.x - origin.x);
			volume.planes[2] = float4(ny, origin.y - level.bounds_min.y);
			volume.planes[3] = float4(-ny, level.bounds_max.y - origin.y);
			volume.planes[4] = float4(0, 0, 0, 1);
			volume.planes[5] = float4(0, 0, 0, 1);
			return volume;
		};

		if (use_scene_bvh)
		{
			if (!bvh_culler)
				bvh_culler = std::make_unique<SceneBvhCuller>();

			// One cull and one gather per level: each level has its own volume, so its own list of meshes.
			bool culled = true;
			for (uint level = 0; level < (uint)level_dispatch_info.size() && culled; level++)
			{
				culled = bvh_culler->cull(*command_list, *scene, MeshType::All, level_volume(level_dispatch_info[level]));
				if (!culled)
					break;

				bind_gather(level, 1);
				compute.set(bvh_culler->gather);
				set_gather_pipeline();
				compute.exec_indirect(bvh_culler->args, 1);
			}

			// No BVH to cull through (only possible before the first level, where the scene is the same): scan.
			if (culled)
				return;
		}

		bind_gather(0, (uint)level_dispatch_info.size());
		compute.set(scene->compiled_gather[(int)MeshType::All]);
		set_gather_pipeline();
		compute.dispatch(ivec2((int)mesh_count, (int)level_dispatch_info.size()), ivec2(64, 1));
	};

	renderpages_render = [this, pages_side, pages_per_level, pyramid_mip_count](Passes::Shadows::VSM::VSM_RenderPages::Context& data, FrameGraph::FrameContext& context)
	{
		// All the decision-making (which pages get a slot, priority
		// stealing, dirty tracking) already happened in plan_frame(),
		// single-threaded, before this ran. This is purely "emit GPU
		// commands for what was already decided" -- looping every level's
		// level_plans[] instead of being called once per level.
		auto& command_list = context.get_list();
		auto& graphics      = command_list->get_graphics();
		auto& compute       = command_list->get_compute();

		graphics.set_signature(Layouts::DefaultLayout);
		compute.set_signature(Layouts::DefaultLayout);

		build_atlas_views();

		{
			PROFILE(L"vsm_tile_mapping");
			std::vector<int> to_map, to_unmap;
			page_table.take_pending_tile_changes(to_map, to_unmap);
			// A resident atlas has every page backed already: nothing to map.
			if (!atlas_resident() && (!to_map.empty() || !to_unmap.empty()))
			{
				auto& atlas_tiled = vsm_atlas_tex->resource->get_tiled_manager();
				uint3 tile_dims = atlas_tiled.get_tiles_count();
				uint3 to = uint3(tile_dims.x - 1, tile_dims.y - 1, 0);

				// Phase 5.10: one batched UpdateTileMappings call for however
				// many slots need it this frame, not one call per slot -- see
				// load_tiles_batch()/zero_tiles_batch()'s own comments.
				if (!to_map.empty())
					atlas_tiled.load_tiles_batch(command_list.get(), uint3(0, 0, 0), to, to_map);
				if (!to_unmap.empty())
					atlas_tiled.zero_tiles_batch(command_list.get(), uint3(0, 0, 0), to, to_unmap);
			}
		}

		auto& sceneinfo = context.graph->get_context<SceneInfo>();
		auto  scene     = sceneinfo.scene;

		bool any_dirty = false;

		// Phase 5.15: process every level FIRST, without touching the
		// command list at all, then execute each GPU-command TYPE in its
		// own contiguous pass -- every page-camera CB write, then every
		// indirection-row write, then the (at most once-ever) Hi-Z
		// cold-clear, then every DSV clear. Replaces the old per-level
		// "update, maybe update_texture, maybe clear_uav, maybe clear_dsv"
		// interleaving, which forced these four distinct command types to
		// alternate up to MaxLevels times a frame. PageCameraUpdate/RowUpdate
		// are file-scope (top of this file), not local to this lambda -- see
		// their declaration comment for why.
		std::vector<PageCameraUpdate> camera_updates;
		std::vector<RowUpdate> row_updates;

		std::vector<int> dsv_clear_slots;

		{
			PROFILE(L"vsm_plan_levels_process");
			for (int level = 0; level < VSM::max_levels; level++)
			{
				const LevelPlan& plan = level_plans[level];
				if (!plan.valid)
					continue;

				// Nothing to redraw AND the indirection row still matches what's
				// on the GPU -- true no-op frame for this level.
				if (plan.dirty_mask == 0 && !plan.row_changed)
					continue;

				// Camera bounds only depend on (level, abs_page) -- page_min ==
				// origin + local*size == size*(grid_idx + local) == size*abs_page
				// regardless of how that abs_page was reached -- but znear/zfar
				// track the live scene/camera bounds, so still refresh every
				// active frame rather than only on (re)allocation. Skipped for
				// non-resident cells: their slot is invalid, nothing to upload.
				for (int local = 0; local < pages_per_level; local++)
				{
					if (!((plan.resident_mask >> local) & 1))
						continue;

					ivec2 page = ivec2(local % pages_side, local / pages_side);
					float2 page_min = page_table.clipmap.page_min(level, page, plan.origin);
					float2 page_max = page_min + float2(page_table.clipmap.page_world_size(level));

					Camera page_cam = make_light_view_camera(frame_light_pos);
					page_cam.set_projection_params(
						page_min.x, page_max.x,
						page_min.y, page_max.y,
						plan.bounds_all.znear - 10, plan.bounds_all.zfar);
					page_cam.update();

					camera_updates.push_back({ plan.slots[local], page_cam });
				}

				// Indirection is indexed by (local position, level) -- rewrite
				// this level's row whenever local->slot changed for any cell
				// (plan.row_changed, computed in plan_frame()).
				if (plan.row_changed)
				{
					RowUpdate ru;
					ru.level = level;
					ru.row.resize(pages_per_level);
					for (int local = 0; local < pages_per_level; local++)
						ru.row[local] = (uint32_t)plan.slots[local];
					row_updates.push_back(std::move(ru));
				}

				if (plan.dirty_mask == 0)
					continue;

				any_dirty = true;

				for (int local = 0; local < pages_per_level; local++)
					if ((plan.dirty_mask >> local) & 1)
						dsv_clear_slots.push_back(plan.slots[local]);
			}
		}

		{
			PROFILE(L"UPDATE");
			for (auto& u : camera_updates)
			{
				command_list->get_copy().update(*data.VSM_PageCameras, u.slot, std::span{ &u.cam.camera_cb.current, 1 });
			}
		}

		{
			PROFILE(L"update_texture");
			uint row_stride = (uint)(pages_side * sizeof(uint32_t));
			for (auto& ru : row_updates)
				command_list->get_copy().update_texture(
					(*data.VSM_PageTable).resource, ivec3(0, 0, 0), ivec3(pages_side, pages_side, 1), (uint)ru.level,
					reinterpret_cast<const char*>(ru.row.data()), row_stride);
		}

		// Fresh/resized pyramid holds garbage -- clear to far (0, reversed-Z)
		// so a page's occlusion test can't falsely cull against it before
		// that page has ever rendered real depth. One array-spanning UAV
		// clear per mip (all physical slots at once) -- only runs once ever
		// (cold start / resize), independent of level iteration order.
		if (data.VSM_PageHiZ.is_new())
		{
			PROFILE(L"clear_uav");
			// whole_resource: the loop clears every mip of every slice, so the
			// declaration is exactly the whole resource. Declaring each
			// create_mip() view separately shredded it into one entry per slice
			// per mip -- all 1792 -- and the next whole-resource use then had to
			// reconcile every one of them individually.
			for (int mip = 0; mip < pyramid_mip_count; mip++)
				command_list->clear_uav(data.VSM_PageHiZ->create_mip(mip, *command_list).rw_texture_2d_array,
				                        {}, /*whole_resource*/ true);
		}

		{
			PROFILE(L"clear_dsv");
			// Clear only the pages actually being re-rendered this frame: the
			// atlas is Static and shared across levels, so a cached page must
			// keep its depth. clear_dsv() (not set_rtv+ClearDepth) -- we're
			// not about to draw into this slice yet, so binding it as the
			// active render target would just be wasted OM-bind/transition/
			// size-bookkeeping work on top of the actual clear.
			// whole_resource: the whole atlas is bound as a DSV a few lines below
			// regardless, so declaring each clear over just its own slice buys
			// nothing and costs a lot -- 257 per-slice declarations diverged the
			// group's tracking, and the following whole-resource use then had to
			// reconcile all 2048 subresources one at a time.
			for (int slot : dsv_clear_slots)
				command_list->clear_dsv(atlas_slot_views[slot].depth_stencil,
				                        true, false, {}, {}, /*whole_resource*/ true);
		}

		if (!any_dirty)
			return;

		const bool mesh_shaders = RenderSystem::get().get_device().is_mesh_shader_supported();

		if (mesh_shaders)
		{
			PROFILE(L"vsm_draw");
			// Dispatch entries were built and appended by VSM_GatherDispatch
			// (Phase 5.12), GPU-side -- this pass just consumes them.
			// exec_indirect's real per-entry count comes from
			// VSM_DispatchCommands' own append counter, MaxDispatchEntries
			// is only the upper bound.
			if (use_vsm_conservative_raster)
				graphics.set_pipeline<PSOS::Shadows::VSM::VSMDepthDrawConservative>(
					PSOS::Shadows::VSM::VSMDepthDrawConservative::Quanta.use(frame_quanta));
			else
				graphics.set_pipeline<PSOS::Shadows::VSM::VSMDepthDraw>(
					PSOS::Shadows::VSM::VSMDepthDraw::Quanta.use(frame_quanta));

			if (frame_quanta)
			{
				// The cut's page requests, to the same streamer as the main view's.
				Slots::Meshes::QuantaShadowFeedback feedback;
				feedback.GetPages() = Quanta::Residency::get().feedback();
				feedback.GetEpoch() = Quanta::Residency::get().epoch();
				graphics.set(feedback);
			}
			{
				Slots::Shadows::VSM::VSMPageTableData page_table_data;
				page_table_data.GetPage_table()   = data.VSM_PageTable->texture_2d_array;
				page_table_data.GetPage_cameras() = data.VSM_PageCameras->structured_buffer;
				page_table_data.GetLevels()       = data.VSM_LevelDispatchInfo->structured_buffer;
				graphics.set(page_table_data);
			}
			// No manual transition needed: like VSM_PageTable, graphics.set()
			// tracks the read state for this SRV bind itself.
			{
				Slots::Shadows::VSM::VSMPageHiZ page_hiz;
				page_hiz.GetPage_hiz() = data.VSM_PageHiZ->texture_2d_array;
				graphics.set(page_hiz);
			}
			graphics.set(scene->compiled_scene);

			{
				// Draw target: a DSV spanning every slot the mesh shader can
				// ever route a primitive to via SV_RenderTargetArrayIndex
				// (needs the multi-slice DSV support added in HAL.HLSL.ixx).
				// atlas_array_view (narrowed to physical_page_count slots,
				// not data.VSM_Atlas->depth_stencil's full max_physical_slots=
				// 2048 reserved-resource array) is enough: VSMPageTable's
				// allocator never returns a slot >= physical_page_count, so
				// nothing can ever target a slice past this view's range.
				// set_rtv's own rt_transitions step walks every subresource
				// in the bound DSV's range on every draw -- this is the same
				// stop_using()-adjacent cost class as the Hi-Z batch binds,
				// just for the draw pass instead of the compute passes.
				RT::Frame::DepthOnly rt;
				rt.GetDepth() = atlas_array_view.depth_stencil;
				graphics.set_rtv(rt, RTOptions::Default);
			}

			// One viewport now -- each slice is its own full page_size target,
			// so there is no per-page offset to encode.
			graphics.set_viewport(data.VSM_Atlas->get_viewport());
			graphics.set_scissor(data.VSM_Atlas->get_scissor());
			graphics.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::LIST);

			// Every (level,mesh) pair's AS/MS dispatch in one call; each entry's
			// draw id names its mesh and level (vsm_gather_dispatch.hlsl).
			exec_draw_mesh_indirect(graphics, *data.VSM_DispatchCommands, (uint)max_dispatch_entries);

			// (Was a post-mortem on assert_shared_state / SubResourcesCPU folding.
			//  That whole tracking layer is gone as of the 2026-08 barrier
			//  rewrite, so the hazard it described no longer exists.)
		}

		if (mesh_shaders)
		{
			PROFILE(L"vsm_material_draw");
			// Phase 5.19: alpha-cutout materials, batched <=8 distinct
			// transparent-material pipelines at a time (scene->pipelines has
			// every pipeline the scene uses, not filtered to "visible this
			// frame" -- same tolerance MeshRenderer::render_meshes already
			// accepts for its own identical batching loop: a pipeline with
			// zero surviving entries this frame just costs an empty
			// exec_indirect, not a correctness issue).
			//
			// Gather (VSMGatherDispatchMaterial's CS_MATERIAL) and draw happen
			// back-to-back per batch, in this same render(), not split across
			// VSM_GatherDispatch/VSM_RenderPages the way the default list is:
			// both use the SAME 8 VSM-owned bucket buffers, so deferring every
			// batch's draw until after every batch's gather would let a later
			// batch's gather silently overwrite an earlier batch's still-
			// unread entries.
			if (!level_dispatch_info.empty() && scene)
			{
				// Lazily created once, same null-check-and-create shape the
				// tile-dispatch-args members already use.
				if (!vsm_material_commands_buffer[0].resource)
				{
					for (int i = 0; i < 8; i++)
						vsm_material_commands_buffer[i] = HAL::StructuredBufferView<DrawMeshCommand>(
							RenderSystem::get().get_device(), (size_t)max_material_dispatch_entries, HAL::CounterType::Self,
							HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);
				}

				Camera light_view_cam = make_light_view_camera(frame_light_pos);
				float4x4 light_view = light_view_cam.get_view();
				uint mesh_count = (uint)scene->command_ids[(int)MeshType::All].size();

				// VSMDepthDrawMaterial's pixel shader is the material's real
				// compiled PS (UniversalMaterial.hlsl) -- unlike the default
				// VSMDepthDraw (pixel=null), it statically references
				// GetFrameInfo() (the reflection-vector math in universal(),
				// dead for a depth-only draw with no RTV bound, but still a
				// real root-signature slot the shader reads). Never bound
				// otherwise in this pass -- without this, the slot is null
				// and the read faults. Mirrors PSSM_Cascade's own identical
				// bind for the same underlying shader function; the camera
				// itself doesn't matter for VSM's depth-only purposes (its
				// only live use here is that dead reflection vector), so the
				// main view camera (already available via CameraInfo) is
				// fine -- there's no single "the VSM camera" the way PSSM
				// has one, since VSM pages each carry their own.
				{
					Slots::Frame::FrameInfo frame_info;
					frame_info.GetBrdf()   = EngineAssets::brdf.get_asset()->get_texture()->texture_3d().texture_3d;
					frame_info.GetBestFitNormals() = EngineAssets::best_fit_normals.get_asset()->get_texture()->texture_2d().texture_2d;
					frame_info.GetCamera() = context.graph->get_context<CameraInfo>().cam->camera_cb.current;
					graphics.set(frame_info);
				}

				auto it  = scene->pipelines.begin();
				auto end = scene->pipelines.end();
				while (it != end && mesh_count != 0)
				{
					Materials::Pipeline::ptr batch[8] = {};
					int total = 0;
					while (total < 8 && it != end)
					{
						if (it->second->get_transparency_mode() == Meshes::TransparencyMode::Masked)
							batch[total++] = it->second;
						++it;
					}
					if (total == 0)
						continue;

					for (int i = 0; i < total; i++)
						compute.clear_counter(vsm_material_commands_buffer[i]);

					{
						Slots::Shadows::VSM::VSMGatherDispatchMaterialData gather_data;
						gather_data.GetLevels()      = data.VSM_LevelDispatchInfo->structured_buffer;
						gather_data.GetLevel_count() = (uint)level_dispatch_info.size();
						gather_data.GetLight_view()  = light_view;

						uint* ids = reinterpret_cast<uint*>(gather_data.GetMaterial_pip_ids());
						for (int i = 0; i < 8; i++)
							ids[i] = (i < total) ? (uint)batch[i]->get_id() : ~0u;

						for (int i = 0; i < 8; i++)
							gather_data.GetMaterial_commands()[i] = vsm_material_commands_buffer[i];

						compute.set(gather_data);
					}

					compute.set(scene->compiled_gather[(int)MeshType::All]);
					compute.set(scene->compiled_scene);
					compute.set_pipeline<PSOS::Shadows::VSM::VSMGatherDispatchMaterial>();
					compute.dispatch(ivec2((int)mesh_count, (int)level_dispatch_info.size()), ivec2(64, 1));

					for (int i = 0; i < total; i++)
					{
						auto pso = batch[i]->get_vsm_depth_draw();
						if (!pso)
							continue;

						// A material's set is lazy (PSOCreation::Lazy): get_pso()
						// is null until the variant is built, and this
						// material casts no cutout shadow until then. Never
						// hand a null or unbuilt PSO to set_pipeline(). The
						// pages drawn without it are redrawn once it exists
						// (see material_variant_skips()).
						const auto seen = PSOSkipRecord::now();
						auto real_pso = pso->get_pso();
						if (!real_pso || !real_pso->is_built())
						{
							material_variant_skips().skipped(seen);
							continue;
						}

						graphics.set_pipeline(real_pso);
						{
							Slots::Shadows::VSM::VSMPageTableData page_table_data;
							page_table_data.GetPage_table()   = data.VSM_PageTable->texture_2d_array;
							page_table_data.GetPage_cameras() = data.VSM_PageCameras->structured_buffer;
							page_table_data.GetLevels()       = data.VSM_LevelDispatchInfo->structured_buffer;
							graphics.set(page_table_data);
						}
						{
							Slots::Shadows::VSM::VSMPageHiZ page_hiz;
							page_hiz.GetPage_hiz() = data.VSM_PageHiZ->texture_2d_array;
							graphics.set(page_hiz);
						}
						graphics.set(scene->compiled_scene);
						exec_draw_mesh_indirect(graphics, vsm_material_commands_buffer[i], (uint)max_material_dispatch_entries);
					}
				}
			}
		}

		if (!mesh_shaders)
		{
			PROFILE(L"vsm_draw_vertex");
			// No culling stage: every redrawn level draws every mesh part, once per page of the level (instances);
			// vertex_shader_vsm.hlsl collapses the pages that are not redrawn.
			auto scene = context.graph->get_context<SceneInfo>().scene;
			if (!scene)
				return;

			graphics.set_pipeline<PSOS::Shadows::VSM::VSMDepthDrawVS>();
			{
				Slots::Shadows::VSM::VSMPageTableData page_table_data;
				page_table_data.GetPage_table()   = data.VSM_PageTable->texture_2d_array;
				page_table_data.GetPage_cameras() = data.VSM_PageCameras->structured_buffer;
				page_table_data.GetLevels()       = data.VSM_LevelDispatchInfo->structured_buffer;
				graphics.set(page_table_data);
			}
			{
				Slots::Shadows::VSM::VSMPageHiZ page_hiz;
				page_hiz.GetPage_hiz() = data.VSM_PageHiZ->texture_2d_array;
				graphics.set(page_hiz);
			}
			graphics.set(scene->compiled_scene);
			{
				RT::Frame::DepthOnly rt;
				rt.GetDepth() = atlas_array_view.depth_stencil;
				graphics.set_rtv(rt, RTOptions::Default);
			}
			graphics.set_viewport(data.VSM_Atlas->get_viewport());
			graphics.set_scissor(data.VSM_Atlas->get_scissor());
			graphics.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::LIST);

			for (int level = 0; level < VSM::max_levels; level++)
			{
				const LevelPlan& plan = level_plans[level];
				if (!plan.valid || plan.dirty_mask == 0)
					continue;

				Slots::Shadows::VSM::VSMPageBatch batch;
				batch.GetLevel()          = level;
				batch.GetDirty_mask()     = (int)plan.dirty_mask;
				batch.GetSkip_occlusion() = (int)plan.skip_occlusion_mask;
				graphics.set(batch);

				for (auto* instance : scene->mesh_objects)
					for (auto& part : instance->rendering)
					{
						auto* material = dynamic_cast<Materials::UniversalMaterial*>(part.material);
						if (!material)
							continue;
						auto pipeline = material->get_pipeline();
						if (pipeline && pipeline->get_transparency_mode() == Meshes::TransparencyMode::Translucent)
							continue;

						graphics.set(part.compiled_mesh_info);
						graphics.set(part.mesh_instance_info);
						graphics.set_index_buffer(part.index_buffer_view.get_index_buffer_view());
						graphics.draw_indexed(part.draw_arguments.index_count_per_instance, 0, 0, (uint)pages_per_level);
					}
			}
		}
	};

	// ---- Hi-Z pyramid rebuild (Phase 5.17: async compute, see vsm.prism's
	// VSM_HiZRebuild comment) -----------------------------------------------

	hizrebuild_render = [this, pages_per_level, pyramid_mip_count](Passes::Shadows::VSM::VSM_HiZRebuild::Context& data, FrameGraph::FrameContext& context)
	{
		// Rebuilds each just-redrawn page's pyramid for next time it's dirty
		// -- skipped entirely when hiz_culling_enabled is false, not just
		// left unconsulted: no copy/downsample dispatches at all, so this
		// toggle actually measures the pyramid-maintenance cost rather than
		// just disabling its result.
		if (!hiz_culling_enabled)
			return;

		auto& command_list = context.get_list();
		auto& compute       = command_list->get_compute();
		compute.set_signature(Layouts::DefaultLayout);

		// This pass records on its own (async-compute) thread, possibly
		// concurrently with VSM_RenderPages' -- build both view caches
		// from here too (each is a no-op past the first caller, thread-
		// safe via std::call_once) rather than assuming VSM_RenderPages'
		// render() already ran on the same thread. Confirmed the hard way:
		// a plain bool guard produced a live, reproducible null-deref
		// crash the first frame this pass had real work to do.
		build_atlas_views();
		build_page_hiz_views(data, pyramid_mip_count);

		// Phase 5.14: collect every dirty page's physical slot into one
		// flat list -- lets the whole rebuild (copy + full mip chain)
		// run as pyramid_mip_count dispatches TOTAL this frame (Z
		// dimension = dirty page count), instead of pyramid_mip_count
		// dispatches PER dirty page. Cheap CPU-side walk (at most
		// MaxLevels x pages_per_level iterations).
		std::vector<uint32_t> dirty_slots;
		{
			PROFILE(L"vsm_hiz_collect");
			for (int level = 0; level < VSM::max_levels; level++)
			{
				const LevelPlan& plan = level_plans[level];
				if (!plan.valid || plan.dirty_mask == 0)
					continue;

				for (int local = 0; local < pages_per_level; local++)
					if ((plan.dirty_mask >> local) & 1)
						dirty_slots.push_back((uint32_t)plan.slots[local]);
			}
		}

		if (dirty_slots.empty())
			return;

		// No manual transitions here any more. VSM_Atlas (DSV -> SRV for
		// the copy shader) and VSM_PageHiZ's per-mip UAV/SRV binds are
		// declared [Barrier = ALL] in vsm.prism, so each bind records one
		// whole-resource use instead of expanding into its
		// physical_page_count-slice range -- which is exactly what the
		// bare add_resource_usage() calls that used to sit here were
		// faking by hand.
		{
			command_list->get_copy().update(*data.VSM_DirtySlots, 0, std::span{ dirty_slots });

			ivec3 dispatch_size((int)page_table.page_size, (int)page_table.page_size, (int)dirty_slots.size());

			{
				PROFILE(L"vsm_hiz_copy");
				compute.set_pipeline<PSOS::Shadows::VSM::VSMCopyPageDepthBatch>();
				{
					// Narrowed views (atlas_array_view/page_hiz_mip_array_views,
					// VSM's own members, built just above), not the base
					// handlers' full-array/full-mip-chain ones. dirty_slots.
					// Load(z) still picks which physical slice each Z-group
					// touches.
					Slots::Shadows::VSM::VSMCopyPageDepthBatch copy;
					copy.GetAtlas()       = atlas_array_view.texture_2d_array;
					copy.GetDst_mip0()    = page_hiz_mip_array_views[0].rw_texture_2d_array;
					copy.GetDirty_slots() = data.VSM_DirtySlots->structured_buffer;
					compute.set(copy);
				}
				compute.dispatch(dispatch_size, ivec3(8, 8, 1));
			}

			{
				PROFILE(L"vsm_hiz_downsample");
				compute.set_pipeline<PSOS::Shadows::VSM::VSMDownsampleHiZBatch>();
				for (int mip = 0; mip < pyramid_mip_count - 1; mip++)
				{
					int dst_size = std::max(1, page_table.page_size >> (mip + 1));

					Slots::Shadows::VSM::VSMDownsampleHiZBatch down;
					// Both sides narrowed to exactly one mip (array-spanning,
					// physical_page_count slices) instead of the base
					// handler's whole 7-mip-chain SRV -- same narrowing
					// reasoning as the copy step above, and this one runs
					// pyramid_mip_count-1 times per frame, not once.
					// src is a UAV, not an SRV, even though it's only ever
					// read -- see VSMDownsampleHiZBatch's own comment in
					// vsm.prism for why. src_mip is no longer needed for
					// addressing (the view itself is already narrowed to
					// that mip) but is kept for parity with the entry's own
					// bookkeeping.
					down.GetSrc()         = page_hiz_mip_array_views[mip].rw_texture_2d_array;
					down.GetDst_mip()     = page_hiz_mip_array_views[mip + 1].rw_texture_2d_array;
					down.GetDirty_slots() = data.VSM_DirtySlots->structured_buffer;
					down.GetSrc_mip()     = (uint)mip;
					compute.set(down);

					compute.dispatch(ivec3(dst_size, dst_size, (int)dirty_slots.size()), ivec3(8, 8, 1));
				}
			}
		}

	};

	// ---- Blocker classification/search/resolve, Phase 5.18 Part A follow-up
	// ---- (take 4): three stages, single writer per shared resource -- see
	// ---- vsm.prism's own PassNode comments for the full rationale (root-cause
	// ---- finding from VoxelGIGraph's own VoxelCombine precedent, after two
	// ---- separate completely-black-screen bugs from splitting a shared
	// ---- output resource's writes across independent PassNodes). -----------

	// Stage 1: groupshared tile classification. Writes NOTHING pixel-shaped
	// -- only the three tile-position lists + their indirect dispatch args,
	// both in this one render() (an AppendStructuredBuffer's hidden GPU
	// counter isn't reliably barrier-tracked across a PassNode boundary,
	// confirmed live earlier this session).
	// setup() is fully generated (vsm.prism's own [SetupCondition]); the
	// one-time dispatch-argument buffers it used to lazily allocate are created
	// in init_penumbra_dispatch_buffers() instead -- allocating and
	// execute_and_wait()ing during graph setup was never the right place.

	blockerclassify_render = [this](Passes::Shadows::VSM::VSM_BlockerClassify::Context& data, FrameGraph::FrameContext& context)
	{
		if (debug_pcss_stages < 1.0f)
			return;
		GBuffer gbuffer = GBufferViewDesc::actualize(data);

		auto& list    = *context.get_list();
		auto& compute = list.get_compute();
		compute.set_signature(Layouts::DefaultLayout);

		auto& caminfo = context.graph->get_context<CameraInfo>();
		auto  cam     = caminfo.cam;

		context.graph->set_slot(SlotID::FrameInfo, compute);

		Camera light_cam = make_light_view_camera(frame_light_pos);
		float2 cam_pos_ls = (float4(cam->position, 1) * light_cam.get_view()).xy;

		compute.clear_counter(*data.VSM_LitTiles);
		compute.clear_counter(*data.VSM_DarkTiles);
		compute.clear_counter(*data.VSM_SearchTiles);

		{
			Slots::Shadows::VSM::VSMLighting lighting;
			gbuffer.set_table(lighting.GetGbuffer());
			lighting.GetPage_table()   = data.VSM_PageTable->texture_2d_array;
			lighting.GetPage_cameras() = data.VSM_PageCameras->structured_buffer;
			// vsm_atlas/blue_noise/result/rtx_shadow_mask/vsm_shadow_result
			// stay unbound (default) -- classification never samples the
			// atlas, picks a search tap, or writes/reads a shadow value.
			compute.set(lighting);
		}

		{
			Slots::Shadows::VSM::VSMPageHiZ page_hiz;
			page_hiz.GetPage_hiz() = data.VSM_PageHiZ->texture_2d_array;
			compute.set(page_hiz);
		}

		{
			Slots::Shadows::VSM::VSMBlockerTilesAppend tiles;
			tiles.GetLit_tiles()    = data.VSM_LitTiles->append_structured_buffer;
			tiles.GetDark_tiles()   = data.VSM_DarkTiles->append_structured_buffer;
			tiles.GetSearch_tiles() = data.VSM_SearchTiles->append_structured_buffer;
			compute.set(tiles);
		}

		{
			Slots::Shadows::VSM::VSMConstants constants;
			constants.GetActive_min()           = active_min;
			constants.GetActive_max()           = active_max;
			constants.GetPage_size()            = page_table.page_size;
			constants.GetPages_per_level()      = page_table.clipmap.pages_per_level;
			constants.GetHiz_blocker_classify() = use_vsm_hiz_blocker_classify ? 1 : 0;
			constants.GetLight_view()           = light_cam.get_view();
			// quad_blocker_search/debug_hiz_classify/rtx_dual_blur/
			// debug_rtx_reference are all search/resolve-only concerns --
			// left at their zero-initialized default here, vsm_classify_blocker
			// never reads any of them.

			for (int level = 0; level < page_table.clipmap.level_count; level++)
			{
				float2 origin = page_table.clipmap.grid_origin(level, cam_pos_ls);
				constants.GetLevel_info()[level] = float4(origin.x, origin.y, page_table.clipmap.page_world_size(level), 0.0f);
			}

			compute.set(constants);
		}

		compute.set_pipeline<PSOS::Shadows::VSM::VSMBlockerClassify>();
		compute.dispatch(context.graph->get_context<ViewportInfo>().frame_size, ivec2{ 16, 16 });

		// Same render() as the append above (no PassNode boundary -- see
		// this section's own top comment for why). Each list's own
		// AppendStructuredBuffer counter goes straight into its dispatch-args
		// buffer's thread_group_count_x via a plain 4-byte copy -- no shader
		// dispatch needed (see PassDefaults.cpp's ShadowsFlowNode for the
		// same pattern already proven elsewhere). The write-then-read hazard
		// on each counter is the same UAV-reuse case Transitions::record_usage
		// already splits an operation for (see that function's own comment),
		// so this needs no manual barrier beyond issuing the copy after the
		// classify dispatch, same as the CS version it replaces relied on.
		list.get_copy().copy_buffer(lit_tiles_dispatch.resource.get(), 0,
		    data.VSM_LitTiles->get_counter_buffer().get(), data.VSM_LitTiles->get_counter_offset(), 4);
		list.get_copy().copy_buffer(dark_tiles_dispatch.resource.get(), 0,
		    data.VSM_DarkTiles->get_counter_buffer().get(), data.VSM_DarkTiles->get_counter_offset(), 4);
		list.get_copy().copy_buffer(search_tiles_dispatch.resource.get(), 0,
		    data.VSM_SearchTiles->get_counter_buffer().get(), data.VSM_SearchTiles->get_counter_offset(), 4);
	};

	// Stage 2: INDIRECT dispatch over VSM_SearchTiles only -- writes the raw
	// blocker-search result (world_delta/tc/slot, same packed uint4 shape as
	// before) into its OWN dedicated texture, never a texture VSM_Combine
	// samples directly.
	// setup() is fully generated (vsm.prism's own [SetupCondition]).

	blockersearch_render = [this](Passes::Shadows::VSM::VSM_BlockerSearch::Context& data, FrameGraph::FrameContext& context)
	{
		if (debug_pcss_stages < 2.0f)
			return;
		GBuffer gbuffer = GBufferViewDesc::actualize(data);

		auto& list    = *context.get_list();
		auto& compute = list.get_compute();
		compute.set_signature(Layouts::DefaultLayout);

		auto& caminfo = context.graph->get_context<CameraInfo>();
		auto  cam     = caminfo.cam;

		context.graph->set_slot(SlotID::FrameInfo, compute);

		Camera light_cam = make_light_view_camera(frame_light_pos);
		float2 cam_pos_ls = (float4(cam->position, 1) * light_cam.get_view()).xy;

		{
			Slots::Shadows::VSM::VSMLighting lighting;
			gbuffer.set_table(lighting.GetGbuffer());
			lighting.GetVsm_atlas()    = data.VSM_Atlas->texture_2d_array;
			lighting.GetPage_table()   = data.VSM_PageTable->texture_2d_array;
			lighting.GetPage_cameras() = data.VSM_PageCameras->structured_buffer;
			lighting.GetBlue_noise()   = data.BlueNoise->texture_2d;
			compute.set(lighting);
		}

		{
			Slots::Shadows::VSM::VSMPageHiZ page_hiz;
			page_hiz.GetPage_hiz() = data.VSM_PageHiZ->texture_2d_array;
			compute.set(page_hiz);
		}

		{
			Slots::Shadows::VSM::VSMTileListRead tiles;
			tiles.GetTiles() = data.VSM_SearchTiles->structured_buffer;
			compute.set(tiles);
		}

		{
			Slots::Shadows::VSM::VSMBlockerSearchOutput output;
			output.GetBlocker_search_result() = data.VSM_BlockerSearchResult->rw_texture_2d;
			compute.set(output);
		}

		compute.clear_counter(*data.VSM_ConfirmedLitTiles);
		compute.clear_counter(*data.VSM_BlurTiles);
		// See VSMSearchVerdictAppend's own comment -- cleared every frame
		// before this dispatch writes 1 only for tiles it puts in blur_tiles;
		// tiles resolved directly in stage 1 never reach this pass, so they
		// rely on this clear (not an explicit write) to read back as "not
		// ambiguous".
		list.clear_uav(data.VSM_AmbiguousMask->rw_texture_2d);

		{
			Slots::Shadows::VSM::VSMSearchVerdictAppend verdict;
			verdict.GetConfirmed_lit_tiles() = data.VSM_ConfirmedLitTiles->append_structured_buffer;
			verdict.GetBlur_tiles()          = data.VSM_BlurTiles->append_structured_buffer;
			verdict.GetAmbiguous_mask()      = data.VSM_AmbiguousMask->rw_texture_2d;
			compute.set(verdict);
		}

		{
			Slots::Shadows::VSM::VSMConstants constants;
			constants.GetActive_min()           = active_min;
			constants.GetActive_max()           = active_max;
			constants.GetPage_size()            = page_table.page_size;
			constants.GetPages_per_level()      = page_table.clipmap.pages_per_level;
			constants.GetQuad_blocker_search()   = use_vsm_quad_blocker_search ? 1 : 0;
			constants.GetHiz_blocker_classify()  = use_vsm_hiz_blocker_classify ? 1 : 0;
			constants.GetHemisphere_cull_blocker() = use_vsm_hemisphere_cull ? 1 : 0;
			constants.GetLight_view()           = light_cam.get_view();

			for (int level = 0; level < page_table.clipmap.level_count; level++)
			{
				float2 origin = page_table.clipmap.grid_origin(level, cam_pos_ls);
				constants.GetLevel_info()[level] = float4(origin.x, origin.y, page_table.clipmap.page_world_size(level), 0.0f);
			}

			compute.set(constants);
		}

		// Debug-only (see use_vsm_debug_clear_unwritten's own comment) --
		// this dispatch only ever writes pixels in search_tiles, everything
		// else stays whatever the frame-graph's aliasing allocator left here.
		if (use_vsm_debug_clear_unwritten)
			list.clear_uav_uint(data.VSM_BlockerSearchResult->rw_texture_2d);

		compute.set_pipeline<PSOS::Shadows::VSM::VSMBlockerSearchCompute>();
		compute.exec_indirect(search_tiles_dispatch, 1);

		// Same render() as the append above (no PassNode boundary -- see
		// VSMSearchVerdictAppend's own comment for why). Same counter-copy
		// pattern as stage 1's own three lists (see that section's own
		// comment) -- no shader dispatch needed.
		list.get_copy().copy_buffer(confirmed_lit_tiles_dispatch.resource.get(), 0,
		    data.VSM_ConfirmedLitTiles->get_counter_buffer().get(), data.VSM_ConfirmedLitTiles->get_counter_offset(), 4);
		list.get_copy().copy_buffer(blur_tiles_dispatch.resource.get(), 0,
		    data.VSM_BlurTiles->get_counter_buffer().get(), data.VSM_BlurTiles->get_counter_offset(), 4);
	};

	// Screen-space contact-shadow patch, between stage 2 and stage 3 -- see
	// vsm.prism's own VSMScreenSpaceShadowParams comment for the design (a
	// deliberately separate copy of Bend's algorithm, gated by
	// VSM_AmbiguousMask instead of a tile-indirect dispatch). CPU-side
	// dispatch planning mirrors PassDefaults.cpp's own RTXShadow render()
	// (Bend::BuildDispatchList usage), minus the work-graph/FlowGraph
	// emulation -- this is a handful of plain Dispatch() calls of one PSO,
	// no classify/compact stage needed since VSM_BlockerSearch already did
	// the classifying.
	// setup() is fully generated (vsm.prism's own [SetupCondition]).

	screenspaceshadow_render = [this](Passes::Shadows::VSM::VSM_ScreenSpaceShadow::Context& data, FrameGraph::FrameContext& context)
	{
		auto& sky_ctx    = context.graph->get_context<SkyInfo>();
		auto& camera_ctx = context.graph->get_context<CameraInfo>();

		auto& list    = *context.get_list();
		auto& compute = list.get_compute();
		compute.set_signature(Layouts::DefaultLayout);

		GBuffer gbuffer = GBufferViewDesc::actualize(data);

		// Debug-only (see use_vsm_debug_clear_unwritten's own comment) --
		// only pixels a non-early-outed wavefront actually resolves get
		// written below; everywhere else is unwritten allocator garbage.
		if (use_vsm_debug_clear_unwritten)
			list.clear_uav(data.VSM_ContactShadow->rw_texture_2d);

		auto light = float4(sky_ctx.sun_dir, 0) * camera_ctx.cam->get_view_proj();
		ivec2 size = ivec2(data.VSM_ContactShadow->get_size().x, data.VSM_ContactShadow->get_size().y);

		Bend::DispatchList res = Bend::BuildDispatchList(
		    { light.x, light.y, light.z, light.w },
		    { size.x, size.y }, { 0, 0 }, { size.x, size.y }, false, 64);

		for (int i = 0; i < res.DispatchCount; i++)
		{
			Slots::Shadows::VSM::VSMScreenSpaceShadowParams params;
			gbuffer.set_table(params.GetGbuffer());
			params.GetAmbiguous_mask()   = data.VSM_AmbiguousMask->texture_2d;
			params.GetOutput()           = data.VSM_ContactShadow->rw_texture_2d;
			params.GetLight_coordinate() = float4(
			    res.LightCoordinate_Shader[0], res.LightCoordinate_Shader[1],
			    res.LightCoordinate_Shader[2], res.LightCoordinate_Shader[3]);
			params.GetWave_offset()      = ivec2(res.Dispatch[i].WaveOffset_Shader[0], res.Dispatch[i].WaveOffset_Shader[1]);
			params.GetFar_depth_value()  = 0;
			params.GetNear_depth_value() = 1;
			params.GetSurface_thickness() = vsm_contact_shadow_thickness;
			compute.set(params);

			compute.set_pipeline<PSOS::Shadows::VSM::VSMScreenSpaceShadow>();
			compute.dispatch(res.Dispatch[i].WaveCount[0], res.Dispatch[i].WaveCount[1], res.Dispatch[i].WaveCount[2]);
		}
	};

	// Stage 3: three PSOs (full-lit/full-shadow/shadow-blur), ONE PassNode,
	// ONE render() -- see vsm.prism's VSM_ShadowResolve PassNode comment for
	// why this shape specifically (mirrors VoxelGIGraph's VoxelCombine
	// issuing its own blur+blur2 exec_indirects together).
	// setup() is fully generated (vsm.prism's own [SetupCondition]); the
	// VSMSelectors mirror it used to also do now runs once in update_frame().

	shadowresolve_render = [this](Passes::Shadows::VSM::VSM_ShadowResolve::Context& data, FrameGraph::FrameContext& context)
	{
		if (debug_pcss_stages < 3.0f)
			return;
		GBuffer gbuffer = GBufferViewDesc::actualize(data);

		auto& list    = *context.get_list();
		auto& compute = list.get_compute();
		compute.set_signature(Layouts::DefaultLayout);

		auto& caminfo = context.graph->get_context<CameraInfo>();
		auto  cam     = caminfo.cam;

		context.graph->set_slot(SlotID::FrameInfo, compute);

		Camera light_cam = make_light_view_camera(frame_light_pos);
		float2 cam_pos_ls = (float4(cam->position, 1) * light_cam.get_view()).xy;

		{
			Slots::Shadows::VSM::VSMLighting lighting;
			gbuffer.set_table(lighting.GetGbuffer());
			lighting.GetVsm_atlas()    = data.VSM_Atlas->texture_2d_array;
			lighting.GetPage_table()   = data.VSM_PageTable->texture_2d_array;
			lighting.GetPage_cameras() = data.VSM_PageCameras->structured_buffer;
			lighting.GetBlue_noise()   = data.BlueNoise->texture_2d;
			if (use_vsm_contact_shadow && data.VSM_ContactShadow)
				lighting.GetContact_shadow() = data.VSM_ContactShadow->texture_2d;
			// Written directly now -- each of the four dispatches below does
			// its own full PBR combine and writes here, instead of a bare
			// shadow scalar VSM_Combine used to read separately.
			lighting.GetResult()       = data.ResultTexture->rw_texture_2d;
			// Diagnostic-only (see [[project-nrd-integration]] and
			// vsm_shadow_resolve.hlsl's own top comment) -- each dispatch
			// ADDITIONALLY packs its raw distanceToOccluder here for
			// NRD_SIGMA_Execute to denoise (when Shadows::VSM::ShadowSource::VSM is
			// selected), alongside (not instead of) the real blur/combine
			// writing `result` above.
			lighting.GetShadow_noise() = data.VSM_PCSS_ShadowNoise->rw_texture_2d;
			compute.set(lighting);
		}

		// VSMShadowBlur's VSM_RTX_VERIFY variant reads GetSceneData() for the
		// instance and material tables behind its RayQuery hit (see
		// VSM_ShadowResolve.hlsl). Unset, the slot's root CBV holds 0 and the
		// shader dereferences descriptor 0 -- which holds an SRV -- as a CBV
		// (GPU-based validation #939, ~3.5k per run).
		//
		// Set unconditionally rather than only when rtx_verify is on: it costs
		// one root CBV, and tying it to a runtime flag is how it went missing.
		context.graph->set_slot(SlotID::SceneData, compute);

		{
			Slots::Shadows::VSM::VSMShadowResolveIO io;
			io.GetBlocker_search_result() = data.VSM_BlockerSearchResult->texture_2d;
			compute.set(io);
		}

		// The verify ray is an inline RayQuery against the scene TLAS.
		bool rtx_capable = RenderSystem::get().get_device().is_ray_query_supported();
		bool rtx_verify  = rtx_capable && use_vsm_rtx_verify;

		{
			Slots::Shadows::VSM::VSMConstants constants;
			constants.GetActive_min()      = active_min;
			constants.GetActive_max()      = active_max;
			constants.GetPage_size()       = page_table.page_size;
			constants.GetPages_per_level() = page_table.clipmap.pages_per_level;
			constants.GetRtx_dual_blur()   = use_vsm_rtx_dual_blur ? 1 : 0;
			constants.GetUse_contact_shadow() = (use_vsm_contact_shadow && data.VSM_ContactShadow) ? 1 : 0;
			constants.GetLight_view()      = light_cam.get_view();

			for (int level = 0; level < page_table.clipmap.level_count; level++)
			{
				float2 origin = page_table.clipmap.grid_origin(level, cam_pos_ls);
				constants.GetLevel_info()[level] = float4(origin.x, origin.y, page_table.clipmap.page_world_size(level), 0.0f);
			}

			compute.set(constants);
		}

		if (rtx_verify)
		{
			// Same binding PassDefaults.cpp's RTXShadow::render uses --
			// Raytracing has its own dedicated Frame::DefaultLayout root-signature
			// slot, so this doesn't need a FrameGraph-tracked field on
			// VSM_ShadowResolve's own PassNode.
			auto& scene_ctx = context.graph->get_context<SceneInfo>();
			Slots::Raytrace::Raytracing rtx;
			rtx.GetScene() = scene_ctx.scene->raytrace_scene->get_handle();
			compute.set(rtx);
		}

		{
			Slots::Shadows::VSM::VSMTileListRead tiles;
			tiles.GetTiles() = data.VSM_LitTiles->structured_buffer;
			compute.set(tiles);
		}
		if (debug_pcss_stages >= 3.0f)
		{
			compute.set_pipeline<PSOS::Shadows::VSM::VSMFullLit>();
			compute.exec_indirect(lit_tiles_dispatch, 1);
		}

		{
			Slots::Shadows::VSM::VSMTileListRead tiles;
			tiles.GetTiles() = data.VSM_DarkTiles->structured_buffer;
			compute.set(tiles);
		}
		if (debug_pcss_stages >= 4.0f)
		{
			compute.set_pipeline<PSOS::Shadows::VSM::VSMFullShadow>();
			compute.exec_indirect(dark_tiles_dispatch, 1);
		}

		// Stage 2's own post-search confirmation -- a second, cheap full-lit
		// dispatch (same PSO as above, just a different list stage 2 built
		// after running the real search) for search_tiles that turned out
		// to need no work after all. See VSMSearchVerdictAppend's own
		// comment in vsm.prism.
		{
			Slots::Shadows::VSM::VSMTileListRead tiles;
			tiles.GetTiles() = data.VSM_ConfirmedLitTiles->structured_buffer;
			compute.set(tiles);
		}
		if (debug_pcss_stages >= 5.0f)
		{
			compute.set_pipeline<PSOS::Shadows::VSM::VSMFullLit>();
			compute.exec_indirect(confirmed_lit_tiles_dispatch, 1);
		}

		// The real blur target is VSM_BlurTiles now, not VSM_SearchTiles --
		// stage 2 already carved out whatever turned out fully confirmed
		// lit above, so this only ever launches over what's left.
		{
			Slots::Shadows::VSM::VSMTileListRead tiles;
			tiles.GetTiles() = data.VSM_BlurTiles->structured_buffer;
			compute.set(tiles);
		}
		if (debug_pcss_stages >= 6.0f)
		{
			compute.set_pipeline<PSOS::Shadows::VSM::VSMShadowBlur>(PSOS::Shadows::VSM::VSMShadowBlur::VsmRtxVerify.use(rtx_verify));
			compute.exec_indirect(blur_tiles_dispatch, 1);
		}
	};

	// ---- Combine lighting ------------------------------------------------

	// setup() is fully generated (vsm.prism's own [SetupCondition]).

	unshadowed_render = [](Passes::Shadows::VSM::VSM_Unshadowed::Context& data, FrameGraph::FrameContext& context)
	{
		GBuffer gbuffer = GBufferViewDesc::actualize(data);

		auto& compute = context.get_list()->get_compute();
		context.graph->set_slot(SlotID::FrameInfo, compute);

		Slots::Shadows::VSM::VSMLighting lighting;
		gbuffer.set_table(lighting.GetGbuffer());
		lighting.GetResult() = data.ResultTexture->rw_texture_2d;
		compute.set(lighting);

		compute.set_pipeline<PSOS::Shadows::VSM::VSMUnshadowed>();
		{
			PROFILE_GPU(L"vsm_unshadowed");
			compute.dispatch(context.graph->get_context<ViewportInfo>().frame_size, ivec2{ 16, 16 });
		}
	};

	skyambient_render = [](Passes::Shadows::VSM::SkyAmbient::Context& data, FrameGraph::FrameContext& context)
	{
		GBuffer gbuffer = GBufferViewDesc::actualize(data);

		auto& compute = context.get_list()->get_compute();
		compute.set_signature(Layouts::DefaultLayout);
		context.graph->set_slot(SlotID::FrameInfo, compute);

		Slots::Shadows::VSM::SkyAmbientData ambient;
		gbuffer.set_table(ambient.GetGbuffer());
		ambient.GetSky()    = data.sky_cubemap_filtered->texture_cube;
		ambient.GetSky_diffuse() = data.sky_cubemap_filtered_diffuse->texture_cube;
		ambient.GetResult() = data.ResultTexture->rw_texture_2d;
		compute.set(ambient);

		compute.set_pipeline<PSOS::Shadows::VSM::SkyAmbient>();
		{
			PROFILE_GPU(L"vsm_sky_ambient");
			compute.dispatch(context.graph->get_context<ViewportInfo>().frame_size, ivec2{ 16, 16 });
		}
	};

	combine_render = [this](Passes::Shadows::VSM::VSM_Combine::Context& data, FrameGraph::FrameContext& context)
	{
		GBuffer gbuffer = GBufferViewDesc::actualize(data);

		auto& list    = *context.get_list();
		auto& compute = list.get_compute();

		auto& caminfo = context.graph->get_context<CameraInfo>();
		auto  cam     = caminfo.cam;

		context.graph->set_slot(SlotID::FrameInfo, compute);

		Camera light_cam = make_light_view_camera(frame_light_pos);
		float2 cam_pos_ls = (float4(cam->position, 1) * light_cam.get_view()).xy;

		{
			Slots::Shadows::VSM::VSMLighting lighting;
			gbuffer.set_table(lighting.GetGbuffer());
			lighting.GetVsm_atlas()    = data.VSM_Atlas->texture_2d_array;
			lighting.GetPage_table()   = data.VSM_PageTable->texture_2d_array;
			lighting.GetPage_cameras() = data.VSM_PageCameras->structured_buffer;
			lighting.GetResult()       = data.ResultTexture->rw_texture_2d;
			lighting.GetBlue_noise()   = data.BlueNoise->texture_2d;
			if (data.ShadowMask)
				lighting.GetRtx_shadow_mask() = data.ShadowMask->texture_2d;
			compute.set(lighting);
		}

		{
			Slots::Shadows::VSM::VSMConstants constants;
			// Phase 5.7: the active window is two scalars, computed once per
			// frame in plan_frame() (via update_active_window()) -- get_vsm_level
			// walks exactly this contiguous range, finest (active_min) first.
			constants.GetActive_min()           = active_min;
			constants.GetActive_max()           = active_max;
			constants.GetPage_size()            = page_table.page_size;
			constants.GetPages_per_level()      = page_table.clipmap.pages_per_level;
			// RtxReference is only meaningful when ShadowMask actually exists
			// this frame (see m_combine_setup's builder.exists() guard) --
			// otherwise rtx_shadow_mask was never bound to anything real
			// above, so fall back to None rather than sending a value the
			// shader can't actually act on. HizClassify has no meaning here
			// at all (see VSMConstants.debug_view's own comment) -- send
			// None for that case too.
			constants.GetDebug_view() = (vsm_debug_view == Shadows::VSM::VSMDebugView::RtxReference && !data.ShadowMask)
				|| vsm_debug_view == Shadows::VSM::VSMDebugView::HizClassify
				? Shadows::VSM::VSMDebugView::None : vsm_debug_view;
			constants.GetLight_view()           = light_cam.get_view();

			for (int level = 0; level < page_table.clipmap.level_count; level++)
			{
				float2 origin = page_table.clipmap.grid_origin(level, cam_pos_ls);
				constants.GetLevel_info()[level] = float4(origin.x, origin.y, page_table.clipmap.page_world_size(level), 0.0f);
			}

			compute.set(constants);
		}

		// This pass only ever runs now when use_vsm_penumbra is off (see
		// m_combine_setup's own early-out), so VSMApplyCompute has only one
		// permutation left -- no VsmPenumbra selection needed any more.
		compute.set_pipeline<PSOS::Shadows::VSM::VSMApplyCompute>();
		compute.dispatch(context.graph->get_context<ViewportInfo>().frame_size, ivec2{ 16, 16 });
	};

	// ---- Debug tile-classification overlay (see vsm.prism's own PassNode
	// ---- comment) -- reads stage 1's real tile lists and paints over the
	// ---- already-shaded ResultTexture; only ever dispatched when the
	// ---- debug toggle is on.

	// setup() is fully generated (vsm.prism's own [SetupCondition]).

	debugoverlay_render = [this](Passes::Shadows::VSM::Dev::VSM_DebugClassifyOverlay::Context& data, FrameGraph::FrameContext& context)
	{
		auto& list    = *context.get_list();
		auto& compute = list.get_compute();
		compute.set_signature(Layouts::DefaultLayout);

		// Moved here from VSM_Combine's own combine_result -- see this
		// PassNode's own comment in vsm.prism. Full-screen, not tile-driven
		// (these two don't care which classify bucket a pixel landed in).
		// RtxReference only actually fires when ShadowMask exists this frame
		// (same builder.exists()-guarded case VSM_Combine used to handle) --
		// falls through to the tile-classify overlay (or does nothing, if
		// vsm_debug_view is HizClassify/None) rather than silently reading
		// an unbound texture on non-RTX hardware. vsm_debug_view being a
		// single-select enum makes do_page_grid/do_rtx_reference mutually
		// exclusive by construction now, not by convention.
		bool do_page_grid      = vsm_debug_view == Shadows::VSM::VSMDebugView::PageGrid;
		bool do_rtx_reference  = vsm_debug_view == Shadows::VSM::VSMDebugView::RtxReference && data.ShadowMask;
		bool do_contact_shadow = vsm_debug_view == Shadows::VSM::VSMDebugView::ContactShadow && use_vsm_contact_shadow && data.VSM_ContactShadow;
		if (do_page_grid || do_rtx_reference || do_contact_shadow)
		{
			GBuffer gbuffer = GBufferViewDesc::actualize(data);

			auto& caminfo = context.graph->get_context<CameraInfo>();
			auto  cam     = caminfo.cam;
			context.graph->set_slot(SlotID::FrameInfo, compute);

			Camera light_cam = make_light_view_camera(frame_light_pos);
			float2 cam_pos_ls = (float4(cam->position, 1) * light_cam.get_view()).xy;

			{
				Slots::Shadows::VSM::VSMLighting lighting;
				gbuffer.set_table(lighting.GetGbuffer());
				lighting.GetResult() = data.ResultTexture->rw_texture_2d;
				if (data.ShadowMask)
					lighting.GetRtx_shadow_mask() = data.ShadowMask->texture_2d;
				if (do_contact_shadow)
					lighting.GetContact_shadow() = data.VSM_ContactShadow->texture_2d;
				compute.set(lighting);
			}
			{
				Slots::Shadows::VSM::VSMConstants constants;
				constants.GetActive_min()      = active_min;
				constants.GetActive_max()      = active_max;
				constants.GetPage_size()       = page_table.page_size;
				constants.GetPages_per_level() = page_table.clipmap.pages_per_level;
				constants.GetLight_view()      = light_cam.get_view();
				for (int level = 0; level < page_table.clipmap.level_count; level++)
				{
					float2 origin = page_table.clipmap.grid_origin(level, cam_pos_ls);
					constants.GetLevel_info()[level] = float4(origin.x, origin.y, page_table.clipmap.page_world_size(level), 0.0f);
				}
				compute.set(constants);
			}

			if (do_page_grid)
				compute.set_pipeline<PSOS::Shadows::VSM::Dev::VSMDebugOverlayPageGrid>();
			else if (do_contact_shadow)
				compute.set_pipeline<PSOS::Shadows::VSM::Dev::VSMDebugOverlayContactShadow>();
			else
				compute.set_pipeline<PSOS::Shadows::VSM::Dev::VSMDebugOverlayRtxReference>();
			compute.dispatch(context.graph->get_context<ViewportInfo>().frame_size, ivec2{ 16, 16 });
			return;
		}

		if (vsm_debug_view != Shadows::VSM::VSMDebugView::HizClassify)
			return;

		{
			Slots::Shadows::VSM::VSMLighting lighting;
			// The tile overlays below don't read the GBuffer, but a nested table
			// can't be left unbound.
			GBufferViewDesc::actualize(data).set_table(lighting.GetGbuffer());
			lighting.GetResult() = data.ResultTexture->rw_texture_2d;
			compute.set(lighting);
		}

		{
			Slots::Shadows::VSM::VSMTileListRead tiles;
			tiles.GetTiles() = data.VSM_LitTiles->structured_buffer;
			compute.set(tiles);
		}
		compute.set_pipeline<PSOS::Shadows::VSM::Dev::VSMDebugOverlayLit>();
		compute.exec_indirect(lit_tiles_dispatch, 1);

		{
			Slots::Shadows::VSM::VSMTileListRead tiles;
			tiles.GetTiles() = data.VSM_DarkTiles->structured_buffer;
			compute.set(tiles);
		}
		compute.set_pipeline<PSOS::Shadows::VSM::Dev::VSMDebugOverlayDark>();
		compute.exec_indirect(dark_tiles_dispatch, 1);

		{
			Slots::Shadows::VSM::VSMTileListRead tiles;
			tiles.GetTiles() = data.VSM_ConfirmedLitTiles->structured_buffer;
			compute.set(tiles);
		}
		compute.set_pipeline<PSOS::Shadows::VSM::Dev::VSMDebugOverlayConfirmedLit>();
		compute.exec_indirect(confirmed_lit_tiles_dispatch, 1);

		{
			Slots::Shadows::VSM::VSMTileListRead tiles;
			tiles.GetTiles() = data.VSM_BlurTiles->structured_buffer;
			compute.set(tiles);
		}
		{
			// Only the SRV field is meaningful here -- CS_OVERLAY_BLUR never
			// writes shadow_result, it writes through VSMLighting's own
			// `result` field instead (bound above), same as every other
			// entry point in this file.
			Slots::Shadows::VSM::VSMShadowResolveIO io;
			io.GetBlocker_search_result() = data.VSM_BlockerSearchResult->texture_2d;
			compute.set(io);
		}
		compute.set_pipeline<PSOS::Shadows::VSM::Dev::VSMDebugOverlayBlur>();
		compute.exec_indirect(blur_tiles_dispatch, 1);
	};

	// ---- Depth analysis (feeds active_min's hysteresis, see update_active_window()) --

	// setup() is fully generated (vsm.prism's own [RunAlways]).

	depth_analysis_render = [this](Passes::Shadows::VSM::VSM_DepthAnalysis::Context& data, FrameGraph::FrameContext& context)
	{
		GBuffer gbuffer = GBufferViewDesc::actualize(data);

		auto& command_list = context.get_list();
		auto& compute = command_list->get_compute();
		auto& copy    = command_list->get_copy();

		compute.set_signature(Layouts::DefaultLayout);
		// The shader reads GetFrameInfo().GetCamera() for InvViewProj/
		// Position/Proj -- without this, that slot is never bound for this
		// pass's compute context and the shader reads whatever garbage was
		// last there, so world_texel_size comes out NaN/Inf-ish and never
		// improves the FLT_MAX clear value via InterlockedMin (its bit
		// pattern sorts above FLT_MAX's). Confirmed via diagnostic logging:
		// the readback callback fired correctly, but the value never moved
		// even standing right up against geometry -- this was why.
		context.graph->set_slot(SlotID::FrameInfo, compute);

		// No manual transitions anywhere in this pass -- update(), set(),
		// and read()/read_buffer() all self-transition internally
		// (confirmed by reading their implementations: update_buffer/
		// read_buffer both call base.add_resource_usage(...) themselves; set()'s
		// self-tracking is already noted elsewhere in this file, "graphics.
		// set() tracks the read state for this SRV bind itself"). Adding
		// redundant manual transitions to the same states right before each
		// call was the actual bug here: the readback callback never fired
		// at all (confirmed via diagnostic logging) until these were
		// removed -- this codebase's op-batching layer has hit exactly this
		// class of same-state-transition-elision bug before.

		// Clear to FLT_MAX's bit pattern so this frame's first InterlockedMin
		// always improves it -- 0 would read back as an impossibly tiny
		// texel size (0 sorts below every real positive float's bit
		// pattern), spuriously activating every adaptive tier.
		{
			uint32_t flt_max_bits = 0x7F7FFFFFu;
			copy.update(*data.VSM_DepthAnalysisResult, 0, std::span{ &flt_max_bits, 1 });
		}

		{
			Slots::Shadows::VSM::VSMDepthAnalysis analysis;
			gbuffer.set_table(analysis.GetGbuffer());
			analysis.GetResult() = data.VSM_DepthAnalysisResult->rw_structured_buffer;
			compute.set(analysis);
		}
		compute.set_pipeline<PSOS::Shadows::VSM::VSMDepthAnalysis>();

		// Full-frame-covering dispatch; the shader's own bounds check keeps
		// only the central 50% region's threads doing real work, so this
		// doesn't need to precompute/match that region on the CPU side too.
		compute.dispatch(context.graph->get_context<ViewportInfo>().frame_size, ivec2(8, 8));

		copy.read<uint>(*data.VSM_DepthAnalysisResult, 0, 1, [this](std::span<uint> result)
		{
			measured_texel_size_bits.store(result[0], std::memory_order_relaxed);
		});
	};
}
