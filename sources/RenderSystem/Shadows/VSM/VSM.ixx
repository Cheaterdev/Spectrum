export module Graphics:VSM;

import :Materials.ShaderMaterial;
import :Camera;
import :Scene;
import :EngineAssets;
import :FrameGraphContext;
import :BRDF;
import :VSMClipmap;
import :VSMPageTable;
import :VSMInvalidationTracker;

import FrameGraph;
import HAL;
import Generated.Shadows.VSM.Common;
import Generated.Shadows.VSM.Dev.Passes;
import Generated.Shadows.VSM.Passes;

// Virtual Shadow Map: directional-light clipmap, Phase 1a.
//
// Structural mirror of PSSM (sources/RenderSystem/Shadows/PSSM/PSSM.ixx) -- same
// setup_func/render_func wiring pattern into MainPipeline -- but rendering a
// fixed set of clipmap levels into a shared physical atlas instead of a
// fixed set of cascades into a Texture2DArray. PSSM itself is untouched;
// this is a fully parallel, separately-registered pass set (construction-
// time toggle in main.cpp decides which one is actually instantiated).
//
// Phase 5.8: VSM_RenderPages is a SINGLE pass, not one per level -- plan_frame()
// builds a flat list of per-(level,mesh) indirect draw entries
// (Table::Shadows::VSM::VSMDispatchCommandData, one DispatchMesh's worth of threadgroups
// each) and the pass issues exactly one exec_indirect() call over all of
// them, replacing the old "for level { for mesh { dispatch_mesh() } }" CPU
// loop. MaxLevels (26) is still the fixed, generously-sized STORAGE budget
// (level_info[]/page-table array sizing); the actually-active contiguous
// sub-range [active_min, active_max] is computed every frame (Phase 5.7)
// and determines which levels actually contribute entries this frame.
export class VSM : public VariableContext
{
public:
	// Runtime A/B toggle for measuring Hi-Z occlusion culling's real cost:
	// when false, plan_level() forces every resident page's skip_occlusion
	// bit (the AS then never consults the pyramid, same as a page with no
	// valid history) and renderpages_render skips rebuilding it entirely
	// -- no copy/downsample dispatches at all, not just an untested pyramid.
	Variable<bool> hiz_culling_enabled = { true, "Hi-Z culling", this };

	// Runtime A/B toggle between the fixed single-tap 3x3 hardware-PCF grid
	// (get_shadow_vsm's default path) and the PCSS-style blocker-search +
	// penumbra-scaled variant (VSM_impl.hlsl, gated by VSM_PENUMBRA) -- picks
	// which VSMApplyCompute PSO permutation gets bound in combine_render.
	// Off: VSM_Unshadowed lights the scene instead (no shadows).
	Variable<bool> enabled = { true, "Enabled", this };
	// Debug aid for bisecting a GPU fault in the penumbra path: how many of its stages record. 1 = classify,
	// 2 = + blocker search, then the resolve's dispatches one by one: 3 = + lit tiles, 4 = + dark tiles,
	// 5 = + confirmed-lit tiles, 6 = + blur tiles (everything).
	Variable<float> debug_pcss_stages = { 6.0f, "Debug: PCSS stages", this, 0.0f, 6.0f };
	Variable<bool> use_vsm_penumbra = { true, "PCSS penumbra", this };

	// Runtime toggle for the RTX blocker-distance verification ray (Phase
	// 5.18 Part B) -- only has any effect when use_vsm_penumbra is also on
	// and the device supports RTX (both checked in combine_render before
	// selecting the VsmRtxVerify PSO permutation). Off by default: new,
	// unvalidated, same cautious rollout as use_vsm_penumbra above.
	Variable<bool> use_vsm_rtx_verify = { true, "RTX blocker verify", this };

	// Runtime A/B switch for the quad-shared blocker search (splits the 16
	// Poisson-disc taps 4-per-thread across each 2x2 pixel quad instead of
	// every pixel doing all 16, merged via QuadReadAcrossX/Y/Diagonal).
	// Off by default -- new, not yet visually/perf verified against the
	// original full-per-pixel search, same cautious rollout as
	// use_vsm_rtx_verify above.
	Variable<bool> use_vsm_quad_blocker_search = { false, "Quad-shared blocker search", this };

	// Discards a blocker-search candidate whose reconstructed world position
	// falls behind the receiver's own tangent plane (point+normal
	// hemisphere) before it can count as a blocker -- fixes a near-two-
	// sided-floor-at-grazing-sun case where the shadow map records a nearly
	// coplanar/self-referential "blocker" that passes the plain depth
	// compare without being a real occluder. On by default -- cheap (two
	// cross products per receiver, one dot product per surviving tap), but
	// new enough to want an easy A/B disable if the tangent-basis
	// reconstruction (VSM_impl_search.hlsl) turns out subtly wrong for some
	// geometry.
	Variable<bool> use_vsm_hemisphere_cull = { true, "Hemisphere-cull blocker search", this };

