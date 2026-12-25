module Graphics:MeshAsset;
import RenderSystem;

import :Scene;
import :AssetRenderer;
import :Materials.UniversalMaterial;
import :RTX;
import :TextureStreaming;
import :QuantaSplat;

import HAL;
using namespace HAL;

// Engine mat4x4 is row-vector (v' = v*M, translation in row 3). DXR's transform
// buffers (D3D12_RAYTRACING_TRANSFORM3X4 / INSTANCE_DESC::Transform) are row-major
// 3x4 for column-vector convention (worldPos = M*objectPos) - transpose and drop
// the implicit last row (0,0,0,1) to convert.
static mat3x4 to_transform3x4(const mat4x4& m)
{
	mat3x4 result;

	for (int r = 0; r < 3; r++)
		for (int c = 0; c < 4; c++)
			result[r][c] = m[c][r];   // rows is private; operator[] is the public row accessor

	return result;
}

SERIALIZE_IMPL(MeshInfo)
{
	ar& NVP(vertex_offset);
	ar& NVP(vertex_count);
	ar& NVP(material);
	ar& NVP(index_offset);
	ar& NVP(index_count);
	ar& NVP(primitive);
	ar& NVP(node_index);
	ar& NVP(meshlets);
	ar& NVP(base_meshlet_count);
	ar& NVP(lod_groups);
	ar& NVP(lod_nodes);
}

SERIALIZE_IMPL(MeshNode)
{
	ar& NVP(local_matrix);
	ar& NVP(mesh_matrix);
	ar& NVP(mesh_id);
	ar& NVP(childs);
}

SERIALIZE_IMPL(BufferRange)
{
	ar& NVP(resource);
	ar& NVP(desc);
}

SERIALIZE_IMPL(CompiledMeshInfo)
{
	ar& NVP(primitive);
	ar& NVP(material);
	ar& NVP(node_index);
	ar& NVP(vertex_buffer_view);
	ar& NVP(index_buffer_view);
	ar& NVP(meshet_view);
	ar& NVP(base_meshlet_count);
	ar& NVP(draw_arguments);
	ar& NVP(dispatch_mesh_arguments);
	ar& NVP(lod_group_offset);
	ar& NVP(lod_node_offset);
	ar& NVP(lod_node_count);
	ar& NVP(lod_dispatch_mesh_arguments);
}

SERIALIZE_IMPL(MeshAsset)
{
	SAVE_PARENT(Asset);
	{
		PROFILE(L"mesh_ser_primitive");
		ar& NVP(primitive);
	}
	{
		PROFILE(L"mesh_ser_parts");
		ar& NVP(meshes);
	}
	{
		PROFILE(L"mesh_ser_materials");
		ar& NVP(materials);
	}
	{
		PROFILE(L"mesh_ser_nodes");
		ar& NVP(local_transform);
		ar& NVP(root_node);
	}
	{
		PROFILE(L"mesh_ser_gpu_buffers");
		ar& NVP(buffer);
		ar& NVP(vertex_buffer_view);
		ar& NVP(index_buffer_view);
		ar& NVP(unique_indices);
		ar& NVP(primitive_indices);
		ar& NVP(meshlets);
		ar& NVP(meshlet_cull_datas);
		ar& NVP(meshlet_groups);
	}

	IF_LOAD()
	{
		{
			PROFILE(L"mesh_ser_collect_nodes");
			root_node.iterate([this](MeshNode* node)
				{
					nodes.push_back(node);

					return true;
				});
		}

		init_gpu();
	}
}

REGISTER_TYPE(MeshAsset);
CEREAL_REGISTER_POLYMORPHIC_RELATION(Asset, MeshAsset);
CEREAL_REGISTER_DYNAMIC_INIT(MeshAsset);
CEREAL_FORCE_REGISTER(MeshAsset);
CEREAL_FORCE_REGISTER_RELATION(Asset, MeshAsset);

REGISTER_TYPE(MeshAssetInstance);
CEREAL_REGISTER_POLYMORPHIC_RELATION(SceneObject, MeshAssetInstance);
CEREAL_FORCE_REGISTER(MeshAssetInstance);
CEREAL_FORCE_REGISTER_RELATION(SceneObject, MeshAssetInstance);
bool MeshData::init_default_loaders()
{
	add_loader(load_assimp);
	return true;
}
void MeshData::calculate_size()
{
	primitive.reset(new AABB());
	bool first = true;
	std::function<bool(MeshNode*)> f = [&first, this](MeshNode* r)->bool
	{

		//for (auto m : r->meshes)

		if (r->mesh_id != -1)
		{
			auto p = meshes[r->mesh_id].primitive;
			ASSERT(p);
			/*	if (primitive)
			((AABB*)childs_occluder.primitive.get())->set(primitive.get());
			else
			((AABB*)childs_occluder.primitive.get())->set((*childs.begin())->childs_occluder.primitive.get());

			for (auto& c : childs)*/

			if (first)
				primitive->set(p.get(), r->mesh_matrix);
			else
				primitive->combine(p.get(), r->mesh_matrix);

			first = false;
		}

		return true;
	};
	root_node.iterate(f);
}

//////////////////////////////////////////////////////////////////////////
AssetType MeshAsset::get_type()
{
	return AssetType::Mesh;
}


void MeshAsset::init_gpu()
{
	PROFILE(L"mesh_init_gpu");
	FenceWaiter last;
	if (RenderSystem::get().get_device().is_ray_query_supported())
	{
		// Tuning value: structures recorded into one command list before it is executed.
		constexpr size_t blas_per_list = 64;

		CommandList::ptr list;
		size_t in_list = 0;
		RaytracingAccelerationStructure::BlasStorage storage(RenderSystem::get().get_device());

		auto flush = [&]()
		{
			if (!list)
				return;
			PROFILE(L"mesh_init_gpu_blas_execute");
			last = list->execute();
			list = nullptr;
			in_list = 0;
		};

		for (auto& mesh : meshes)
		{
			PROFILE(L"mesh_init_gpu_blas_part");
			if (!list)
			{
				list = (RenderSystem::get().get_device().get_queue(CommandListType::DIRECT)->get_free_list());
				list->begin(L"RTX");
			}
			auto mat = list->place_raw(to_transform3x4(nodes[mesh.node_index]->mesh_matrix));
			GeometryDesc geometry_desc = {};
			geometry_desc.type = HAL::GeometryType::TRIANGLES;
			geometry_desc.index_buffer = mesh.index_buffer_view.get_resource_address();
			geometry_desc.index_count = static_cast<uint>(mesh.index_buffer_view.desc.size/sizeof(uint));
			geometry_desc.index_format = Format::R32_UINT;
			geometry_desc.transform_3x4 = mat;
			geometry_desc.vertex_format = Format::R32G32B32_FLOAT;
			geometry_desc.vertex_buffer = mesh.vertex_buffer_view.get_resource_address();
			geometry_desc.vertex_count = static_cast<uint>(mesh.vertex_buffer_view.desc.size / sizeof(Table::Meshes::mesh_vertex_input));
			geometry_desc.vertex_stride_in_bytes = sizeof(Table::Meshes::mesh_vertex_input);
			geometry_desc.flags = HAL::GeometryFlags::OPAQUE;
			std::vector<GeometryDesc > descs;
			descs.push_back(geometry_desc);
			mesh.ras = std::make_shared<RaytracingAccelerationStructure>(RenderSystem::get().get_device(), descs, list, &storage);

			if (++in_list >= blas_per_list)
				flush();
		}
		flush();
	}
	blas_ready = last;
	blas_pending = !!last;
}

