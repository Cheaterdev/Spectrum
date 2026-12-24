module HAL:FrameManager;

import Core;
import :Types;
import :Queue;

namespace HAL {

	// GPUEntityStorageInterface

	UploadInfo GPUEntityStorageInterface::place_data(uint64 upload_buffer_size, unsigned int alignment)
	{
		return aquire_data(upload_buffer_size, HeapType::UPLOAD, alignment);
	}

	UploadInfo GPUEntityStorageInterface::read_data(uint64 upload_buffer_size, unsigned int alignment, unsigned int offset)
	{
		return aquire_data(upload_buffer_size, HeapType::READBACK, alignment, offset);
	}

	void GPUEntityStorageInterface::write(UploadInfo& info, size_t offset, void* data, size_t size)
	{
		if (size > 0) std::memcpy(info.get_cpu_data() + offset, data, size);
	}

	UploadInfo GPUEntityStorageInterface::aquire_data(uint64 upload_buffer_size, HeapType heap_type, unsigned int alignment, unsigned int offset)
	{
		const auto aligned_size = static_cast<uint>(math::round_up(upload_buffer_size, alignment));

		HeapIndex index = { HAL::MemoryType::Committed , heap_type, offset };
		auto handle = alloc_memory(aligned_size, alignment, index);

		return  { handle.get_heap()->as_buffer()->get_resource_address().offset(handle.get_offset()), uint(upload_buffer_size) };
	}

	TileHeapPosition GPUEntityStorageInterface::create_tile(HeapType type, uint count)
	{
		static const size_t tile_size = 64 * 1024;
		HeapIndex index = { HAL::MemoryType::Committed , type };

		auto handle = alloc_memory(count * tile_size, tile_size, index);

		TileHeapPosition result;

		result.offset = static_cast<uint>(handle.get_offset() / (64 * 1024));
		result.heap = handle.get_heap();

		result.handle = handle;
		result.count = count;
		return result;
	}


	// GPUEntityStorageProxy

	void GPUEntityStorageProxy::set_proxy(std::shared_ptr<GPUEntityStorageInterface> proxy)
	{
		this->proxy = proxy;
	}

	ResourceHandle GPUEntityStorageProxy::alloc_memory(size_t size, size_t alignment, HeapIndex options)
	{
		ASSERT(proxy);
		return proxy->alloc_memory(size, alignment, options);
	}

	QueryHandle GPUEntityStorageProxy::alloc_query(uint size, QueryType options)
	{
		ASSERT(proxy);
		return proxy->alloc_query(size, options);
	}

	Handle GPUEntityStorageProxy::alloc_base_descriptor(uint size, DescriptorHeapIndex options)
	{
		ASSERT(proxy);
		return proxy->alloc_base_descriptor(size, options);
	}

	void GPUEntityStorageProxy::resolve_timers(std::function<void(const QueryType&, uint64, uint64, QueryHeap::ptr) > f)
	{
		ASSERT(proxy);
		proxy->resolve_timers(f);
	}


	// GPUEntityStorage

	template<class MemoryAllocationPolicy, class AllocationPolicy>
	GPUEntityStorage<MemoryAllocationPolicy, AllocationPolicy>::GPUEntityStorage(Device& device) :
		GPUMemoryAllocator<MemoryAllocationPolicy>(device),
		DescriptorHeapPageManager<AllocationPolicy>(device),
		QueryHeapPageManager<AllocationPolicy>(device),
		storage_buffer_alignment(std::max<size_t>(1, device.get_properties().min_storage_buffer_offset_alignment))
	{
	}

	template<class MemoryAllocationPolicy, class AllocationPolicy>
	ResourceHandle GPUEntityStorage<MemoryAllocationPolicy, AllocationPolicy>::alloc_memory(size_t size, size_t alignment, HeapIndex options)
	{
		// Callers align placements to their element stride so a structured view
		// can start there; Vulkan additionally requires storage-buffer descriptor
		// offsets to be multiples of minStorageBufferOffsetAlignment (1 on D3D12).
		alignment = std::lcm(alignment, storage_buffer_alignment);
		return GPUMemoryAllocator<MemoryAllocationPolicy>::alloc(size, alignment, options);
	}

	template<class MemoryAllocationPolicy, class AllocationPolicy>
	QueryHandle GPUEntityStorage<MemoryAllocationPolicy, AllocationPolicy>::alloc_query(uint size, QueryType options)
	{
		return QueryHeapPageManager<AllocationPolicy>::alloc(size, 1, options);
	}

	template<class MemoryAllocationPolicy, class AllocationPolicy>
	Handle GPUEntityStorage<MemoryAllocationPolicy, AllocationPolicy>::alloc_base_descriptor(uint size, DescriptorHeapIndex options)
	{
		auto h = DescriptorHeapPageManager<AllocationPolicy>::alloc(size, 1, options);

		// linear_allocator-backed (per-frame) storages defer their GPU-visible heap
		// write to a single batched CopyDescriptors done at collect_descriptor_ranges().
		constexpr bool deferred_gpu_write = std::is_same_v<typename AllocationPolicy::AllocatorType, linear_allocator>;

		if constexpr (deferred_gpu_write)
			if (check(options.flags & DescriptorHeapFlags::ShaderVisible))
				has_deferred_descriptors = true;

		return Handle{ std::make_shared<DescriptorHeapStorage>(h, deferred_gpu_write), 0 };
	}