	// Only meaningful when use_vsm_rtx_verify is also on. false = single
	// blur pass (uses the RTX-verified distance when the ray hit something,
	// VSM's own estimate otherwise -- cheaper). true = blur both distances
	// and take min() of the two resulting shadow values -- pricier (an
	// extra 16-tap blur whenever the ray hits) but confirmed visually to
	// remove the bright spots a single blended estimate left between
	// overlapping penumbras. Defaults to the confirmed-better option since
	// this is a quality/perf choice, not an unvalidated-math gate like the
	// two toggles above.
	Variable<bool> use_vsm_rtx_dual_blur = { true, "RTX verify: dual blur + min()", this };

	// Runtime A/B toggle for the min/max Hi-Z blocker-search classification
	// (Phase 5.18 Part A): when on, vsm_search_blocker checks the
	// receiver's own page pyramid first and skips the 16-tap search
	// entirely for pixels it can already answer confidently (nothing in
	// range can block / everything in range blocks). Pure perf lever --
	// shouldn't change the shadow's appearance, only its cost -- default
	// on, but kept switchable for A/B measurement against the un-optimized
	// search.
	Variable<bool> use_vsm_hiz_blocker_classify = { true, "Hi-Z blocker classify", this };

	// Runtime A/B switch between VSMDepthDraw and VSMDepthDrawConservative
	// (vsm.prism) -- conservative rasterization is a PSO-creation-time
	// rasterizer-state field, not settable per-draw, so the toggle picks
	// between two compiled PSOs at bind time (renderpages_render) rather
	// than a shader #define permutation. Aimed at thin/sparse geometry
	// (chain-link, leaf edges) that can fall entirely between a triangle's
	// rasterized samples and cast no shadow at all. Off by default -- new,
	// unvalidated, same cautious rollout as this file's other toggles; only
	// affects the opaque VSMDepthDraw path, not per-material alpha-cutout PSOs.
	Variable<bool> use_vsm_conservative_raster = { false, "Conservative rasterization", this };

	// The gather tests only the meshes the scene BVH leaves inside each level's light-space rectangle instead of
	// every mesh of the scene against every level. Off scans the whole list.
	Variable<bool> use_scene_bvh = { true, "Scene BVH", this };

	// Debug-only: VSM_BlockerSearchResult and VSM_ContactShadow are freshly
	// (re)allocated resources each frame, only ever written for the pixels
	// their own dispatch actually covers -- everything else is whatever
	// garbage the frame-graph's aliasing allocator left there, harmless
	// since nothing reads outside the written region, but it reads as
	// uninitialized noise in a GPU capture/debugger. Off by default (a real,
	// if small, per-frame clear cost); on makes both buffers legible when
	// inspecting them directly.
	Variable<bool> use_vsm_debug_clear_unwritten = { false, "Debug: clear unwritten buffers", this };

	// Master switch for VSM_ScreenSpaceShadow (see its own comment in
	// vsm.prism). Off: the pass doesn't run at all (its own setup() returns
	// false, matching use_vsm_penumbra's own gate) -- no dispatch, no
	// VSM_ContactShadow resource created, no descriptor bound in
	// CS_SHADOW_BLUR. On by default now that it's validated.
	Variable<bool> use_vsm_contact_shadow = { true, "Contact shadows", this };

	// VSMScreenSpaceShadowParams::surface_thickness -- Bend's own
	// SurfaceThickness (see SS_Shadow.prism's own field comment): assumed
	// thickness of each pixel for shadow-casting, as a fraction of the
	// sample-to-far-clip depth range. Controls how wide/far a contact
	// shadow reads -- scene-depth-scale-sensitive enough to want live
	// tuning rather than a rebuild. Same starting value as SS_Shadow.prism's
	// own documented default.
	Variable<float> vsm_contact_shadow_thickness = { 0.005f, "Contact shadow thickness", this, 0.001f, 0.01f };