void MeshAsset::wait_for_blas()
{
	if (!blas_pending)
		return;

	PROFILE(L"mesh_wait_blas");
	blas_ready.wait();
	retired_ras.clear();
	blas_pending = false;
}

void MeshAsset::build_rt_proxies()
{
	auto& device = RenderSystem::get().get_device();
	if (!device.is_ray_query_supported() || !Quanta::rt_proxy_enabled())
		return;

	PROFILE(L"mesh_build_rt_proxies");
	const uint32_t budget = Quanta::rt_triangle_budget();

	FenceWaiter last;
	for (size_t i = 0; i < meshes.size() && i < quanta.size(); i++)
	{
		auto& mesh = meshes[i];
		if (!quanta[i] || quanta[i]->original_triangle_count <= budget)
			continue;

		Quanta::CutGeometry cut;
		bool has_cut;
		{
			PROFILE(L"mesh_rt_proxy_build_cut");
			has_cut = Quanta::build_cut(*quanta[i], budget, cut);
		}
		if (!has_cut)
		{
			Log::get() << L"Quanta ray tracing: no cut for mesh " << name << L" part " << uint32_t(i) << L", using its full geometry" << Log::endl;
			continue;
		}

		linear_allocator allocator;
		auto vertex_handle = allocator.allocate<Table::Meshes::mesh_vertex_input>(cut.vertices.size(), device.structured_buffer_alignment(sizeof(Table::Meshes::mesh_vertex_input)));
		auto index_handle = allocator.allocate<uint>(cut.indices.size(), device.structured_buffer_alignment(sizeof(uint)));

		mesh.rt_buffer = std::make_shared<HAL::Buffer>(device, HAL::ResourceDesc::buffer(allocator.get_max_usage(), HAL::ResFlags::ShaderResource | HAL::ResFlags::Immutable), HAL::HeapType::DEFAULT);
		mesh.rt_vertex_buffer_view = mesh.rt_buffer->create_view<HAL::StructuredBufferView<Table::Meshes::mesh_vertex_input>>(
			device.get_static_gpu_data(), StructuredBufferViewDesc{ vertex_handle.get_offset(), vertex_handle.get_size(), CounterType::None });
		mesh.rt_index_buffer_view = mesh.rt_buffer->create_view<HAL::StructuredBufferView<uint>>(
			device.get_static_gpu_data(), StructuredBufferViewDesc{ index_handle.get_offset(), index_handle.get_size(), CounterType::None });
		mesh.rt_error = cut.error;

		static_assert(sizeof(Quanta::Vertex) == sizeof(Table::Meshes::mesh_vertex_input));
		std::vector<Table::Meshes::mesh_vertex_input::Compiled> vertices(cut.vertices.size());
		std::memcpy(vertices.data(), cut.vertices.data(), cut.vertices.size() * sizeof(Quanta::Vertex));

		{
			PROFILE(L"mesh_rt_proxy_upload_wait");
			auto upload = device.get_upload_list();
			upload->get_copy().update<Table::Meshes::mesh_vertex_input>(mesh.rt_vertex_buffer_view, 0, vertices);
			upload->get_copy().update<uint>(mesh.rt_index_buffer_view, 0, cut.indices);
			upload->execute_and_wait();
		}

		auto list = device.get_queue(CommandListType::DIRECT)->get_free_list();
		list->begin(L"RTX");
		auto mat = list->place_raw(to_transform3x4(nodes[mesh.node_index]->mesh_matrix));
		GeometryDesc geometry_desc = {};
		geometry_desc.type = HAL::GeometryType::TRIANGLES;
		geometry_desc.index_buffer = mesh.rt_index_buffer_view.get_resource_address();
		geometry_desc.index_count = static_cast<uint>(cut.indices.size());
		geometry_desc.index_format = Format::R32_UINT;
		geometry_desc.transform_3x4 = mat;
		geometry_desc.vertex_format = Format::R32G32B32_FLOAT;
		geometry_desc.vertex_buffer = mesh.rt_vertex_buffer_view.get_resource_address();
		geometry_desc.vertex_count = static_cast<uint>(cut.vertices.size());
		geometry_desc.vertex_stride_in_bytes = sizeof(Table::Meshes::mesh_vertex_input);
		geometry_desc.flags = HAL::GeometryFlags::OPAQUE;
		std::vector<GeometryDesc> descs;
		descs.push_back(geometry_desc);
		{
			PROFILE(L"mesh_rt_proxy_blas");
			// The full BLAS may still be building (the load does not wait), so it is kept until wait_for_blas().
			if (mesh.ras)
				retired_ras.push_back(std::move(mesh.ras));
			mesh.ras = std::make_shared<RaytracingAccelerationStructure>(device, descs, list);
			last = list->execute();
		}

		Log::get() << L"Quanta ray tracing: " << name << L" part " << uint32_t(i) << L" uses " << uint32_t(cut.indices.size() / 3) << L" of "
			<< quanta[i]->original_triangle_count << L" triangles (error " << cut.error << L")" << Log::endl;
	}
	// The proxies' BLASes are built on the same queue after the full ones, so this fence covers both.
	blas_ready.combine(last);
	blas_pending = !!blas_ready;
	if (!blas_pending)
		retired_ras.clear();
}

