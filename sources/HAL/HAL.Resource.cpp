module HAL:Resource;

import :HeapAllocators;
import :API.Device;
import :API.Resource;
import :Utils;

import :TiledMemoryManager;
import :ResourceStates;
import :FrameManager;
import :CommandList;
import :Queue;


import :Resource.Buffer;
import :Resource.Texture;

import Core;

SERIALIZE_IMPL(HAL::Resource)
{
	ASSERT(serialize_from_derived);
	ar& NVP(desc);
}

namespace HAL
{
	// NOTE: create_resource(Device&, ResourceDesc&, ResourceHandle) is intentionally
	// NOT defined here.  It is an inline in HAL.Resource.ixx to avoid the MSVC
	// $$_A/$$_B module-type-tag mismatch for template arguments (PagedAllocation<HAL::Heap>).
	// The inline forwards to _create_resource_placed_impl below.


	Resource::ptr create_resource(Device& device, const HAL::ResourceDesc& desc, HeapType heap_type, vec4 clear_value)
	{
		PROFILE(L"create_resource heap_type");
		if (desc.is_buffer())
			return std::make_shared<HAL::Buffer>(device, desc, heap_type);
		return std::make_shared<TextureResource>(device, desc, heap_type, TextureLayout::UNDEFINED, clear_value);
	}
	std::mutex t;

	void Resource::write(GPUBinaryData<true>& data, bool wait)
	{
		std::lock_guard<std::mutex> g(t);

		StorageRequest request;

		request.resource = get_ptr();
		request.file = data.operation.path;
		request.file_offset = data.operation.file_offset;
		request.size = data.get_size();
		request.uncompressed_size = data.uncompressed_size;
		request.compressed = request.uncompressed_size!= data.get_size();

		std::visit(overloaded{
			[&](const GPUBinaryData<true>::Buffer& buffer) {
				request.operation = StorageRequest::Buffer{buffer.offset};
			},
			[&](const GPUBinaryData<true>::Texture& texture) {
				request.operation = StorageRequest::Texture{texture.subresource,texture.count};
			},
			[&](auto other) {
				ASSERT(false);
				std::unreachable();
			}
			}, data.desc);

		note_write();
		const FenceWaiter queued = get_device().get_ds_queue().execute(request);
		if (!wait)
		{
			load_waiter.combine(queued);
			return;
		}

		load_waiter = queued;
		get_device().get_ds_queue().flush();
		load_waiter.wait();
	}

	void Resource::finish_writes()
	{
		PROFILE(L"resource_finish_writes");
		get_device().get_ds_queue().flush();
		load_waiter.wait();
	}

	Resource::Resource() : tiled_manager(this) {}

	bool Resource::is_ready() const
	{
		return load_waiter.is_completed();
	}

	ResourceType Resource::get_type() const
	{
		if (desc.is_buffer())
			return ResourceType::Buffer;

		return ResourceType::Texture;
	}

	const ResourceDesc& Resource::get_desc() const
	{
		return desc;
	}

	uint32_t Resource::get_native_state() const
	{
		// No per-list tracking is consulted here: this is asked at API
		// boundaries that want the resource's steady state (e.g. Streamline's
		// sl::Resource tag), and every list hands a resource back at rest.
		TextureLayout layout = resting_layout(this);
		return to_native_resource_state(layout);
	}

	TiledResourceManager& Resource::get_tiled_manager()
	{
		return tiled_manager;
	}

	std::shared_ptr<Resource> Resource::get_tracked()
	{
		return get_ptr<Resource>();
	}

	HeapType Resource::get_heap_type() const
	{
		return heap_type;
	}

	// ---- Forwarding helper for the ResourceHandle overload --------------------
	// void* + size_t parameters carry no cross-partition template-argument type
	// tags, so the symbol is identical from inside the module ($$_B context) and
	// from external callers ($$_A context).
	// Resource in the return type is from THIS partition — always [HAL], no mismatch.
	Resource::ptr _create_resource_placed_impl(Device& device,
	                                            const ResourceDesc& desc,
	                                            void* heap_raw, size_t offset,
	                                            vec4 clear_value)
	{
		auto* heap = static_cast<Heap*>(heap_raw);
		PlacementAddress placement{ heap, offset };
		if (desc.is_buffer())
			return std::make_shared<Buffer>(device, desc, placement);
		return std::make_shared<TextureResource>(device, desc, placement, clear_value);
	}

} // namespace HAL