	// Single-select debug view (Shadows::VSM::VSMDebugView, a SIG enum shared verbatim
	// with the shader side -- see VSMConstants.debug_view's own comment in
	// vsm.prism). Replaces three separate bools that were always meant to be
	// mutually exclusive:
	//   None         -- normal shading, no debug view.
	//   PageGrid      -- colors every pixel by clipmap level (one flat hue
	//                    per level) with a checkerboard darkening by page
	//                    position within that level, so page/level SEAMS
	//                    are directly visible.
	//   RtxReference  -- displays RTXShadow's own (denoised) full-RT shadow
	//                    mask directly as grayscale, in place of VSM's
	//                    normal lit output -- a reference to compare VSM's
	//                    quality/performance against. RTXShadow already
	//                    runs unconditionally every frame on RTX-capable
	//                    hardware (see PassDefaults.cpp), independent of
	//                    PSSM/VSM, so no extra pass wiring is needed beyond
	//                    reading its output.
	//   HizClassify   -- (VSM_DebugClassifyOverlay, penumbra-on only) shows
	//                    which tile bucket, and within blur_tiles which
	//                    per-pixel sentinel, each pixel actually resolved
	//                    through, instead of just the shadow result --
	//                    bright green = lit_tiles (stage 1's cheap
	//                    classify), bright blue = dark_tiles (stage 1),
	//                    cyan = confirmed_lit_tiles (stage 2's post-search
	//                    "turned out lit after all"). blur_tiles gets no
	//                    flat color: dark green/dark blue mark individual
	//                    pixels within a dispatched blur tile that STILL
	//                    resolved via a sentinel, and anything left
	//                    unmarked is a genuine real blocker -- the real
	//                    blurred shadow shows through there unmodified.
	//                    Grew out of live debugging a real coverage-gap bug
	//                    in the classification itself -- kept as a
	//                    permanent view since it's generally useful for
	//                    judging how much of the frame each stage of the
	//                    optimization actually covers.
	Variable<Shadows::VSM::VSMDebugView> vsm_debug_view = { Shadows::VSM::VSMDebugView::None, "Debug view", this };
private:
	// Tracks the previous frame's toggle state so plan_frame() can detect
	// an off->on transition and force a full pyramid rebuild -- see its
	// use there.
	bool hiz_culling_enabled_prev = true;
public:

	// Phase 5.7: one unified storage budget, no more separate "regular ring"
	// / "adaptive tier" split. level_zero_slot is the fixed index whose size
	// equals VSMClipmap::base_page_world_size; slots below are finer, above
	// are coarser (see VSMClipmap::page_world_size). Keep MaxLevels in step
	// with VSMConstants::level_info[26] (Phase 5.8: no longer also a
	// [Multiple=N] PassNode budget -- VSM_RenderPages is a single pass now).
	// .prism-declared (vsm.prism's const_definition) so VSM_DispatchCommands'
	// own [Size=...] in the same .prism, and VSMInvalidationTracker.ixx's own
	// copy, can't drift from this one.
	static constexpr int max_levels = Constants::Shadows::VSM::MaxLevels;
	static constexpr int level_zero_slot = 12;
	static constexpr int max_pages_per_level = 16;   // 4x4, matches VSMClipmap::pages_per_level
	static constexpr int max_pages = max_levels * max_pages_per_level;
	// Upper bound on per-frame (active level x scene mesh) indirect draw
	// entries -- generous, not a measured real number (mirrors
	// physical_page_count's "moderate bump" philosophy). If a scene's mesh
	// count x active level count ever exceeds this, entries are clamped and
	// logged once per episode rather than overflowing the buffer.
	static constexpr int max_dispatch_entries = Constants::Shadows::VSM::MaxDispatchEntries;
	// VSM_Atlas's logical slice count, decoupled from physical_page_count
	// (the real, elastic VRAM budget -- see VSMPageTable's map/unmap
	// tracking). D3D12_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION is 2048, the
	// hardware ceiling for a Texture2DArray's ArraySize -- since VSM_Atlas
	// is a reserved resource now, an unused slice costs nothing but the
	// tiny per-slice tile bookkeeping, so there's no reason to size it any
	// smaller than the API allows.
	static constexpr int max_physical_slots = 2048;

private:
	HAL::Texture::ptr vsm_atlas_tex;

	// Phase 5.18 Part A follow-up: indirect dispatch args for the five tile
	// lists (stage 1's lit/dark/search, stage 2's confirmed_lit/blur), owned
	// by VSM directly instead of being FrameGraph resources rebuilt by a
	// tiny InitDispatch compute shader every frame. Lazily created once
	// (m_blockerclassify_setup, same null-check-and-create shape
	// vsm_atlas_tex already uses) and pre-initialized to {0,1,1} exactly the
	// way Graph::indirect_dispatch_args is -- render() then only ever
	// overwrites the 4-byte thread_group_count_x with the matching
	// AppendStructuredBuffer's own counter via a plain copy_buffer (see
	// PassDefaults.cpp's ShadowsFlowNode for the same pattern already in
	// production elsewhere in this codebase), Y/Z staying 1 forever.
	HAL::StructuredBufferView<DispatchArguments> lit_tiles_dispatch;
	HAL::StructuredBufferView<DispatchArguments> dark_tiles_dispatch;
	HAL::StructuredBufferView<DispatchArguments> search_tiles_dispatch;
	HAL::StructuredBufferView<DispatchArguments> confirmed_lit_tiles_dispatch;
	HAL::StructuredBufferView<DispatchArguments> blur_tiles_dispatch;