MeshAsset::MeshAsset(std::wstring file_name, AssetLoadingContext::ptr c)
{
	auto task = task_info_manager::get().create_task(file_name);
	if (!c) c = std::make_shared<AssetLoadingContext>();
	c->loading_task = task;
	auto data = MeshData::get_resource(convert(file_name), c);

	c->loading_task = nullptr;
	if (!data) return;


	//meshes = data->meshes;
	root_node = data->root_node;
	local_transform.identity();
	root_node.iterate([this](MeshNode* node)
		{
			nodes.push_back(node);

			return true;
		});



	for (auto& m : data->materials)
		materials.emplace_back(register_asset(m));

	quanta = data->quanta;

	primitive = data->primitive->clone();
	/*(AABB*)primitive.get())->min = { -5, -5, -5 };
	((AABB*)primitive.get())->max = { 5, 5, 5 };*/
	name = file_name.substr(file_name.find_last_of(L"\\") + 1);


	uint unique_ids = 0;
	uint primitive_ids = 0;

	//uint meshlets_count = 0;

	std::vector<uint> unique_ids_buffer;
	std::vector<uint> priimitive_ids_buffer;


	std::vector<Table::Meshes::Meshlet> meshlets;
	std::vector<Table::Meshes::MeshletCullData> meshlet_cull;
	// Every mesh's LOD groups then nodes, in mesh order (offsets recomputed below).
	std::vector<Table::Meshes::MeshletGroup> meshlet_group_rows;
	
	for (auto& mesh : data->meshes)
	{
	//	mesh.meshlets_offset = meshlets_count;
	//	meshlets_count += static_cast<uint>(mesh.meshlets.size());


		for (auto& meshet : mesh.meshlets)
		{

			Table::Meshes::Meshlet::Compiled meshlet_row;
			meshlet_row.primitiveCount = static_cast<uint>(meshet.primitive_indices.size() / 3);
			meshlet_row.primitiveOffset = primitive_ids / 3;

			meshlet_row.vertexCount = static_cast<uint>(meshet.unique_vertex_indices.size());
			meshlet_row.vertexOffset = unique_ids;

			meshlets.emplace_back(meshlet_row);

			meshlet_cull.emplace_back(meshet.cull_data);
			unique_ids_buffer.insert(unique_ids_buffer.end(), meshet.unique_vertex_indices.begin(), meshet.unique_vertex_indices.end());
			priimitive_ids_buffer.insert(priimitive_ids_buffer.end(), meshet.primitive_indices.begin(), meshet.primitive_indices.end());


			unique_ids += static_cast<uint>(meshet.unique_vertex_indices.size());
			primitive_ids += static_cast<uint>(meshet.primitive_indices.size());

		}

		meshlet_group_rows.insert(meshlet_group_rows.end(), mesh.lod_groups.begin(), mesh.lod_groups.end());
		meshlet_group_rows.insert(meshlet_group_rows.end(), mesh.lod_nodes.begin(), mesh.lod_nodes.end());
	}

	linear_allocator allocator;

	// Every block below starts a structured view.
	auto& device = RenderSystem::get().get_device();
	auto block = [&]<class T>(size_t count) {
		return allocator.allocate<T>(count, device.structured_buffer_alignment(sizeof(T)));
	};
	// Each mesh part's indices start a structured view too, so on the GPU they are
	// padded apart to a legal view offset (Vulkan: minStorageBufferOffsetAlignment).
	const size_t index_align = device.structured_buffer_alignment(sizeof(uint)) / sizeof(uint);
	std::vector<uint> gpu_indices;
	std::vector<size_t> gpu_index_offsets;
	for (auto& mesh : data->meshes)
	{
		gpu_indices.resize(math::round_up(gpu_indices.size(), index_align));
		gpu_index_offsets.push_back(gpu_indices.size());
		auto first = data->index_buffer.begin() + mesh.index_offset;
		gpu_indices.insert(gpu_indices.end(), first, first + mesh.index_count);
	}

	auto vertex_handle = block.operator()<Table::Meshes::mesh_vertex_input>(data->vertex_buffer.size());
	auto index_handle = block.operator()<uint>(gpu_indices.size());
	auto unique_index_handle = block.operator()<uint>(unique_ids_buffer.size());
	auto primitive_index_handle = block.operator()<uint>(priimitive_ids_buffer.size());
	auto meshlet_handle = block.operator()<Table::Meshes::Meshlet>(meshlets.size());
	auto meshlet_cull_handle = block.operator()<Table::Meshes::MeshletCullData>(meshlet_cull.size());
	auto meshlet_group_handle = block.operator()<Table::Meshes::MeshletGroup>(meshlet_group_rows.size());


	buffer = std::make_shared<HAL::Buffer>(RenderSystem::get().get_device(), HAL::ResourceDesc::buffer(allocator.get_max_usage(), HAL::ResFlags::ShaderResource | HAL::ResFlags::Immutable), HAL::HeapType::DEFAULT);



	vertex_buffer_view = buffer->create_view<HAL::StructuredBufferView<Table::Meshes::mesh_vertex_input>>(
		RenderSystem::get().get_device().get_static_gpu_data(),
		StructuredBufferViewDesc{
			vertex_handle.get_offset(),
			vertex_handle.get_size(),
			CounterType::None
		});


	index_buffer_view = buffer->create_view<HAL::StructuredBufferView<uint>>(
		RenderSystem::get().get_device().get_static_gpu_data(),
		StructuredBufferViewDesc{
			index_handle.get_offset(),
			index_handle.get_size(),
			CounterType::None
		});

	this->meshlets = buffer->create_view<HAL::StructuredBufferView<Table::Meshes::Meshlet>>(
		RenderSystem::get().get_device().get_static_gpu_data(),
		StructuredBufferViewDesc{
			meshlet_handle.get_offset(),
			meshlet_handle.get_size(),
			CounterType::None
		});
	meshlet_cull_datas = buffer->create_view<HAL::StructuredBufferView<Table::Meshes::MeshletCullData>>(
		RenderSystem::get().get_device().get_static_gpu_data(),
		StructuredBufferViewDesc{
			meshlet_cull_handle.get_offset(),
			meshlet_cull_handle.get_size(),
			CounterType::None
		});
	meshlet_groups = buffer->create_view<HAL::StructuredBufferView<Table::Meshes::MeshletGroup>>(
		RenderSystem::get().get_device().get_static_gpu_data(),
		StructuredBufferViewDesc{
			meshlet_group_handle.get_offset(),
			meshlet_group_handle.get_size(),
			CounterType::None
		});

	unique_indices = buffer->create_view<HAL::StructuredBufferView<uint>>(
		RenderSystem::get().get_device().get_static_gpu_data(),
		StructuredBufferViewDesc{
			unique_index_handle.get_offset(),
			unique_index_handle.get_size(),
			CounterType::None
		});

	primitive_indices = buffer->create_view<HAL::StructuredBufferView<uint>>(
		RenderSystem::get().get_device().get_static_gpu_data(),
		StructuredBufferViewDesc{
			primitive_index_handle.get_offset(),
			primitive_index_handle.get_size(),
			CounterType::None
		});


	auto list = (RenderSystem::get().get_device().get_upload_list());
	list->get_copy().update<Table::Meshes::mesh_vertex_input>(vertex_buffer_view, 0, data->vertex_buffer);
	list->get_copy().update<uint>(index_buffer_view, 0, gpu_indices);
	list->get_copy().update<Table::Meshes::Meshlet>(this->meshlets, 0, meshlets);
	list->get_copy().update<Table::Meshes::MeshletCullData>(meshlet_cull_datas, 0, meshlet_cull);
	list->get_copy().update<Table::Meshes::MeshletGroup>(meshlet_groups, 0, meshlet_group_rows);
	list->get_copy().update<uint>(unique_indices, 0, unique_ids_buffer);
	list->get_copy().update<uint>(primitive_indices, 0, priimitive_ids_buffer);

	list->execute_and_wait();

	meshes.reserve(data->meshes.size());

	uint64 meshlets_offset= 0;
	uint group_rows_offset = 0;
	for (auto& mesh : data->meshes)
	{
		meshes.emplace_back();
		auto & compiled=meshes.back();
		compiled.primitive = mesh.primitive->clone();
	compiled.material = mesh.material;
	compiled.base_meshlet_count = mesh.base_meshlet_count;
	compiled.lod_group_offset = group_rows_offset;
	compiled.lod_node_offset = group_rows_offset + static_cast<uint>(mesh.lod_groups.size());
	compiled.lod_node_count = static_cast<uint>(mesh.lod_nodes.size());
	group_rows_offset += static_cast<uint>(mesh.lod_groups.size() + mesh.lod_nodes.size());

			compiled.vertex_buffer_view = buffer->create_view<HAL::StructuredBufferView<Table::Meshes::mesh_vertex_input>>(
				RenderSystem::get().get_device().get_static_gpu_data(),
				StructuredBufferViewDesc{
					vertex_buffer_view.desc.offset + mesh.vertex_offset * sizeof(Table::Meshes::mesh_vertex_input),
					mesh.vertex_count * sizeof(Table::Meshes::mesh_vertex_input),
					CounterType::None
				});


			compiled.index_buffer_view = buffer->create_view<HAL::StructuredBufferView<uint>>(
				RenderSystem::get().get_device().get_static_gpu_data(),
				StructuredBufferViewDesc{
					index_buffer_view.desc.offset  + gpu_index_offsets[meshes.size() - 1] * sizeof(uint),
					mesh.index_count * sizeof(uint),
					CounterType::None
				});
			compiled.meshet_view.resource = buffer;
			compiled.meshet_view.desc = StructuredBufferViewDesc{
				this->meshlets.desc.offset  + meshlets_offset* sizeof(Table::Meshes::Meshlet),
				mesh.meshlets.size() * sizeof(Table::Meshes::Meshlet),
				CounterType::None
			};

			compiled.draw_arguments.start_index_location = static_cast<uint>(compiled.index_buffer_view.desc.offset/sizeof(uint));
			compiled.draw_arguments.index_count_per_instance = mesh.index_count;
			compiled.draw_arguments.base_vertex_location = 0;
			compiled.draw_arguments.instance_count = 1;
			compiled.draw_arguments.start_instance_location = 0;


			compiled.dispatch_mesh_arguments.thread_group_count_x = static_cast<uint>(math::divide_by_multiple(mesh.base_meshlet_count, 32));
			compiled.dispatch_mesh_arguments.thread_group_count_y = 1;
			compiled.dispatch_mesh_arguments.thread_group_count_z = 1;

			compiled.lod_dispatch_mesh_arguments.thread_group_count_x = compiled.lod_node_count;
			compiled.lod_dispatch_mesh_arguments.thread_group_count_y = 1;
			compiled.lod_dispatch_mesh_arguments.thread_group_count_z = 1;

		meshlets_offset+=mesh.meshlets.size() ;
	}
		for (int i = 0; i < nodes.size(); i++)
	{
		auto m = nodes[i]->mesh_id;
		if (m != -1)
			meshes[m].node_index = i;
	}

	init_gpu();
	build_rt_proxies();
	mark_changed();
}
AssetStorage::ptr  MeshAsset::register_new(std::wstring name, Guid g)
{
	if (meshes.size())
		return  Asset::register_new(name, g);

	return nullptr;
}

