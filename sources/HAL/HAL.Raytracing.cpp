module HAL:Raytracing;
import :Queue;
import :Device;
import :CommandList;

using namespace HAL;

HAL::RaytracingAccelerationStructure::RaytracingAccelerationStructure(Device& device, std::vector<GeometryDesc> desc,
	CommandList::ptr list, BlasStorage* storage)
{
	HAL::RaytracingBuildDescBottomInputs inputs;
	inputs.flags = RaytracingBuildFlags::PREFER_FAST_TRACE;
	inputs.geometry = desc;

	auto bottom_level_prebuild_info = [&]
	{
		PROFILE(L"blas_prebuild_info");
		return device.calculate_buffers(inputs);
	}();

	HAL::RaytracingBuildDescStructure bottom_level_build_desc;
	{
		PROFILE(L"blas_create_buffers");
		if (storage && device.shares_blas_storage())
		{
			auto result = storage->allocate_result(bottom_level_prebuild_info.result_data_max_size_in_bytes);
			auto scratch = storage->allocate_scratch(bottom_level_prebuild_info.scratch_data_size_in_bytes);
			blas_result = result.buffer;
			blas_scratch = scratch.buffer;
			blas_address = blas_result->get_resource_address().offset(result.offset);
			bottom_level_build_desc.dest_acceleration_structure_data = blas_address;
			bottom_level_build_desc.scratch_acceleration_structure_data = blas_scratch->get_resource_address().offset(scratch.offset);
		}
		else
		{
			scratch_buffer = StructuredBufferView<std::byte>(device, bottom_level_prebuild_info.scratch_data_size_in_bytes, CounterType::None,  HAL::ResFlags::Raytracing | HAL::ResFlags::ShaderResource, HeapType::DEFAULT);
			prev_buffer = StructuredBufferView<std::byte>(device, bottom_level_prebuild_info.result_data_max_size_in_bytes, CounterType::None,  HAL::ResFlags::Raytracing | HAL::ResFlags::ShaderResource, HeapType::DEFAULT);
			cur_buffer = &prev_buffer;
			bottom_level_build_desc.dest_acceleration_structure_data = prev_buffer.get_resource_address();
			bottom_level_build_desc.scratch_acceleration_structure_data = scratch_buffer.get_resource_address();
		}
	}

	{
		PROFILE(L"blas_build_record");
		list->get_compute().build_ras(bottom_level_build_desc, inputs);
	}
}

HAL::RaytracingAccelerationStructure::RaytracingAccelerationStructure(Device& device, std::vector<InstanceDesc> instances)
{
	auto list = (device.get_queue(CommandListType::DIRECT)->get_free_list());
	list->begin(L"RaytracingAccelerationStructure");

	HAL::RaytracingBuildDescTopInputs inputs;
	inputs.flags = RaytracingBuildFlags::ALLOW_UPDATE;
	inputs.num_descs = static_cast<uint>(instances.size());

	if (instances.size())
	{
		inputs.instances = list->place_raw(instances);
	}

	auto top_level_prebuild_info = device.calculate_buffers(inputs);

	handle_table = device.get_static_gpu_data().alloc_descriptor(2, DescriptorHeapIndex{ HAL::DescriptorHeapType::CBV_SRV_UAV, HAL::DescriptorHeapFlags::ShaderVisible });
	raytracing_handles[0] = HLSL::RaytracingAccelerationStructure(handle_table[0]);
	raytracing_handles[1] = HLSL::RaytracingAccelerationStructure(handle_table[1]);
	ensure_tlas_storage(device, 0, top_level_prebuild_info.result_data_max_size_in_bytes);
	ensure_tlas_storage(device, 1, top_level_prebuild_info.result_data_max_size_in_bytes);

	// Address space, mapped as it is needed. A scene holds up to 1M instances, whose build took 72 MB on NVIDIA.
	scratch_info = std::make_shared<VirtualGPUBuffer<std::byte>>(device, 1024 * 1024 * 128, CounterType::None, HAL::ResFlags::UnorderedAccess | HAL::ResFlags::ShaderResource);
	scratch_info->reserve(*list, top_level_prebuild_info.scratch_data_size_in_bytes);

	RaytracingBuildDescStructure top_level_build_desc;
	{
		top_level_build_desc.dest_acceleration_structure_data = tlas_storage[0].get_resource_address();
		top_level_build_desc.scratch_acceleration_structure_data = scratch_info->buffer.get_resource_address();
	}

	list->get_compute().build_ras(top_level_build_desc, inputs);

	list->execute_and_wait();

	built_size = inputs.num_descs;

	scratch_buffer = scratch_info->buffer;
	cur_buffer = &tlas_storage[current];
}