	// Phase 5.19: alpha-cutout material routing. Fixed pool of 8 VSM-owned
	// bucket buffers, lazily created once (same null-check-and-create shape
	// as the tile-dispatch-args members above) and reused across however
	// many batches of <=8 distinct transparent-material pipelines the scene
	// actually has this frame -- mirrors MeshRenderer's own commands_buffer[8]
	// pool. Sized much smaller than MaxDispatchEntries: scoped to whichever
	// meshes belong to ONE material at a time, not the whole scene.
	static constexpr int max_material_dispatch_entries = 512;
	HAL::StructuredBufferView<DrawMeshCommand> vsm_material_commands_buffer[8];

	VSMPageTable page_table;
	VSMInvalidationTracker tracker;

	// Last world bounds marked dirty for each tracked object (see
	// attach_scene()) -- a fast-moving object can leave a page's footprint
	// entirely between two move events, so its OLD bounds need marking too,
	// not just its current ones, or the vacated page's stale shadow content
	// never gets invalidated. Scene events can fire from arbitrary threads.
	std::mutex bounds_mutex;
	std::unordered_map<SceneObject*, std::pair<vec3, vec3>> last_marked_bounds;

	std::mutex pos_mutex;
	float3 position;

	// Per-frame snapshot of `position`, taken once at the top of plan_frame()
	// and used by EVERY consumer for the rest of the frame (page planning, the
	// per-page rasterization cameras in renderpages_render, and the
	// light_view uploaded for sampling in combine_render).
	//
	// These three used to call get_position() independently. set_position() is
	// driven from the UI thread, so while the light is being dragged the three
	// reads can each observe a DIFFERENT direction within one frame: pages get
	// planned in one light basis, rasterized in a second, and sampled in a
	// third. The resulting mismatched depth content is then cached forever --
	// dirty_mask returns to 0 as soon as the light stops moving, so nothing
	// ever redraws it (confirmed live: resident=28 dirty=0 held for 20+
	// seconds while shadows stayed visibly wrong). That's why shadows were
	// correct the first time through a given light direction but permanently
	// broken after sweeping the light around and coming back.
	//
	// plan_frame() runs in Graph::compile()'s pre_run -- single-threaded and
	// strictly before any pass's render() -- so a snapshot taken there is
	// stable and consistent for the whole frame.
	float3 frame_light_pos;

	// Page cameras' Z near/far come from these fixed constants instead of
	// a fresh per-frame bounds_all.znear/zfar (see plan_frame() -- XY
	// still comes from the real per-frame bounds_all/scene bounds, ONLY Z
	// is overridden; this must never affect which pages are needed, just
	// the depth-buffer scale their content is stored at). Every page
	// camera in the whole system needs the SAME Z range for their stored
	// NDC-Z values to be directly comparable across pages/levels rendered
	// on different frames -- a per-frame-recomputed range (drawn from
	// scene->get_min()/get_max(), which shifts slightly whenever any
	// dynamic object moves) let two pages disagree on Z scale depending on
	// which frame each last happened to render, surfacing live as flatly
	// wrong (not just stale) Hi-Z classification results right at page
	// seams. Deliberately NOT derived from the current scene's own bounds
	// at all (not even once, lazily) -- a scene loaded later/bigger than
	// whatever was first measured would either get clipped (too narrow)
	// or force a value change that invalidates every already-rendered
	// page's stored depth with nothing currently set up to rebuild them.
	// Fixed, generous constants sidestep both: pick a range comfortably
	// larger than any expected scene once, tune here if a much bigger
	// scene needs more room -- costs some reversed-Z precision headroom,
	// not correctness.
	static constexpr float vsm_light_z_near = -2000.0f;
	static constexpr float vsm_light_z_far  = 5000.0f;