MeshAsset::MeshAsset()
{
}

void MeshAsset::save_partitions(FileDataStorage& storage)
{
	if (quanta.empty())
		return;

	// The live meshes: the writer only reads them, and copies the pages still in the asset file from that file.
	Quanta::AssetPartition partition;
	partition.meshes = quanta;
	storage.put("quanta", partition);
}

void MeshAsset::after_save(FileDataStorage& storage)
{
	const auto in_saved_file = [&](const std::shared_ptr<Quanta::Mesh>& mesh)
	{
		if (!mesh || mesh->file.empty())
			return false;
		std::error_code ec;
		return mesh->file == storage.get_path() || std::filesystem::equivalent(mesh->file, storage.get_path(), ec);
	};

	// A mesh with no file (just imported) moves into the one just written and lets go of its page bytes, like a mesh
	// loaded from it. Unless the pages are to stay in memory anyway.
	const auto in_memory_only = [&](const std::shared_ptr<Quanta::Mesh>& mesh)
	{
		return mesh && mesh->file.empty() && !Quanta::keep_page_data();
	};

	// Meshes that read their pages from the file just replaced point into its old layout and take the new one. One
	// loaded from another file is still right as it is.
	const bool any = std::any_of(quanta.begin(), quanta.end(), [&](const auto& mesh) { return in_saved_file(mesh) || in_memory_only(mesh); });
	if (!any || !storage.has("quanta"))
		return;

	// Runs with FileDataStorage::relocation_mutex() held (AssetStorage::save), which every reader of page bytes,
	// page offsets and Mesh::file holds shared: none sees a mesh half switched.
	Quanta::AssetPartition fresh;
	if (!storage.get("quanta", fresh) || fresh.meshes.size() != quanta.size())
	{
		Log::get() << Log::level_error << "mesh asset " << convert(name) << ": Quanta pages not found in the saved file" << Log::endl;
		return;
	}

	for (size_t i = 0; i < quanta.size(); i++)
	{
		const bool move = in_saved_file(quanta[i]);
		const bool adopt = !move && in_memory_only(quanta[i]);
		if ((!move && !adopt) || !fresh.meshes[i])
			continue;

		auto& live = quanta[i]->pages;
		const auto& saved = fresh.meshes[i]->pages;
		if (live.size() != saved.size())
			continue;
		for (size_t p = 0; p < live.size(); p++)
		{
			live[p].file_offset = saved[p].file_offset;
			live[p].file_size = saved[p].file_size;
		}

		if (adopt)
		{
			quanta[i]->file = storage.get_path();
			for (auto& page : live)
			{
				page.data.clear();
				page.data.shrink_to_fit();
			}
		}
	}
}

