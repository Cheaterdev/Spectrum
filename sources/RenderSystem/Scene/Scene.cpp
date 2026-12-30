module Graphics:Scene;
import RenderSystem;

import :Materials.UniversalMaterial;
import :MeshAsset;

import HAL;
import Generated.Frame.Common;
import Generated.Meshes;
using namespace HAL;

void Scene::iterate_meshes(MeshType mesh_type, std::function<void(SceneObject::ptr)> f)
{
	if (mesh_type & MeshType::Static)
		for (auto& instance : static_objects)
			f(instance->get_ptr<SceneObject>());

	if (mesh_type & MeshType::Dynamic)
		for (auto& instance : dynamic_objects)
			f(instance->get_ptr<SceneObject>());
}

Scene::~Scene()
{
	remove_all();
}

Scene::Scene()
{
	scene = this;
	on_element_add.register_handler(this, [this](SceneObject* object)
		{
		PROFILE(L"scene_on_element_add");

		auto render_object = dynamic_cast<MeshAssetInstance*>(object);

		if (!render_object) return;

		if (render_object->type == MeshType::Static)
			static_objects.insert(render_object);

		if (render_object->type == MeshType::Dynamic)
			dynamic_objects.insert(render_object);

		invalidate_scene_caches();
		});

	on_element_remove.register_handler(this, [this](SceneObject* object)
		{
		auto render_object = dynamic_cast<MeshAssetInstance*>(object);

		if (!render_object) return;

		if (render_object->type == MeshType::Static)
			static_objects.erase(render_object);

		if (render_object->type == MeshType::Dynamic)
			dynamic_objects.erase(render_object);

		// Here and not in the object's on_remove(), which is not called for the children of a removed object.
		render_object->remove_rtx_instance();
		invalidate_scene_caches();
		});

	on_moved.register_handler(this, [this](SceneObject* object)
		{
		auto render_object = dynamic_cast<MeshAssetInstance*>(object);

		if (!render_object) return;

		if (render_object->type == MeshType::Static)
			bvh_static_dirty = true;
		else
			bvh_dynamic_dirty = true;
		});

	mesh_infos = std::make_shared< VirtualGPUBuffer<Table::Meshes::MeshCommandData>>(RenderSystem::get().get_device(), 1024 * 1024);
	raytrace = std::make_shared<VirtualGPUBuffer<HAL::InstanceDesc>>(RenderSystem::get().get_device(), 1024 * 1024);

	if (RenderSystem::get().get_device().is_ray_query_supported())
	{
		std::vector<InstanceDesc>  desc;
		raytrace_scene = std::make_shared<RaytracingAccelerationStructure>(RenderSystem::get().get_device(), desc);
	}
}

void Scene::write_raytracing(typed_handle<HAL::InstanceDesc>& handle, std::vector<HAL::InstanceDesc>& instances, bool same_instances)
{
	std::lock_guard<std::mutex> g(raytracing_mutex);
	if (!handle)
	{
		raytrace->allocate(handle, instances.size());
		same_instances = false;
	}
	handle.write(0, instances);
	raytracing_changed = true;
	raytracing_same_instances &= same_instances;
}

void Scene::remove_raytracing(typed_handle<HAL::InstanceDesc>& handle)
{
	if (!handle) return;

	std::lock_guard<std::mutex> g(raytracing_mutex);
	// The structure is built over every slot up to the highest one used, so a free slot has to be an empty instance.
	std::vector<HAL::InstanceDesc> empty(handle.get_size());
	handle.write(0, empty);
	handle.free();
	handle = {};
	raytracing_changed = true;
	raytracing_same_instances = false;
}

void Scene::begin_raytracing_frame()
{
	std::lock_guard<std::mutex> g(raytracing_mutex);
	raytracing_builds_this_frame = raytracing_changed;
	raytrace_scene->new_frame(raytracing_changed);
}

void Scene::update_raytracing(CommandList::ptr& list)
{
	std::lock_guard<std::mutex> g(raytracing_mutex);
	last_raytracing_build = HAL::RaytracingAccelerationStructure::Build::None;
	// A change that came after begin_raytracing_frame() waits for the next frame: this one's passes already read the
	// structure of the last build.
	if (!raytracing_builds_this_frame) return;

	PROFILE(L"scene_raytracing_build");
	raytrace->prepare(list);
	last_raytracing_build = raytrace_scene->update(list, static_cast<uint>(raytrace->max_size()),
		raytrace->buffer.get_resource_address(), raytracing_same_instances);
	raytracing_builds_this_frame = false;
	raytracing_changed = false;
	raytracing_same_instances = true;
}