	// Phase 5.8 note: VSM_RenderPages is a single pass now, not one Multiple-
	// slot instance per level, so the original concurrency hazard here (two
	// levels' render() callbacks racing over the same slot) no longer
	// applies literally -- but the underlying reason plan_frame() exists is
	// unchanged: allocation decisions (which page gets a physical slot when
	// demand exceeds supply, priority-stealing across levels) still need to
	// be fully resolved BEFORE any GPU commands referencing slot assignments
	// are built, since the single render() call now builds ALL levels'
	// indirect draw entries in one pass and can't discover a slot changed
	// out from under it mid-build. Single-threaded, once-per-frame,
	// strictly before render() runs is still the right place for this.
	//
	// So all of that moves to plan_frame(), a Graph::add_slot_generator
	// callback (see main.cpp) that runs once per frame, single-threaded,
	// strictly before any pass's render() is dispatched to the thread pool
	// (Graph::compile() finishes -- including every pre_run entry -- before
	// Graph::render() begins). Every level is planned there, finest first,
	// so a fine level always gets first pick of a free slot and may steal
	// from an already-resident but strictly coarser page if none are free;
	// a coarser level then simply sees that page as gone and requests a
	// fresh one. No page ever changes owner while any level's render() is
	// running, so nothing here needs a lock.
	struct LevelPlan
	{
		std::array<int, max_pages_per_level> slots{};
		uint32_t resident_mask       = 0;
		uint32_t newly_allocated_mask = 0;
		uint32_t dirty_mask          = 0;
		uint32_t skip_occlusion_mask = 0;
		float2   origin{};
		box      bounds_all{};
		bool     row_changed = false;
		// False until plan_frame() has run at least once for this level
		// (e.g. level_count < MaxLevels leaves the rest never planned).
		bool     valid = false;
	};
	std::array<LevelPlan, max_levels> level_plans;

	// "Is this the first time / has the clipmap grid recentered" tracking,
	// and last frame's local->slot assignment (to know whether the
	// indirection row needs rewriting -- not just on recenter, but also
	// when residency culling flips a cell in/out or a priority steal
	// reassigns a slot this level was pointing at). Both read and written
	// only from plan_frame(), which is single-threaded, so no lock needed.
	std::array<bool, max_levels>   level_initialized{};
	std::array<float2, max_levels> cached_origin{};
	std::array<std::array<int, max_pages_per_level>, max_levels> cached_slots{};

	// Scene-dirty bits for pages that aren't resident yet (not needed this
	// frame, or needed but the pool was exhausted) -- held here directly
	// instead of being bounced back through VSMInvalidationTracker every
	// frame. The tracker's take_dirty() is destructive-on-read, so routing
	// these bits back into it via mark_pages() just to have them read right
	// back out next frame (since resident_mask hasn't changed) was a
	// permanent no-op busy-loop for any page outside the current frustum --
	// confirmed live (scene_mask sitting at a fixed nonzero value for an
	// entire session). Cleared for exactly the bits that become resident
	// each frame (folded into scene_mask there); otherwise persists untouched.
	std::array<uint32_t, max_levels> pending_scene_mask{};

	// Light direction/position isn't a Scene event -- set_position() (driven
	// by the sun-direction UI control) doesn't touch the scene at all, so
	// VSMInvalidationTracker never sees it. Without this, a light change
	// wouldn't just leave shadows stale: VSM_Combine picks pages using the
	// *current* light-space projection while sampling depth data rendered
	// under whatever light direction was active last time that page
	// rendered -- a real mismatch, not just staleness.
	//
	// Set atomically in set_position (guarded by pos_mutex) since the UI
	// thread can call it concurrently with plan_frame() reading it; read
	// and cleared once per level, per frame, in plan_frame().
	std::array<bool, max_levels> light_change_pending{};

	// Logical clock for VSMPageTable's LRU touch/eviction (used to break
	// ties among multiple steal candidates -- see acquire_slot_with_priority).
	// One per frame now (plan_frame() runs single-threaded), not per level.
	uint64_t frame_id = 0;

	// Diagnostics for allocate_or_touch failing closed (no free slot AND
	// nothing coarser to steal from -- see VSMPageTable's class comment).
	// Set true on the first failed allocation, cleared on the next
	// successful one, so plan_frame() can log the start of an exhaustion
	// episode without spamming once per failed cell per frame. Only ever
	// touched from plan_frame() (single-threaded), atomic only so a future
	// debug UI could read them from another thread without racing.
	std::atomic<bool>     allocation_exhausted{ false };
	std::atomic<uint64_t> total_failed_allocations{ 0 };

	// Phase 5.7: the active range is two committed scalars, not a per-level
	// flag -- activation is always a contiguous [active_min, active_max]
	// (never a gap in the middle). active_max is a correctness floor (must
	// cover the camera's z_far, or a visible patch of frustum goes
	// unshadowed) so it grows instantly and only shrinks after a debounce;
	// active_min is a quality knob (driven by the depth-analysis MIN-texel
	// signal, same as Phase 5.6's tiers) with the same instant-grow/
	// debounced-shrink shape. See update_active_window().
	static constexpr int shrink_frames = 90; // biased toward staying active -- flapping is worse than a few extra frames of unnecessary coverage
	int active_min = level_zero_slot;
	int active_max = level_zero_slot;
	int min_shrink_run = 0;
	int max_shrink_run = 0;