void MeshAsset::load_partitions(FileDataStorage& storage, universal_context* context)
{
	if (!storage.has("quanta"))
		return;

	// The mesh still renders from its meshlets without Quanta, so a damaged entry is not worth failing the load.
	try
	{
		PROFILE(L"mesh_load_partitions");
		Quanta::AssetPartition partition;
		{
			PROFILE(L"mesh_load_quanta_partition");
			storage.get("quanta", partition, context);
		}
		quanta = std::move(partition.meshes);
		resave_after_load = partition.old_layout;
		build_rt_proxies();
	}
	catch (const std::exception& e)
	{
		Log::get() << "quanta data not loaded: " << e.what() << Log::endl;
	}
}

std::shared_ptr<MeshAssetInstance> MeshAsset::create_instance()
{
	return std::make_shared<MeshAssetInstance>(get_ptr<MeshAsset>());
}

void MeshAsset::try_register()
{
	if (meshes.size())
		Asset::try_register();
}


void MeshAsset::update_preview(HAL::Texture::ptr preview)
{
    // See MaterialAsset::update_preview.
	if (!AssetRenderer::is_good()) return;

	if (!preview || !preview->is_rt())
		preview.reset(new HAL::Texture(RenderSystem::get().get_device(), HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, { 256, 256 }, 1, 6, HAL::ResFlags::ShaderResource | HAL::ResFlags::RenderTarget | HAL::ResFlags::UnorderedAccess)));

	if (!preview_mesh)
		preview_mesh.reset(new MeshAssetInstance(get_ptr<MeshAsset>()));

	// A draw skips every material whose pipeline is not built yet, and this is the render thread, which
	// must not wait for the shaders: come back when they are.
	for (auto& ref : materials)
	{
		MaterialAsset::ptr material = *ref;

		if (material && material->has_pipeline() && !material->is_ready_to_draw())
		{
			AssetRenderer::defer_preview();
			return;
		}
	}

	AssetRenderer::get().draw(preview_mesh, preview);
}

template<class Archive>
void MeshAssetInstance::serialize(Archive& ar)
{
	SAVE_PARENT(AssetHolder);
	SAVE_PARENT(SceneObject);

	ar& NVP(overrided_material);
	ar& NVP(mesh_asset);
	ar& NVP(type);

	IF_LOAD()
		init_asset();
}

MeshAssetInstance::MeshAssetInstance(MeshAsset::ptr asset) : mesh_asset(this)
{
	PROFILE(L"instance_ctor");
	mesh_asset = register_asset(asset);
	this->overrided_material.clear();// = mesh_asset->get_mesh()->materials;

	{
		PROFILE(L"instance_register_materials");
		for (auto& m : mesh_asset->materials)
			this->overrided_material.push_back(register_asset(*m));
	}

	init_asset();
	name = asset->get_name();
}

MeshAssetInstance::MeshAssetInstance() : mesh_asset(this)
{
}

void MeshAssetInstance::override_material(size_t i, MaterialAsset::ptr mat)
{

	auto& info = rendering[i];
	Scene* render_scene = dynamic_cast<Scene*>(scene);

	auto meshpart = meshpart_handle.map(i);//  render_scene->mesh_infos->map_elements(meshpart_handle.get_offset(), rendering_count);

	overrided_material[info.material_id] = register_asset(mat);
	rendering[i].material = overrided_material[info.material_id]->get_ptr<MaterialAsset>().get();

	// Scene caches the material/pipeline sets derived from rendering[].
	++Materials::UniversalMaterial::pipeline_epoch;

	meshpart[0].material_id = static_cast<Materials::UniversalMaterial*>(rendering[i].material)->get_material_id();
	meshpart[0].mesh_cb = info.compiled_mesh_info.compiled();
	meshpart[0].meshinstance_cb = mesh_instance_info.compiled();

	meshpart[0].draw_commands = info.dispatch_mesh_arguments;
	meshpart[0].lod_draw_commands = info.lod_dispatch_mesh_arguments;
	meshpart[0].quanta_draw_commands = info.quanta_dispatch_mesh_arguments;
	meshpart[0].node_offset = info.mesh_info.GetNode_offset();
	meshpart[0].meshlet_count = info.meshlet_count;

	meshpart_handle.write(i, meshpart);

	// The raster path reads material_id out of meshpart (just written
	// above) fresh every frame, but RTX picks its shader via the TLAS
	// instance's hit_group_index, which is only baked in update_rtx_instance()
	// -- called from on_add() and from update_transforms() (and only there
	// if the object actually moved). Without this, a material override only
	// reaches RTX rays if the object happens to move afterward; it otherwise
	// keeps hitting the old material's shader record.
	if (scene)
	{
		update_rtx_instance();
		scene->on_changed(this);
	}
}

void MeshAssetInstance::on_asset_change(Asset::ptr asset)
{
	PROFILE(L"instance_on_asset_change");
	if (asset->get_type() == AssetType::Material)
	{
		// A transparency-mode change alters this instance's TLAS mask/flags.
		if (scene)
			update_rtx_instance();
	}
	if (scene)
	{
		PROFILE(L"instance_on_asset_change_scene_event");
		scene->on_changed(this);
	}
}