void Scene::invalidate_scene_caches()
{
	scene_caches_dirty = true;
	bvh_static_dirty = true;
	bvh_dynamic_dirty = true;
}

namespace
{
	struct BvhItem
	{
		float lo[3];
		float hi[3];
		uint id;

		float center(int axis) const { return (lo[axis] + hi[axis]) * 0.5f; }
	};

	// Nodes of the tree over items[begin, end), depth first: the left child follows its parent. Returns the
	// node's index. Splits at the median of the longest axis of the centers, so the depth is log2 of the count.
	uint32_t emit_bvh_node(std::vector<BvhItem>& items, size_t begin, size_t end, std::vector<uint32_t>& nodes)
	{
		float lo[3] = { items[begin].lo[0], items[begin].lo[1], items[begin].lo[2] };
		float hi[3] = { items[begin].hi[0], items[begin].hi[1], items[begin].hi[2] };
		float center_lo[3] = { items[begin].center(0), items[begin].center(1), items[begin].center(2) };
		float center_hi[3] = { center_lo[0], center_lo[1], center_lo[2] };
		for (size_t i = begin + 1; i < end; i++)
			for (int a = 0; a < 3; a++)
			{
				lo[a] = std::min(lo[a], items[i].lo[a]);
				hi[a] = std::max(hi[a], items[i].hi[a]);
				center_lo[a] = std::min(center_lo[a], items[i].center(a));
				center_hi[a] = std::max(center_hi[a], items[i].center(a));
			}

		const uint32_t index = static_cast<uint32_t>(nodes.size() / 8);
		nodes.resize(nodes.size() + 8);
		auto write = [&](uint32_t a, uint32_t b)
		{
			uint32_t* n = &nodes[index * 8ull];
			for (int k = 0; k < 3; k++)
			{
				n[k] = std::bit_cast<uint32_t>(lo[k]);
				n[4 + k] = std::bit_cast<uint32_t>(hi[k]);
			}
			n[3] = a;
			n[7] = b;
		};

		if (end - begin == 1)
		{
			write(items[begin].id, 0);
			return index;
		}

		int axis = 0;
		for (int a = 1; a < 3; a++)
			if (center_hi[a] - center_lo[a] > center_hi[axis] - center_lo[axis])
				axis = a;

		const size_t mid = begin + (end - begin) / 2;
		std::nth_element(items.begin() + begin, items.begin() + mid, items.begin() + end,
			[axis](const BvhItem& l, const BvhItem& r) { return l.center(axis) < r.center(axis); });

		const uint32_t left = emit_bvh_node(items, begin, mid, nodes);
		const uint32_t right = emit_bvh_node(items, mid, end, nodes);
		write(left, right);
		return index;
	}

	// Splits the same way until a range fits a treelet; the splits above the treelets are not stored.
	void emit_bvh_treelets(std::vector<BvhItem>& items, size_t begin, size_t end, std::vector<uint32_t>& nodes, std::vector<uint32_t>& treelets)
	{
		if (end <= begin)
			return;

		if (end - begin <= Scene::Bvh::treelet_leaves)
		{
			treelets.push_back(emit_bvh_node(items, begin, end, nodes));
			return;
		}

		int axis = 0;
		float extent = -1;
		for (int a = 0; a < 3; a++)
		{
			float lo = items[begin].center(a), hi = lo;
			for (size_t i = begin + 1; i < end; i++)
			{
				lo = std::min(lo, items[i].center(a));
				hi = std::max(hi, items[i].center(a));
			}
			if (hi - lo > extent)
			{
				extent = hi - lo;
				axis = a;
			}
		}

		const size_t mid = begin + (end - begin) / 2;
		std::nth_element(items.begin() + begin, items.begin() + mid, items.begin() + end,
			[axis](const BvhItem& l, const BvhItem& r) { return l.center(axis) < r.center(axis); });

		emit_bvh_treelets(items, begin, mid, nodes, treelets);
		emit_bvh_treelets(items, mid, end, nodes, treelets);
	}
}