	// Written from VSM_DepthAnalysis's GPU->CPU readback callback (may fire
	// on a different thread than plan_frame()'s single-threaded pre_run --
	// see VSM_DepthAnalysis.cpp), read once per frame in plan_frame().
	// Starts at FLT_MAX's bit pattern ("nothing needs to be finer yet") so
	// a cold start before the first real measurement arrives doesn't
	// spuriously activate a tier.
	std::atomic<uint32_t> measured_texel_size_bits{ 0x7F7FFFFFu };

	// Phase 5.12: one entry per active+dirty LEVEL this frame (bounded by
	// level count, not mesh count), built in VSM_GatherDispatch's render()
	// and uploaded to VSM_LevelDispatchInfo -- the GPU gather compute shader
	// tests every scene mesh's AABB against every entry and appends the
	// actual per-(level,mesh) VSMDispatchCommandData entries itself.
	// Rebuilt fresh every frame, same as the old m_dispatch_entries it
	// replaces.
	std::vector<Table::Shadows::VSM::VSMLevelDispatchInfo> level_dispatch_info;
	// Created on first use: the device is not up when this class is constructed.
	std::unique_ptr<SceneBvhCuller> bvh_culler;

	// "Quanta draw" for the shadow pages (VSMDepthDraw's Quanta permutation): decided once per frame in
	// plan_frame(), because the gather and the draw passes must agree on it. The cut a cached page was drawn with
	// depends on which of the mesh's pages were resident then, so each mesh's cut generation
	// (Quanta::Resident::cut_generation) is kept and the pages of a mesh whose generation moved are redrawn.
	bool  frame_quanta = false;
	float frame_quanta_lod_px = 0;
	std::unordered_map<const void*, uint32_t> quanta_cut_generations;
	void mark_world_bounds(vec3 world_min, vec3 world_max);
	void invalidate_quanta_cuts(Scene& scene);

	// Phase 5.13: every per-slot view VSM_RenderPages' render() would
	// otherwise call create_2d_slice() for -- once per dirty page, every
	// frame, for the atlas DSV clear -- is instead built ONCE, eagerly,
	// for every physical slot, from the engine's permanent descriptor
	// storage (Device::get_static_gpu_data(), not the per-frame resettable
	// one create_2d_slice normally allocates from). A slot's subresource
	// identity never changes -- only which logical page currently owns it
	// does -- so these views stay valid for the whole lifetime of
	// VSM_Atlas. Built on VSM_RenderPages' first real render()
	// (data.VSM_PageHiZ doesn't exist before its own setup() runs, so this
	// can't happen at VSM construction time); see build_slot_views().
	// Phase 5.17: VSM_RenderPages (direct queue) and VSM_HiZRebuild (async
	// compute queue) now record on genuinely different threads -- the GPU-
	// level dependency via VSM_Atlas guarantees the *GPU work* orders
	// correctly, but says nothing about which pass's render() callback the
	// CPU records FIRST. A plain bool "built" flag raced (confirmed live:
	// a null-deref crash the very first frame VSM_HiZRebuild had real work,
	// landing right where it first touched atlas_array_view -- built by
	// VSM_RenderPages' render(), which this assumed always ran first).
	// std::call_once makes "build lazily, exactly once, safe from either
	// thread" actually true instead of assumed.
	std::once_flag atlas_views_once;
	std::vector<HAL::Texture2DView> atlas_slot_views; // [slot], DSV clear only

	// Phase 5.14: batched Hi-Z copy source, narrowed to physical_page_count
	// slices -- NOT VSM_Atlas's own base handler view, which spans the
	// full max_physical_slots=2048 reserved-resource array. Originally narrowed
	// to dodge HAL::Transitions::stop_using()'s O(subresources in view) x
	// O(total resource subresource count) teardown cost (~2ms/call on the
	// wide view); stop_using() has since been removed entirely (it only fed
	// a dead split-barrier mechanism),
	// so that specific cost no longer applies, but the narrower binding is
	// still the right shape for this dispatch. See build_slot_views().
	HAL::Texture2DView atlas_array_view;