MeshAssetInstance::~MeshAssetInstance()
{
}
void MeshAssetInstance::on_add(SceneObject* parent)
{
	PROFILE(L"instance_on_add");

	auto old_scene = scene;

	// Compute real world bounds/transform before SceneObject::on_add()
	// below fires on_element_add -- otherwise listeners (VSM's invalidation
	// tracker) observe this object's still-default (0,0,0) bounds instead of
	// its real placement, since update_transforms() normally only runs on
	// the next per-frame scene update pass (Scene::update_transforms(),
	// called once/frame from think()), not at insertion time.
	// this->parent/this->scene are set here so update_transforms() has what
	// it needs (parent->global_transform, and MeshAssetInstance's own
	// override calls update_rtx_instance() which needs a valid scene) --
	// harmlessly redundant with parent_type::on_add() doing the same
	// assignment again inside SceneObject::on_add() right below.
	if (!old_scene && parent && parent->scene)
	{
		this->parent = parent;
		this->scene  = parent->scene;
		PROFILE(L"instance_on_add_update_transforms");
		update_transforms();
	}

	{
		// Fires Scene::on_element_add: the scene caches, the VSM tracker, VoxelGI and any other listener.
		PROFILE(L"instance_on_add_scene_events");
		SceneObject::on_add(parent);
	}

	if (!old_scene && scene)
	{
		PROFILE(L"instance_on_add_register_parts");

		Scene* render_scene = dynamic_cast<Scene*>(scene);

		render_scene->mesh_infos->allocate(meshpart_handle, rendering_count);
		auto meshpart = meshpart_handle.map();//  render_scene->mesh_infos->map_elements(meshpart_handle.get_offset(), rendering_count);



		int i = 0;
		for (auto& info : rendering)
		{
			meshpart[i].mesh_cb = info.compiled_mesh_info.compiled();
			meshpart[i].meshinstance_cb = mesh_instance_info.compiled();

			meshpart[i].material_id = static_cast<Materials::UniversalMaterial*>(info.material)->get_material_id();
			meshpart[i].draw_commands = info.dispatch_mesh_arguments;
			meshpart[i].lod_draw_commands = info.lod_dispatch_mesh_arguments;
			meshpart[i].quanta_draw_commands = info.quanta_dispatch_mesh_arguments;
			meshpart[i].node_offset = info.mesh_info.GetNode_offset();
			meshpart[i].meshlet_count = info.meshlet_count;


			render_scene->command_ids[static_cast<int>(type)].insert(static_cast<uint>(meshpart_handle.get_offset()) + i);
			render_scene->command_ids[static_cast<int>(MeshType::All)].insert(static_cast<uint>(meshpart_handle.get_offset()) + i);


			i++;
		}

		meshpart_handle.write(0, meshpart);

		update_rtx_instance();
	}
}


void MeshAssetInstance::on_remove()
{
	auto old_scene = scene;
	SceneObject::on_remove();

	if (old_scene && !scene)
	{
		int i = 0;
		for (auto& info : rendering)
		{
			old_scene->command_ids[static_cast<int>(type)].erase(static_cast<uint>(meshpart_handle.get_offset()) + i);
			old_scene->command_ids[static_cast<int>(MeshType::All)].erase(static_cast<uint>(meshpart_handle.get_offset()) + i);
			i++;
		}
		meshpart_handle.free();
		meshpart_handle = typed_handle<Table::Meshes::MeshCommandData>();
	}
}

void MeshAssetInstance::update_rtx_instance()
{
	if (!RenderSystem::get().get_device().is_ray_query_supported()) return;

	PROFILE(L"instance_update_rtx");
	mesh_asset->wait_for_blas();
	if (!ras_handle) scene->raytrace->allocate(ras_handle, rendering_count);

	if (ras_handle)
	{
		auto ras = ras_handle.map();

		int i = 0;
		for (auto& info : rendering)
		{


			HAL::InstanceDesc instance_desc = {};

			instance_desc.transform = to_transform3x4(global_transform);

			auto material = static_cast<Materials::UniversalMaterial*>(info.material);
			auto mode = material->get_transparency_mode();

			instance_desc.mask = (uint)(mode == Meshes::TransparencyMode::Translucent ? Meshes::RTInstanceMask::Translucent : Meshes::RTInstanceMask::Opaque);
			instance_desc.acceleration_structure = info.ras->get_gpu_address().get_ptr();
			instance_desc.instance_id = info.node_id;
			// Hit groups exist only with ray tracing pipelines; inline RayQuery ignores the index.
			instance_desc.hit_group_index = RenderSystem::get().get_device().is_rtx_supported() ? RTX::get().rtx.get_index(material) : 0;

			// Phase 5.19: the BLAS geometry itself is always built OPAQUE
			// (see init_gpu() above -- one BLAS per raw mesh part, shared
			// across however many differently-materialed instances use it,
			// so the opaque/non-opaque decision can only be made here, per
			// INSTANCE, not at BLAS build time). FORCE_NON_OPAQUE lets any
			// non-opaque candidate hit actually reach a RayQuery's
			// CandidateType() check instead of being auto-committed --
			// needed for VSM's blocker-search verify ray to see cutout
			// materials as anything other than solid. Translucent is forced
			// opaque instead: glass must never reach the Masked any-hit
			// (which would IgnoreHit() it wherever opacity < 0.5).
			instance_desc.flags = mode == Meshes::TransparencyMode::Masked ? (uint)HAL::RaytracingInstanceFlags::FORCE_NON_OPAQUE
				: mode == Meshes::TransparencyMode::Translucent ? (uint)HAL::RaytracingInstanceFlags::FORCE_OPAQUE
				: (uint)HAL::RaytracingInstanceFlags::NONE;


			ras[i] = instance_desc;

			i++;


		}
		ras_handle.write(0, ras);
	}
}

bool MeshAssetInstance::update_transforms()
{
	bool res = SceneObject::update_transforms();

	if (res || need_update_mats)
	{

		auto gpu_nodes = nodes_handle.map();
		int i = 0;
		for (auto& info : rendering)
		{
			/*	uint index = static_cast<uint>(info.mesh_info.GetNode_offset());*/
			uint index = static_cast<uint>(info.mesh_info.GetNode_offset()) - static_cast<uint>(nodes_handle.get_offset());
			auto& p = info.primitive;

			if (!info.primitive_global)
				info.primitive_global = std::make_shared<AABB>();

			mat4x4 prev_mat = info.global_mat;
			info.global_mat = nodes[index].asset_node->mesh_matrix * global_transform;
			info.primitive_global->apply_transform(p, info.global_mat);

			//auto& my_node = gpu_nodes[info.mesh_info.GetNode_offset()];
			auto& my_node = gpu_nodes[static_cast<uint>(info.mesh_info.GetNode_offset() - nodes_handle.get_offset())];
			my_node.node_global_matrix = info.global_mat;
			my_node.node_global_matrix_prev = prev_mat;

			my_node.node_inverse_matrix = info.global_mat;
			my_node.node_inverse_matrix.inverse();


			my_node.aabb.min = float4(info.primitive->get_min(), 0);
			my_node.aabb.max = float4(info.primitive->get_max(), 0);


			need_update_mats = prev_mat != info.global_mat;

		}


		update_rtx_instance();

		nodes_handle.write(0, gpu_nodes);
		if (scene)
			scene->on_moved(this);


	}
	return res;
}


bool MeshAssetInstance::init_ras(HAL::CommandList::ptr list)
{
	if (!RenderSystem::get().get_device().is_ray_query_supported()) return false;



	return true;
}