void Scene::update_bvh()
{
	std::lock_guard lock(bvh_mutex);

	if (!bvh_static_dirty && !bvh_dynamic_dirty)
		return;

	PROFILE(L"scene_update_bvh");

	if (scene_caches_dirty)
		rebuild_scene_caches();

	auto rebuild = [&](MeshType type, BvhPart& part)
	{
		std::vector<BvhItem> items;
		for (auto object : mesh_objects)
		{
			if (object->type != type)
				continue;

			uint index = 0;
			for (auto& info : object->rendering)
			{
				BvhItem item;
				item.id = object->first_mesh_id() + index++;
				auto lo = info.primitive_global->get_min();
				auto hi = info.primitive_global->get_max();
				item.lo[0] = lo.x; item.lo[1] = lo.y; item.lo[2] = lo.z;
				item.hi[0] = hi.x; item.hi[1] = hi.y; item.hi[2] = hi.z;
				items.push_back(item);
			}
		}

		part.nodes.clear();
		part.treelets.clear();
		part.nodes.reserve(items.size() * 16);
		emit_bvh_treelets(items, 0, items.size(), part.nodes, part.treelets);
	};

	if (bvh_static_dirty)
		rebuild(MeshType::Static, bvh_static);
	if (bvh_dynamic_dirty)
		rebuild(MeshType::Dynamic, bvh_dynamic);
	bvh_static_dirty = false;
	bvh_dynamic_dirty = false;

	// The dynamic part's node indices are relative to it; they follow the static part's.
	bvh.nodes = bvh_static.nodes;
	bvh.treelets = bvh_static.treelets;
	bvh.static_treelets = static_cast<uint>(bvh_static.treelets.size());
	const uint32_t offset = static_cast<uint32_t>(bvh_static.nodes.size() / 8);
	const size_t first_dynamic = bvh.nodes.size();
	bvh.nodes.insert(bvh.nodes.end(), bvh_dynamic.nodes.begin(), bvh_dynamic.nodes.end());
	for (size_t n = first_dynamic; n < bvh.nodes.size(); n += 8)
		if (bvh.nodes[n + 7] != 0)
		{
			bvh.nodes[n + 3] += offset;
			bvh.nodes[n + 7] += offset;
		}
	for (auto root : bvh_dynamic.treelets)
		bvh.treelets.push_back(root + offset);

	bvh.version++;
}

namespace
{
	// Capacity of a SceneBvhCuller's GPU buffers: nodes are 8 dwords, at most 2 per mesh part.
	constexpr size_t bvh_node_dwords = 8 * 1024 * 1024;
	constexpr size_t bvh_treelet_capacity = 1024 * 1024;
	constexpr uint bvh_max_parts = 1024 * 1024;
}

SceneBvhCuller::SceneBvhCuller()
{
	auto& device = RenderSystem::get().get_device();
	nodes    = std::make_shared<VirtualGPUBuffer<uint>>(device, bvh_node_dwords, CounterType::None, HAL::ResFlags::ShaderResource);
	treelets = std::make_shared<VirtualGPUBuffer<uint>>(device, bvh_treelet_capacity, CounterType::None, HAL::ResFlags::ShaderResource);
	ids      = std::make_shared<VirtualGPUBuffer<uint>>(device, bvh_max_parts, CounterType::HelpBuffer, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);
	args     = HAL::StructuredBufferView<DispatchArguments>(device, 1, CounterType::None, HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess);

	Slots::Meshes::GatherPipelineGlobal global;
	global.GetCommands() = ids->buffer.structured_buffer;
	global.GetMeshes_count() = ids->buffer.counter_view;
	gather = global.compile(device.get_static_gpu_data());
}

bool SceneBvhCuller::cull(HAL::CommandList& list, Scene& scene, MeshType type, const Table::Frame::Frustum& volume)
{
	scene.update_bvh();
	auto& bvh = scene.bvh;

	// The buffers are fixed in size; a scene beyond them scans the whole list.
	if (bvh.treelets.empty() || bvh.nodes.size() > bvh_node_dwords || bvh.treelets.size() > bvh_treelet_capacity)
		return false;

	uint first = 0;
	uint count = (uint)bvh.treelets.size();
	if (type == MeshType::Static)
		count = bvh.static_treelets;
	else if (type == MeshType::Dynamic)
	{
		first = bvh.static_treelets;
		count -= first;
	}
	else if (type != MeshType::All)
		return false;

	PROFILE_GPU(L"scene_bvh_cull");

	auto& compute = list.get_compute();
	auto& copy = list.get_copy();

	if (uploaded != bvh.version)
	{
		PROFILE(L"scene_bvh_upload");
		nodes->reserve(list, bvh.nodes.size());
		treelets->reserve(list, bvh.treelets.size());
		copy.update(nodes->buffer, 0, std::span{ bvh.nodes });
		copy.update(treelets->buffer, 0, std::span{ bvh.treelets });
		uploaded = bvh.version;
	}

	ids->reserve(list, scene.command_ids[(int)MeshType::All].size());

	// Same reset as the other producers of an indirect dispatch (MeshRenderer::generate_boxes).
	compute.clear_counter(ids->buffer);
	compute.clear(args);

	if (count == 0)
		return true;

	Slots::Meshes::SceneBvhCull cull;
	cull.GetNodes() = nodes->buffer.structured_buffer;
	cull.GetTreelets() = treelets->buffer.structured_buffer;
	cull.GetTreelet_first() = first;
	cull.GetTreelet_count() = count;
	cull.GetVolume() = volume;
	cull.GetIds() = ids->buffer;
	cull.GetCount() = ids->buffer.counter_view;
	cull.GetArgs() = args;

	compute.set_pipeline<PSOS::Meshes::SceneBvhCull>();
	compute.set(cull);
	compute.dispatch((int)math::divide_by_multiple(count, 64), 1, 1);
	return true;
}