	// Phase 5.14: the Hi-Z pyramid rebuild is batched across every dirty
	// page at once (one dispatch per mip level, not one per dirty page per
	// mip). Array-spanning (every physical slot at once) but narrowed to
	// exactly ONE mip per entry -- both SRV and UAV -- instead of
	// VSM_PageHiZ's base handler view, which spans the WHOLE mip chain
	// (pyramid_mip_count x physical_page_count subresources). Same
	// stop_using()-avoidance reasoning as atlas_array_view above (see that
	// comment); stop_using() is gone now, but this stayed narrow since it's
	// rebound on every one of the pyramid_mip_count-1 downsample dispatches,
	// not just once. Phase 5.17: only VSM_HiZRebuild's render() ever touches
	// this now (the whole rebuild moved there), so it doesn't need the
	// cross-pass synchronization atlas_views_once exists for -- but it's
	// still built lazily via its own once_flag for the same "exactly once"
	// guarantee, cheap insurance against a future second caller.
	std::once_flag page_hiz_views_once;
	std::vector<HAL::Texture2DView> page_hiz_mip_array_views; // [mip]

	// Builds atlas_slot_views/atlas_array_view -- needs only vsm_atlas_tex,
	// no pass Context, so it's callable identically from either
	// VSM_RenderPages' or VSM_HiZRebuild's render() (both need
	// atlas_array_view; only VSM_RenderPages needs atlas_slot_views for its
	// per-dirty-page DSV clears). Thread-safe via atlas_views_once -- see
	// its declaration for why that's required, not just tidy.
	void build_atlas_views();

	// Builds page_hiz_mip_array_views from VSM_HiZRebuild's OWN Context
	// (that PassNode need()s VSM_PageHiZ too, alongside VSM_RenderPages,
	// which still create()s it for the once-ever cold-start clear -- see
	// vsm.prism's VSM_HiZRebuild comment).
	void build_page_hiz_views(Passes::Shadows::VSM::VSM_HiZRebuild::Context& data, int pyramid_mip_count);

	Passes::Shadows::VSM::VSM_GatherDispatch::render_func_type gatherdispatch_render;

	Passes::Shadows::VSM::VSM_RenderPages::render_func_type renderpages_render;

	// Phase 5.17: split off VSM_RenderPages so the per-frame Hi-Z pyramid
	// rebuild (copy + downsample dispatches) runs on the async compute
	// queue instead of serializing into VSM_RenderPages' own direct-queue
	// pass -- nothing else this frame reads VSM_PageHiZ, only next frame's
	// draw does. See vsm.prism's VSM_HiZRebuild PassNode comment.
	Passes::Shadows::VSM::VSM_HiZRebuild::render_func_type hizrebuild_render;

	// Phase 5.18 Part A follow-up (take 4): groupshared tile classification,
	// three stages -- see vsm.prism's own PassNode comments (VSM_BlockerClassify,
	// VSM_BlockerSearch, VSM_ShadowResolve) for the full design and the
	// root-cause finding (VoxelGIGraph's VoxelCombine precedent) that shaped
	// it. Registered in order ahead of VSM_Combine in main_pipeline.prism's pipeline
	// listing.
	Passes::Shadows::VSM::VSM_BlockerClassify::render_func_type blockerclassify_render;

	Passes::Shadows::VSM::VSM_BlockerSearch::render_func_type blockersearch_render;

	Passes::Shadows::VSM::VSM_ScreenSpaceShadow::render_func_type screenspaceshadow_render;

	Passes::Shadows::VSM::VSM_ShadowResolve::render_func_type shadowresolve_render;

	Passes::Shadows::VSM::VSM_Combine::render_func_type combine_render;

	// Devices without sparse depth: direct lighting, unshadowed.
	Passes::Shadows::VSM::VSM_Unshadowed::render_func_type unshadowed_render;
	Passes::Shadows::VSM::SkyAmbient::render_func_type skyambient_render;

	// Debug tile-classification overlay -- reads stage 1's real
	// VSM_LitTiles/VSM_DarkTiles lists and paints over the already-shaded
	// ResultTexture, only when vsm_debug_view is HizClassify. See vsm.prism's
	// own PassNode comment for why this replaced the earlier postfactum
	// "final shadow value happens to equal 1.0/0.0" guess.
	Passes::Shadows::VSM::Dev::VSM_DebugClassifyOverlay::render_func_type debugoverlay_render;

	Passes::Shadows::VSM::VSM_DepthAnalysis::render_func_type depth_analysis_render;

	// Shared body for planning one storage level (regular or adaptive) --
	// see plan_frame()'s definition for the full walkthrough of what this
	// does and why. Writes level_plans[level].
	void plan_level(int level, float2 cam_pos_ls, const box& bounds_all, uint64_t tick,
					 int pages_side, int pages_per_level, uint32_t all_pages_mask);

	// Reads measured_texel_size_bits and cam->z_far, applies the asymmetric
	// grow/shrink hysteresis described above, updates active_min/active_max.
	// Called once at the top of plan_frame(), before any level is planned.
	void update_active_window(float z_far);

public:

	float3 get_position();
	void set_position(float3 p);