void MeshAssetInstance::update_nodes()
{
	PROFILE(L"instance_update_nodes");
	//	primitive.reset(new AABB());

	nodes_count = 0;
	rendering_count = 0;

	// The debug view's capture slots (MeshletCaptureWrite): one per original cluster of the DAG, then 16 per Quanta
	// group (a group holds at most 16 clusters), so a Quanta draw records its cut the same way.
	auto mask_words_for = [&](int mesh_id)
	{
		uint words = UniversalMeshletMaskManager::words_for(static_cast<uint>(mesh_asset->meshes[mesh_id].meshet_view.desc.size / sizeof(Table::Meshes::Meshlet)));
		if (size_t(mesh_id) < mesh_asset->quanta.size() && mesh_asset->quanta[mesh_id])
			words += UniversalMeshletMaskManager::words_for(static_cast<uint>(mesh_asset->quanta[mesh_id]->groups.size()) * 16);
		return words;
	};

	uint mask_words = 0;
	mesh_asset->root_node.iterate([&](MeshNode* m)
	{
		nodes_count++;
		rendering_count += (m->mesh_id != -1);
		if (m->mesh_id != -1)
			mask_words += mask_words_for(m->mesh_id);
		return true;
	});

	// One contiguous id block per instance, fixed for its lifetime. It must not
	// depend on scene membership: recompiling compiled_mesh_info on add/remove
	// frees the old CB while in-flight GPU work (asset previews re-add their
	// object every draw) still reads it.
	static std::atomic<uint> next_object_id = 1;
	uint first_object_id = next_object_id.fetch_add(static_cast<uint>(rendering_count));


	UniversalNodesManager::get().allocate(nodes_handle, nodes_count);
	UniversalRTXManager::get().allocate(instance_handle, rendering_count);
	UniversalMeshletMaskManager::get().allocate(meshlet_mask_handle, std::max(mask_words, 1u));
	uint mask_offset = static_cast<uint>(meshlet_mask_handle.get_offset());


	nodes_buffer_view = UniversalNodesManager::get().buffer.resource->create_view<HAL::StructuredBufferView<Table::Meshes::node_data>>(
		RenderSystem::get().get_device().get_static_gpu_data(),
		StructuredBufferViewDesc{
			(uint)nodes_handle.get_offset_in_bytes(),
			(uint)nodes_handle.get_size_in_bytes(),
			CounterType::None
		});
	Slots::Meshes::MeshInstanceInfo instance_info;

	instance_info.GetVertexes() = mesh_asset->vertex_buffer_view;
	instance_info.GetIndices() = mesh_asset->index_buffer_view;
	instance_info.GetMeshletCullData() = mesh_asset->meshlet_cull_datas;
	instance_info.GetMeshletGroups() = mesh_asset->meshlet_groups;
	instance_info.GetMeshlets() = mesh_asset->meshlets;

	instance_info.GetUnique_indices() = mesh_asset->unique_indices;
	instance_info.GetPrimitive_indices() = mesh_asset->primitive_indices;

	auto& quanta_residency = Quanta::Residency::get();
	instance_info.GetQuanta_pages() = quanta_residency.pages.buffer.structured_buffer;
	instance_info.GetQuanta_groups() = quanta_residency.groups.buffer.structured_buffer;
	instance_info.GetQuanta_nodes() = quanta_residency.nodes.buffer.structured_buffer;
	instance_info.GetQuanta_page_slots() = quanta_residency.page_slots.buffer.structured_buffer;

	quanta_residents.assign(mesh_asset->quanta.size(), nullptr);
	{
		// All the parts at once. One that does not fit (out of room in the shared tables) comes back null and stays
		// on its regular meshlets.
		PROFILE(L"instance_quanta_acquire");

		std::vector<std::shared_ptr<Quanta::Mesh>> to_acquire;
		std::vector<size_t> part_of;
		for (size_t q = 0; q < mesh_asset->quanta.size(); q++)
			if (mesh_asset->quanta[q])
			{
				to_acquire.push_back(mesh_asset->quanta[q]);
				part_of.push_back(q);
			}

		auto acquired = quanta_residency.acquire_many(to_acquire);
		for (size_t i = 0; i < acquired.size(); i++)
			quanta_residents[part_of[i]] = std::move(acquired[i]);
	}

	mesh_instance_info = instance_info.compile(RenderSystem::get().get_device().get_static_gpu_data());
	auto gpu_nodes = nodes_handle.map();
	auto gpu_instances = instance_handle.map();

	nodes_indexes.resize(mesh_asset->nodes.size());
	nodes.clear();
	rendering.clear();

	// rendering[] is rebuilt below, so any Scene cache derived from it is stale.
	++Materials::UniversalMaterial::pipeline_epoch;

	std::function<bool(MeshNode*)> f = [&](MeshNode* node)->bool
	{

		if (node->mesh_id == -1) return true;
		int m = node->mesh_id;
		//	for (auto& m : node->meshes)
		{
			nodes.emplace_back(node);



			RenderInfo info;

			info.vertex_buffer_view = mesh_asset->meshes[m].vertex_buffer_view;
			info.index_buffer_view = mesh_asset->meshes[m].index_buffer_view;
			info.draw_arguments = mesh_asset->meshes[m].draw_arguments;
			info.dispatch_mesh_arguments = mesh_asset->meshes[m].dispatch_mesh_arguments;
			info.lod_dispatch_mesh_arguments = mesh_asset->meshes[m].lod_dispatch_mesh_arguments;
			info.quanta_dispatch_mesh_arguments = {};
			info.quanta_dispatch_mesh_arguments.thread_group_count_y = 1;
			info.quanta_dispatch_mesh_arguments.thread_group_count_z = 1;
			if (size_t(m) < quanta_residents.size() && quanta_residents[m])
			{
				info.mesh_info.GetQuanta_node_offset() = static_cast<uint>(quanta_residents[m]->node_offset());
				info.mesh_info.GetQuanta_node_count() = static_cast<uint>(quanta_residents[m]->mesh->nodes.size());
				info.mesh_info.GetQuanta_group_offset() = static_cast<uint>(quanta_residents[m]->group_offset());
				info.quanta_dispatch_mesh_arguments.thread_group_count_x = info.mesh_info.GetQuanta_node_count();
			}


			info.primitive = mesh_asset->meshes[m].primitive;

			info.primitive_global = std::make_shared<AABB>();



			info.global_mat = nodes.back().asset_node->mesh_matrix * global_transform;

			info.primitive_global->apply_transform(info.primitive, info.global_mat);


			//	node_buffer[node->index] = mat;
				//if(nodes_ptr) 

			info.mesh_info.GetVertex_offset_local() = static_cast<uint>(info.vertex_buffer_view.desc.offset/sizeof(Table::Meshes::mesh_vertex_input));

			info.mesh_info.GetMeshlet_offset_local() = static_cast<uint>((mesh_asset->meshes[m].meshet_view.desc.offset-mesh_asset->meshlets.desc.offset)/sizeof(Table::Meshes::Meshlet));





			info.mesh_info.GetNode_offset() = static_cast<uint>(nodes_handle.get_offset() + nodes.size() - 1);

			info.mesh_info.GetMeshlet_count() = mesh_asset->meshes[m].base_meshlet_count;
			info.mesh_info.GetLod_meshlet_count() = static_cast<uint>(mesh_asset->meshes[m].meshet_view.desc.size/sizeof(Table::Meshes::Meshlet));
			info.mesh_info.GetObject_id() = first_object_id + static_cast<uint>(rendering.size());
			info.mesh_info.GetMeshlet_mask_offset() = mask_offset;
			info.mesh_info.GetLod_group_offset() = mesh_asset->meshes[m].lod_group_offset;
			info.mesh_info.GetLod_node_offset() = mesh_asset->meshes[m].lod_node_offset;
			info.mesh_info.GetLod_node_count() = mesh_asset->meshes[m].lod_node_count;
			mask_offset += mask_words_for(m);

			info.meshlet_offset = info.mesh_info.GetMeshlet_offset_local();
			info.meshlet_count = info.mesh_info.GetMeshlet_count();

			/*	auto& my_node = gpu_nodes[static_cast<uint>(info.mesh_info.GetNode_offset())];*/
			auto& my_node = gpu_nodes[static_cast<uint>(info.mesh_info.GetNode_offset() - nodes_handle.get_offset())];
			my_node.node_global_matrix = info.global_mat;
			my_node.node_inverse_matrix = info.global_mat;
			my_node.node_inverse_matrix.inverse();

			my_node.node_global_matrix_prev = info.global_mat;

			my_node.aabb.min = float4(info.primitive->get_min(), 0);
			my_node.aabb.max = float4(info.primitive->get_max(), 0);

			info.material_id = static_cast<uint>(mesh_asset->meshes[m].material);
			info.material = overrided_material[info.material_id]->get_ptr<MaterialAsset>().get();
			info.compiled_mesh_info = info.mesh_info.compile(RenderSystem::get().get_device().get_static_gpu_data());
			info.mesh_instance_info = mesh_instance_info;
			info.ras = mesh_asset->meshes[m].ras;

			//ASSERT(info.ras);

			info.node_id = static_cast<uint>(instance_handle.get_offset() + nodes.size() - 1);
			auto& my_instance = gpu_instances[static_cast<uint>(nodes.size()) - 1];
			// The hit shaders read the triangles the BLAS was built from.
			const auto& compiled_part = mesh_asset->meshes[m];
			my_instance.vertexes = (compiled_part.rt_buffer ? compiled_part.rt_vertex_buffer_view : info.vertex_buffer_view).structured_buffer.get_offset();
			my_instance.indices = (compiled_part.rt_buffer ? compiled_part.rt_index_buffer_view : info.index_buffer_view).structured_buffer.get_offset();
			my_instance.material_id = static_cast<Materials::UniversalMaterial*>(info.material)->get_material_id();
			my_instance.node_offset = static_cast<uint>(info.mesh_info.GetNode_offset());

			rendering.push_back(info);
		}


		return true;
	};

	mesh_asset->root_node.iterate(f);

	nodes_handle.write(0, gpu_nodes);

	instance_handle.write(0, gpu_instances);

}


