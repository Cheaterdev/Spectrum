export module Graphics:Scene;

import :SceneObject;
import :MaterialAsset;
import :MeshAsset;

import HAL;
import Generated.Frame.Common;
import Generated.GI.Voxel.Common;
import Generated.Meshes.Common;

using namespace HAL;
export class Scene : public SceneObject, events::prop_handler
{
public:
	using ptr = s_ptr<Scene>;
	using wptr = w_ptr<Scene>;

	virtual ~Scene();
	HAL::RaytracingAccelerationStructure::ptr raytrace_scene;
	Scene();

	events::event<SceneObject*> on_element_add;
	events::event<SceneObject*> on_element_remove;
	events::event<SceneObject*> on_moved;
	events::event<SceneObject*> on_changed;

	std::set<SceneObject*> static_objects;
	std::set<SceneObject*> dynamic_objects;

	// Contiguous, already-typed view of the two sets above. The sets only ever
	// receive MeshAssetInstance (see the on_element_add handler), so iterating
	// this needs no per-object dynamic_cast.
	std::vector<MeshAssetInstance*> mesh_objects;

	static const int max_commands_size = 1024 * 1024 * 64;
	HAL::VirtualGPUBuffer<Table::Meshes::MeshCommandData>::ptr mesh_infos;// (MAX_COMMANDS_SIZE)
	HAL::VirtualGPUBuffer<HAL::InstanceDesc>::ptr raytrace;

	my_unique_vector<uint> command_ids[10];

	// Derived from the scene contents, which change far less often than once a
	// frame -- rebuilt on demand rather than from scratch every update().
	std::set<MaterialAsset*> mats;
	std::map<size_t, Materials::Pipeline::ptr> pipelines;

	// Must be called by anything that adds/removes an object. Material and
	// pipeline changes are picked up via UniversalMaterial::pipeline_epoch.
	void invalidate_scene_caches();

	Slots::Meshes::SceneData::Compiled compiled_scene;

	Slots::Meshes::GatherPipelineGlobal::Compiled compiled_gather[8];

	// A BVH over every mesh part of the scene (command_ids[ALL]), for the GPU to cull the whole scene without
	// testing each part (SceneBvhCuller). Built from the parts' world AABBs on the CPU, split into
	// "treelets" of at most Bvh::TreeletLeaves parts: the GPU tests one thread per treelet and walks the
	// treelet's own tree, so the levels above the treelets are never stored. Static and dynamic parts are
	// built separately, so a moving object only rebuilds the dynamic one.
	struct Bvh
	{
		static constexpr uint treelet_leaves = 32;

		// Eight dwords per node: min.xyz, a, max.xyz, b. A leaf has b == 0 and a = the mesh id; an inner node
		// has the node indices of its children in a and b.
		std::vector<uint32_t> nodes;
		// The root node of each treelet.
		std::vector<uint32_t> treelets;
		// The first treelets, [0, static_treelets), hold the static parts and the rest the dynamic ones.
		uint static_treelets = 0;
		// Changes whenever the arrays do, so a renderer knows to upload them again.
		uint64_t version = 0;
	} bvh;

	// Rebuilds what moved or was added or removed since the last call; call before reading `bvh`.
	void update_bvh();

	Slots::GI::Voxel::VoxelInfo::Compiled voxels_compiled;

	Slots::GI::Voxel::VoxelInfo voxel_info;

   bool init_ras(CommandList::ptr& list);

	// The raytracing instances. Every write goes through these two, so that the scene knows whether its structure can
	// be kept, refitted or has to be built again. same_instances: only transforms, masks, ids or flags changed.
	void write_raytracing(typed_handle<HAL::InstanceDesc>& handle, std::vector<HAL::InstanceDesc>& instances, bool same_instances);
	void remove_raytracing(typed_handle<HAL::InstanceDesc>& handle);

	// Once per frame before the passes record, then from the pass that builds.
	void begin_raytracing_frame();
	void update_raytracing(CommandList::ptr& list);

	// What the last frame did to the structure.
	HAL::RaytracingAccelerationStructure::Build last_raytracing_build = HAL::RaytracingAccelerationStructure::Build::None;

private:
	// A write and its note here must reach update_raytracing() together: a refit over a slot that was just emptied or
	// filled is undefined on the GPU.
	std::mutex raytracing_mutex;
	bool raytracing_changed = false;
	bool raytracing_same_instances = true;
	bool raytracing_builds_this_frame = false;

	// Passes record on several threads and each calls update_bvh().
	std::mutex bvh_mutex;
	bool     bvh_static_dirty     = true;
	bool     bvh_dynamic_dirty    = true;
	// The two parts' own trees (node indices relative to the part), combined into `bvh`.
	struct BvhPart
	{
		std::vector<uint32_t> nodes;
		std::vector<uint32_t> treelets;
	} bvh_static, bvh_dynamic;

	bool     scene_caches_dirty   = true;
	uint64_t cached_material_epoch = 0;

	void rebuild_scene_caches();

public:

	void update(HAL::FrameResources& frame);

	void iterate_meshes(MeshType mesh_type, std::function<void(SceneObject::ptr)> f);
};

// Culls a Scene's mesh parts against a convex volume through Scene::Bvh, for any pass that draws the scene: a camera's
// frustum, a light's orthographic box, an AABB (six inward-pointing planes in every case). One per consumer, since it
// owns the GPU copy of the BVH, uploaded when Scene::Bvh::version changes, and the result of the last cull.
export class SceneBvhCuller
{
public:
	SceneBvhCuller();

	// Fills `gather` and `args` with the parts of `type` (STATIC, DYNAMIC or ALL) that touch `volume`. The parts that are
	// kept are a superset of the ones inside it. False when there is nothing to cull through (no BVH, or a scene larger
	// than the buffers): the caller scans the whole list instead.
	bool cull(HAL::CommandList& list, Scene& scene, MeshType type, const Table::Frame::Frustum& volume);

	// The result in the shape the gathers take as their input list, and the indirect dispatch sized for it.
	Slots::Meshes::GatherPipelineGlobal::Compiled gather;
	HAL::StructuredBufferView<DispatchArguments> args;

	// The buffer holding, in its first dword, how many parts the last cull kept.
	HAL::Buffer::ptr count_buffer() { return ids->buffer.get_counter_buffer(); }

private:
	HAL::VirtualGPUBuffer<uint>::ptr nodes;
	HAL::VirtualGPUBuffer<uint>::ptr treelets;
	HAL::VirtualGPUBuffer<uint>::ptr ids;
	uint64_t uploaded = 0;
};