void Scene::rebuild_scene_caches()
{
	PROFILE(L"scene_rebuild_caches");

	mesh_objects.clear();
	mats.clear();
	pipelines.clear();

	mesh_objects.reserve(static_objects.size() + dynamic_objects.size());

	{
		PROFILE(L"scene_collect_objects");

		// static_cast, not dynamic_cast: the on_element_add handler already
		// filtered these, so every entry is a MeshAssetInstance by construction.
		for (auto o : static_objects)
			mesh_objects.push_back(static_cast<MeshAssetInstance*>(o));
		for (auto o : dynamic_objects)
			mesh_objects.push_back(static_cast<MeshAssetInstance*>(o));
	}

	{
		PROFILE(L"scene_collect_materials");
		for (auto m : mesh_objects)
			for (auto& r : m->rendering)
				mats.insert(r.material);
	}

	{
		// Once per UNIQUE material. Doing this per rendering entry meant a mesh
		// whose submeshes share a material paid a map write for each of them.
		PROFILE(L"scene_collect_pipelines");
		for (auto mat : mats)
		{
			auto um = static_cast<Materials::UniversalMaterial*>(mat);
			pipelines[um->get_id()] = um->get_pipeline();
		}
	}

	scene_caches_dirty    = false;
	cached_material_epoch = Materials::UniversalMaterial::pipeline_epoch.load();
}

bool Scene::init_ras(HAL::CommandList::ptr& list)
{
	if (scene_caches_dirty)
		rebuild_scene_caches();

	bool res = false;

	for (auto m : mesh_objects)
		res |= m->init_ras(list);

	return res;
}

void Scene::update(HAL::FrameResources& frame)
{
		PROFILE(L"Scene::update");

	{
		PROFILE(L"scene_collect");

		if (scene_caches_dirty
			|| cached_material_epoch != Materials::UniversalMaterial::pipeline_epoch.load())
		{
			rebuild_scene_caches();
		}
	}

	{
		PROFILE(L"scene_material_update");
		for (auto mat : mats)
		{
			mat->update();
		}
	}

	{
		PROFILE(L"SceneData");
		Slots::Meshes::SceneData scene_data;
		scene_data.GetNodes() = UniversalNodesManager::get().buffer;
		scene_data.GetMaterials() = UniversalMaterialInfoPartManager::get().buffer;
		scene_data.GetMeshes() = scene->mesh_infos->buffer;
scene_data.GetRaytraceInstanceInfo() = UniversalRTXManager::get().buffer;
		compiled_scene = scene_data.compile(frame);
	}

	auto build = [&](my_unique_vector<uint>& data, Slots::Meshes::GatherPipelineGlobal::Compiled& target)
	{
		{
			Slots::Meshes::GatherPipelineGlobal gather_global;
			{
				PROFILE(L"gather_count_view");

				auto info = frame.place_raw(uint(data.size()));
				auto srv = info.resource->create_view<HAL::StructuredBufferView<uint>>(frame, StructuredBufferViewDesc{ (uint)info.resource_offset, (uint)info.size,CounterType::None }).structured_buffer;
				gather_global.GetMeshes_count() = srv;
			}

			if (data.size())
			{
				PROFILE(L"gather_commands_view");
				auto info = frame.place_raw(data);
				auto srv = info.resource->create_view<HAL::StructuredBufferView<uint>>(frame, StructuredBufferViewDesc{ (uint)info.resource_offset, (uint)info.size, CounterType::None }).structured_buffer;
				gather_global.GetCommands() = srv;
			}

			{
				PROFILE(L"gather_compile");
				target = gather_global.compile(frame);
			}
		}
	};

	{
		PROFILE(L"scene_gather_static");
		build(command_ids[(int)MeshType::Static], compiled_gather[(int)MeshType::Static]);
	}
	{
		PROFILE(L"scene_gather_dynamic");
		build(command_ids[(int)MeshType::Dynamic], compiled_gather[(int)MeshType::Dynamic]);
	}
	{
		PROFILE(L"scene_gather_all");
		build(command_ids[(int)MeshType::All], compiled_gather[(int)MeshType::All]);
	}
}