void MeshAssetInstance::init_asset()
{
	//Mesh::ptr mesh = mesh_asset->get_mesh();
	// set_local_transform(mesh_asset->local_transform);

	if (mesh_asset->primitive)
		set_primitive(mesh_asset->primitive->clone());

	update_nodes();
	//mesh_root(mesh_asset->root_node);
}


void MeshNode::iterate(std::function<bool(MeshNode*)> f)
{
	if (f(this))
	{
		for (auto& c : childs)
			c.iterate(f);
	}
}

void MeshAsset::shutdown()
{
	preview_mesh.reset();
}

MeshAsset::~MeshAsset()
{
	// The GPU may still be building from this asset's buffers.
	wait_for_blas();
	materials.clear();
}

void MeshAsset::reload_resource()
{
}

MeshAssetInstance::MeshAssetNode::MeshAssetNode(MeshNode* node)
{
	asset_node = node;
}

UniversalRTXManager::UniversalRTXManager() : HAL::VirtualGPUBuffer<Table::Meshes::RaytraceInstanceInfo>(RenderSystem::get().get_device(), max_nodes_size)
{
}

UniversalMeshInstanceManager::UniversalMeshInstanceManager() : HAL::VirtualGPUBuffer<Table::Meshes::MeshInstanceInfo>(RenderSystem::get().get_device(), max_nodes_size)
{
}

UniversalNodesManager::UniversalNodesManager() : HAL::VirtualGPUBuffer<Table::Meshes::node_data>(RenderSystem::get().get_device(), max_nodes_size)
{
}

UniversalMaterialInfoPartManager::UniversalMaterialInfoPartManager() : HAL::VirtualGPUBuffer<Table::Meshes::MaterialCommandData>(RenderSystem::get().get_device(), max_commands_size)
{
}

UniversalMeshletMaskManager::UniversalMeshletMaskManager() : HAL::VirtualGPUBuffer<uint>(RenderSystem::get().get_device(), max_words, CounterType::None,
	HAL::ResFlags::ShaderResource | HAL::ResFlags::UnorderedAccess)
{
	buffer.resource->set_name("universal_meshlet_mask_manager");
}

void SceneFrameManager::prepare(HAL::CommandList::ptr& command_list, Scene& scene)
{
	auto timer = command_list->start(L"Upload data");

	UniversalNodesManager::get().prepare(command_list);

	UniversalMeshInstanceManager::get().prepare(command_list);
	// Quanta's pages, groups and nodes for the instances above (and the Quanta draw reading them).
	Quanta::Residency::get().prepare(command_list);
	if (TextureStreaming::Manager::supported())
	{
		TextureStreaming::Manager::get().prepare(command_list);
	}
	//	universal_mesh_info_part_manager::get().prepare(command_list);
	UniversalMaterialInfoPartManager::get().prepare(command_list);
	UniversalRTXManager::get().prepare(command_list);
	// Maps tiles for newly allocated ranges; never uploads (the GPU writes it).
	UniversalMeshletMaskManager::get().prepare(command_list);

	scene.mesh_infos->prepare(command_list);
	scene.raytrace->prepare(command_list);

}