	template<class MemoryAllocationPolicy, class AllocationPolicy>
	void GPUEntityStorage<MemoryAllocationPolicy, AllocationPolicy>::collect_descriptor_ranges(DescriptorRangeList& ranges, size_t reserve_hint)
	{
		if (!has_deferred_descriptors) return;

		DescriptorHeapPageManager<AllocationPolicy>::for_each(
			[&](const DescriptorHeapIndex& options, uint64 from, uint64 to, HAL::DescriptorHeap::ptr heap)
			{
				if (!check(options.flags & DescriptorHeapFlags::ShaderVisible)) return;
				if (to <= from) return;

				HAL::DescriptorHeap* h = heap.get();
				auto it = std::find_if(ranges.begin(), ranges.end(), [h](auto& entry) { return entry.first == h; });
				if (it == ranges.end())
				{
					ranges.emplace_back(h, std::vector<std::pair<uint64, uint64>>{});
					it = ranges.end() - 1;
					if (reserve_hint) it->second.reserve(reserve_hint);
				}
				it->second.push_back({ from, to });
			});
	}

	template<class MemoryAllocationPolicy, class AllocationPolicy>
	void GPUEntityStorage<MemoryAllocationPolicy, AllocationPolicy>::resolve_timers(std::function<void(const QueryType&, uint64, uint64, QueryHeap::ptr) > f)
	{
		QueryHeapPageManager<AllocationPolicy>::for_each(f);
	}

	template<class MemoryAllocationPolicy, class AllocationPolicy>
	void GPUEntityStorage<MemoryAllocationPolicy, AllocationPolicy>::reset() requires (resetable)
	{
		DescriptorHeapPageManager<AllocationPolicy>::for_each([](const DescriptorHeapIndex& type, uint64 from, uint64 to, HAL::DescriptorHeap::ptr heap)
			{
				for (uint i = static_cast<uint>(from); i < static_cast<uint>(to); i++)
				{
					heap->get_resource_info(i) = HAL::Views::Null();
				}
			});

		GPUMemoryAllocator<MemoryAllocationPolicy>::reset();
		QueryHeapPageManager<AllocationPolicy>::reset();
		DescriptorHeapPageManager<AllocationPolicy>::reset();
	}

	template<class MemoryAllocationPolicy, class AllocationPolicy>
	GPUEntityStorage<MemoryAllocationPolicy, AllocationPolicy>::~GPUEntityStorage()
	{
		if constexpr (resetable) reset();
	}

	template struct GPUEntityStorage<GlobalAllocationPolicy>;
	template struct GPUEntityStorage<LocalAllocationPolicy>;


	// StaticCompiledGPUData

	StaticCompiledGPUData::StaticCompiledGPUData(Device& device)
		: device(device), GPUEntityStorage<GlobalAllocationPolicy>(device)
	{
	}

	StaticCompiledGPUData::~StaticCompiledGPUData() = default;


	// FrameResources

	FrameResources::FrameResources(Device& device) : GPUEntityStorage<LocalAllocationPolicy>(device), device(device)
	{
		gpu_resources.create_func = [this]() {
			return std::make_shared<GPUEntityStorage<LocalAllocationPolicy>>(this->device);
		};

		for (auto type : magic_enum::enum_values<CommandListType>())
		{
			command_allocators[type].create_func = [this, type]() {
				return this->device.get_ca(type);
			};
		}
	}

	FrameResources::~FrameResources()
	{
		reset();

		for (auto& e : gpu_resources.table)
		{
			e->reset();
		}
		for (auto type : magic_enum::enum_values<CommandListType>())
			for (auto& e : command_allocators[type].table)
			{
				device.free_ca(e);
			}
	}

	std::uint64_t FrameResources::get_frame()
	{
		return frame_number;
	}

	void FrameResources::free_storage(std::shared_ptr<GPUEntityStorageInterface> e)
	{
		gpu_resources.put(std::static_pointer_cast<GPUEntityStorage<LocalAllocationPolicy>>(e));
	}

	std::shared_ptr<GPUEntityStorageInterface> FrameResources::get_storage()
	{
		return gpu_resources.get();
	}

	void FrameResources::commit_descriptors_to_gpu()
	{
		PROFILE(L"commit_descriptors_to_gpu");

		DescriptorRangeList ranges;
		ranges.reserve(2); // in practice: CBV_SRV_UAV singleton, occasionally + Sampler singleton
		size_t reserve_hint = gpu_resources.table.size() + 1;

		GPUEntityStorage<LocalAllocationPolicy>::collect_descriptor_ranges(ranges, reserve_hint);

		for (auto& e : gpu_resources.table)
			e->collect_descriptor_ranges(ranges, reserve_hint);

		for (auto& [heap, list] : ranges)
			heap->copy_ranges_to_gpu(list);
	}

	void FrameResources::free_ca(std::shared_ptr<CommandAllocator> e)
	{
		command_allocators[e->get_type()].put(e);
	}

	std::shared_ptr<CommandAllocator> FrameResources::get_ca(CommandListType type)
	{
		return command_allocators[type].get();
	}

	std::shared_ptr<CommandList> FrameResources::start_list(LiteralWStr name, CommandListType type, bool exclusive)
	{
		auto list = (device.get_queue(type)->get_free_list());
		list->frame_resources = get_ptr();
		list->owns_frame_resources = exclusive;
		list->begin(name);

		return list;
	}


	// FrameResourceManager

	FrameResourceManager::FrameResourceManager(Device& device) : device(device)
	{
	}

	FrameResources::ptr FrameResourceManager::begin_frame()
	{
		auto result = std::make_shared<FrameResources>(device);

		result->frame_number = frame_number++;

		return result;
	}

}