	// Last VSM_DepthAnalysis result read back: the smallest world-space texel
	// size in the depth-analysis region (FLT_MAX until a frame measured one).
	float measured_texel_size() const { return std::bit_cast<float>(measured_texel_size_bits.load(std::memory_order_relaxed)); }

	// Call once, after the Scene exists (VSM is a class member wired at
	// construction time, before main.cpp creates the scene -- mirrors
	// stenciler->scene = scene; being assigned post-construction too).
	void attach_scene(std::shared_ptr<Scene> scene);

	// Once-per-frame, single-threaded planning pass -- see the LevelPlan
	// comment above for why this can't live inside render(). Register via
	// graph.add_slot_generator in main.cpp, alongside FrameInfo's.
	void plan_frame(FrameGraph::Graph& graph);

	void pass_data(FrameGraph::TaskBuilder& builder);

	// True when the GPU has no sparse depth textures: the atlas is then an ordinary texture of physical_page_count
	// pages instead of a reserved one with pages mapped on demand.
	static bool atlas_resident();

	// For consumers outside VSM's own passes that only need a simple
	// depth-compare sample (VSMShadowLookup/get_shadow_vsm_simple), not the
	// full penumbra/PCSS pipeline -- e.g. VoxelGI's Lighting pass, which
	// runs before VSM_BlockerClassify/Search/ShadowResolve in the frame (see
	// main_pipeline.prism's MainPipeline ordering). Fills only the scalar level-lookup
	// fields (active_min/max/page_size/pages_per_level/light_view/
	// level_info) -- every VSM render() function rebuilds this same block
	// inline today (see VSM.cpp), this is that block factored out for reuse.
	// The caller still fills VSMShadowLookup's own vsm_atlas/page_table/
	// page_cameras fields itself from its own FrameGraph-bound resources
	// (VSM doesn't own those FrameGraph handles outside its own passes).
	void fill_shadow_lookup_constants(Table::Shadows::VSM::VSMShadowLookup& out, float3 cam_world_pos) const;

	VSM();

	// Once per frame, before graph.setup(): mirrors the Variable<T> toggles
	// below into Table::Shadows::VSM::VSMSelectors (vsm.prism), which every VSM pass's
	// generated setup reads. Needs a VSM instance, which a generated static
	// setup has no way to reach.
	void update_frame(FrameGraph::Graph& graph);

	// Allocates the penumbra path's five indirect-dispatch argument buffers.
	// Called from the constructor; idempotent.
	void init_penumbra_dispatch_buffers();

	// Every VSM pass states its enable condition in vsm.prism and gets a
	// generated setup (PassSetupDefault<T>), so only render funcs are wired.
	// Wires whichever VSM passes `pipeline` contains: MainPipeline has them all,
	// the FrameGraph tests' pipelines (framegraph_tests.prism) only a subset.
	template<typename TPipeline>
	explicit VSM(TPipeline& pipeline) : VSM()
	{
		if constexpr (requires { pipeline.vSM_GatherDispatch; })       pipeline.vSM_GatherDispatch.render_func       = gatherdispatch_render;
		if constexpr (requires { pipeline.vSM_RenderPages; })          pipeline.vSM_RenderPages.render_func          = renderpages_render;
		if constexpr (requires { pipeline.vSM_HiZRebuild; })           pipeline.vSM_HiZRebuild.render_func           = hizrebuild_render;
		if constexpr (requires { pipeline.vSM_BlockerClassify; })      pipeline.vSM_BlockerClassify.render_func      = blockerclassify_render;
		if constexpr (requires { pipeline.vSM_BlockerSearch; })        pipeline.vSM_BlockerSearch.render_func        = blockersearch_render;
		if constexpr (requires { pipeline.vSM_ScreenSpaceShadow; })    pipeline.vSM_ScreenSpaceShadow.render_func    = screenspaceshadow_render;
		if constexpr (requires { pipeline.vSM_ShadowResolve; })        pipeline.vSM_ShadowResolve.render_func        = shadowresolve_render;
		if constexpr (requires { pipeline.vSM_Combine; })              pipeline.vSM_Combine.render_func              = combine_render;
		if constexpr (requires { pipeline.vSM_Unshadowed; })           pipeline.vSM_Unshadowed.render_func           = unshadowed_render;
		if constexpr (requires { pipeline.skyAmbient; })               pipeline.skyAmbient.render_func               = skyambient_render;
		if constexpr (requires { pipeline.vSM_DebugClassifyOverlay; }) pipeline.vSM_DebugClassifyOverlay.render_func = debugoverlay_render;
		if constexpr (requires { pipeline.vSM_DepthAnalysis; })        pipeline.vSM_DepthAnalysis.render_func        = depth_analysis_render;
	}
};