void HAL::RaytracingAccelerationStructure::ensure_tlas_storage(Device& device, int index, uint64 size)
{
	auto& storage = tlas_storage[index];
	const uint64 capacity = storage.resource ? storage.get_desc().as_buffer().size_in_bytes : 0;
	if (capacity >= size && capacity) return;

	// Grown buffers double, so a growing scene reallocates only a few times.
	const uint64 new_size = std::max<uint64>({ size, capacity * 2, 64 * 1024 });
	storage = StructuredBufferView<std::byte>(device, new_size, CounterType::None,
		HAL::ResFlags::Raytracing | HAL::ResFlags::ShaderResource, HeapType::DEFAULT);
	storage.resource->set_name("TLAS");
	raytracing_handles[index].create(storage.resource);
}

HAL::RaytracingAccelerationStructure::Build HAL::RaytracingAccelerationStructure::update(CommandList::ptr list, uint size,
	ResourceAddress address, bool same_instances)
{
	const bool refit = same_instances && size == built_size && built != current && refits < max_refits;

	HAL::RaytracingBuildDescTopInputs inputs;
	inputs.flags = RaytracingBuildFlags::ALLOW_UPDATE;
	inputs.num_descs = size;
	inputs.instances = address;

	auto& device = tlas_storage[built].resource->get_device();
	auto top_level_prebuild_info = device.calculate_buffers(inputs);

	scratch_info->reserve(*list, refit ? top_level_prebuild_info.update_scratch_data_size_in_bytes
		: top_level_prebuild_info.scratch_data_size_in_bytes);
	ensure_tlas_storage(device, current, top_level_prebuild_info.result_data_max_size_in_bytes);
	cur_buffer = &tlas_storage[current];

	HAL::RaytracingBuildDescStructure top_level_build_desc;
	top_level_build_desc.dest_acceleration_structure_data = tlas_storage[current].get_resource_address();
	top_level_build_desc.scratch_acceleration_structure_data = scratch_info->buffer.get_resource_address();
	if (refit)
	{
		// Only on the build itself: the sizes above are those of the full build the refit starts from.
		inputs.flags |= RaytracingBuildFlags::PERFORM_UPDATE;
		top_level_build_desc.source_acceleration_structure_data = tlas_storage[built].get_resource_address();
	}
	list->get_compute().build_ras(top_level_build_desc, inputs);

	built = current;
	built_size = size;
	refits = refit ? refits + 1 : 0;
	return refit ? Build::Refit : Build::Full;
}

HAL::RaytracingAccelerationStructure::BlasStorage::Range HAL::RaytracingAccelerationStructure::BlasStorage::allocate(
	Chunk& chunk, uint64 size, uint64 chunk_size, const char* name)
{
	// The alignment D3D12 requires of an acceleration structure and of scratch memory.
	constexpr uint64 alignment = 256;
	size = std::max<uint64>((size + alignment - 1) / alignment * alignment, alignment);

	auto create = [&](uint64 bytes)
	{
		auto buffer = std::make_shared<HAL::Buffer>(device,
			HAL::ResourceDesc::buffer(bytes, HAL::ResFlags::Raytracing | HAL::ResFlags::ShaderResource), HeapType::DEFAULT);
		buffer->set_name(name);
		return buffer;
	};

	// Bigger than a chunk: its own buffer, the chunk in use keeps its free tail.
	if (size > chunk_size)
		return { create(size), 0 };

	if (!chunk.buffer || chunk.used + size > chunk.capacity)
	{
		// Chunks start small and double up to chunk_size: most assets have a few small parts, and a full-size chunk
		// for each of them would hold tens of megabytes for nothing.
		constexpr uint64 first_chunk = 1024 * 1024;
		chunk.next_size = std::min(chunk_size, std::max(first_chunk, chunk.next_size * 2));
		chunk.capacity = std::max(chunk.next_size, size);
		chunk.buffer = create(chunk.capacity);
		chunk.used = 0;
	}

	Range range{ chunk.buffer, chunk.used };
	chunk.used += size;
	return range;
}

HAL::RaytracingAccelerationStructure::BlasStorage::Range HAL::RaytracingAccelerationStructure::BlasStorage::allocate_result(uint64 size)
{
	return allocate(result, size, 64ull * 1024 * 1024, "BLAS storage");
}

HAL::RaytracingAccelerationStructure::BlasStorage::Range HAL::RaytracingAccelerationStructure::BlasStorage::allocate_scratch(uint64 size)
{
	return allocate(scratch, size, 32ull * 1024 * 1024, "BLAS scratch");
}

HAL::ResourceAddress HAL::RaytracingAccelerationStructure::get_gpu_address() const
{
	if (!cur_buffer)
		return blas_address;

	return cur_buffer->get_resource_address();
}

void HAL::RaytracingAccelerationStructure::new_frame(bool will_build)
{
	current = will_build ? built ^ 1 : built;
}

HLSL::RaytracingAccelerationStructure HAL::RaytracingAccelerationStructure::get_handle() const
{
	return raytracing_handles[current];
}
