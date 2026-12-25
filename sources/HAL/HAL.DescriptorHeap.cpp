module HAL:DescriptorHeap;

import :Resource;
import :FrameManager;
import :Types;

import Core;

namespace HAL
{
	DescriptorHeapType get_heap_type(HandleType type)
	{
		switch (type)
		{
		case HandleType::CBV:
		case HandleType::SRV:
		case HandleType::UAV:
			return DescriptorHeapType::CBV_SRV_UAV;

		case HandleType::RTV:
			return DescriptorHeapType::RTV;

		case HandleType::DSV:
			return DescriptorHeapType::DSV;

		case HandleType::SMP:
			return DescriptorHeapType::SAMPLER;
		}

		return DescriptorHeapType();
	}
	ResourceInfo& Handle::get_resource_info() const
	{
		return storage->get_heap()->get_resource_info(get_offset());
	}
	Handle::operator bool() const
	{
		return is_valid();
	}
	DescriptorHeap::DescriptorHeap(Device & device, uint num, DescriptorHeapType type, HAL::DescriptorHeapFlags flags) :API::DescriptorHeap(device, HAL::DescriptorHeapDesc{ num, type , flags })
	{
		descriptor_size = device.get_descriptor_size(type);

		resources.resize(num);
	}

	DescriptorHeap::~DescriptorHeap() = default;

	template<HAL::Views::ViewTemplate T>
	void Handle::operator=(const T& v)
	{
		PROFILE(L"HLSL View");
		auto& heap = *storage->get_heap();
		heap[get_offset()].place(v, storage->is_deferred());
		get_resource_info() = ResourceInfo(v);
		written = true;
	}

	template<HAL::Views::ViewTemplate T>
	void Handle::operator=(T&& v)
	{
		PROFILE(L"HLSL View");
		auto& heap = *storage->get_heap();
		heap[get_offset()].place(v, storage->is_deferred());  // read before move
		get_resource_info() = ResourceInfo(std::move(v)); // move shared_ptr into variant
		written = true;
	}

	template void Handle::operator=(const Views::ShaderResource&);
	template void Handle::operator=(const Views::UnorderedAccess&);
	template void Handle::operator=(const Views::RenderTarget&);
	template void Handle::operator=(const Views::ConstantBuffer&);
	template void Handle::operator=(const Views::DepthStencil&);
	template void Handle::operator=(Views::ShaderResource&&);
	template void Handle::operator=(Views::UnorderedAccess&&);
	template void Handle::operator=(Views::RenderTarget&&);
	template void Handle::operator=(Views::ConstantBuffer&&);
	template void Handle::operator=(Views::DepthStencil&&);

	void Handle::place(const Handle& r) const
	{
		auto& my_heap = *storage->get_heap();
		auto& other_heap = *r.storage->get_heap();

		my_heap[get_offset()] = other_heap[r.get_offset()];
		get_resource_info() = r.get_resource_info();
	}

	void ResourceInfo::for_each_subres(std::function<void(const HAL::Resource::ptr&, uint)> f) const
	{
		std::visit(overloaded{
			[&](const HAL::Views::ShaderResource& v)
			{
				std::visit(overloaded{
					[&](const HAL::Views::ShaderResource::Buffer&) { f(v.resource, all_subresources); },
					[&](const HAL::Views::ShaderResource::Texture2D& t)
					{
						auto& desc = v.resource->get_desc().as_texture();
						if (t.mip_levels == desc.mip_levels && t.most_detailed_mip == 0 && desc.is_2d())
							f(v.resource, all_subresources);
						else
							for (auto mip = t.most_detailed_mip; mip < t.most_detailed_mip + t.mip_levels; mip++)
								f(v.resource, desc.calc_subresource(mip, 0, t.plane_slice));
					},
					[&](const HAL::Views::ShaderResource::Texture2DArray& t)
					{
						auto& desc = v.resource->get_desc().as_texture();
						if (t.mip_levels == desc.mip_levels && t.most_detailed_mip == 0 && t.first_array_slice == 0 && t.array_size == desc.array_size && desc.is_2d())
							f(v.resource, all_subresources);
						else
							for (auto mip = t.most_detailed_mip; mip < t.most_detailed_mip + t.mip_levels; mip++)
								for (auto arr = t.first_array_slice; arr < t.first_array_slice + t.array_size; arr++)
									f(v.resource, desc.calc_subresource(mip, arr, t.plane_slice));
					},
					[&](const HAL::Views::ShaderResource::Texture3D& t)
					{
						auto& desc = v.resource->get_desc().as_texture();
						if (t.mip_levels == desc.mip_levels && t.most_detailed_mip == 0)
							f(v.resource, all_subresources);
						else
							for (auto mip = t.most_detailed_mip; mip < t.most_detailed_mip + t.mip_levels; mip++)
								f(v.resource, desc.calc_subresource(mip, 0, 0));
					},
					[&](const HAL::Views::ShaderResource::Cube& t)
					{
						auto& desc = v.resource->get_desc().as_texture();
						if (t.mip_levels == desc.mip_levels && t.most_detailed_mip == 0)
							f(v.resource, all_subresources);
						else
							for (auto mip = t.most_detailed_mip; mip < t.most_detailed_mip + t.mip_levels; mip++)
								for (auto arr = 0; arr < 6; arr++)
									f(v.resource, desc.calc_subresource(mip, arr, 0));
					},
					[&](const HAL::Views::ShaderResource::Raytracing&) { f(v.resource, all_subresources); },
					[&](auto) { ASSERT(false); std::unreachable(); }
				}, v.view);
			},
			[&](const HAL::Views::UnorderedAccess& v)
			{
				std::visit(overloaded{
					[&](const HAL::Views::UnorderedAccess::Buffer& b)
					{
						f(v.resource, all_subresources);
						if (b.counter_resource) f(b.counter_resource, all_subresources);
					},
					[&](const HAL::Views::UnorderedAccess::Texture2D& t)
					{
						auto& desc = v.resource->get_desc().as_texture();
						if (desc.mip_levels == 1 && desc.is_2d())
							f(v.resource, all_subresources);
						else
							f(v.resource, desc.calc_subresource(t.mip_slice, 0, t.plane_slice));
					},
					[&](const HAL::Views::UnorderedAccess::Texture2DArray& t)
					{
						auto& desc = v.resource->get_desc().as_texture();
						if (desc.mip_levels == 1 && desc.is_2d() && desc.array_size == 1)
							f(v.resource, all_subresources);
						else
							for (auto arr = t.first_array_slice; arr < t.first_array_slice + t.array_size; arr++)
								f(v.resource, desc.calc_subresource(t.mip_slice, arr, t.plane_slice));
					},
					[&](const HAL::Views::UnorderedAccess::Texture3D& t)
					{
						auto& desc = v.resource->get_desc().as_texture();
						if (t.first_w_slice == 0 && t.w_size == desc.dimensions.z && desc.mip_levels == 1)
							f(v.resource, all_subresources);
						else
							f(v.resource, desc.calc_subresource(t.mip_slice, 0, 0));
					},
					[&](auto) { ASSERT(false); std::unreachable(); }
				}, v.view);
			},
			[&](const HAL::Views::RenderTarget& v)
			{
				std::visit(overloaded{
					[&](const HAL::Views::RenderTarget::Texture2D& t)
					{
						auto& desc = v.resource->get_desc().as_texture();
						if (desc.mip_levels == 1 && desc.is_2d() == 1)
							f(v.resource, all_subresources);
						else
							f(v.resource, desc.calc_subresource(t.mip_slice, 0, t.plane_slice));
					},
					[&](const HAL::Views::RenderTarget::Texture2DArray& t)
					{
						auto& desc = v.resource->get_desc().as_texture();
						for (auto arr = t.first_array_slice; arr < t.first_array_slice + t.array_size; arr++)
							f(v.resource, desc.calc_subresource(t.mip_slice, arr, t.plane_slice));
					},
					[&](auto) { ASSERT(false); std::unreachable(); }
				}, v.view);
			},
			[&](const HAL::Views::DepthStencil& v)
			{
				std::visit(overloaded{
					[&](const HAL::Views::DepthStencil::Texture2D& t)
					{
						auto& desc = v.resource->get_desc().as_texture();
						f(v.resource, desc.calc_subresource(t.mip_slice, 0, 0));
					},
					[&](const HAL::Views::DepthStencil::Texture2DArray& t)
					{
						auto& desc = v.resource->get_desc().as_texture();
						for (auto arr = t.first_array_slice; arr < t.first_array_slice + t.array_size; arr++)
							f(v.resource, desc.calc_subresource(t.mip_slice, arr, 0));
					},
					[&](auto) { ASSERT(false); std::unreachable(); }
				}, v.view);
			},
			[&](const HAL::Views::ConstantBuffer& v) { f(v.resource, all_subresources); },
			[&](auto) { ASSERT(false); std::unreachable(); }
		}, view);
	}

	Resource* ResourceInfo::get_resource() const
	{
		Resource* result = nullptr;
		std::visit(overloaded{
			[&](const HAL::Views::ShaderResource& v)   { result = v.resource.get(); },
			[&](const HAL::Views::UnorderedAccess& v)  { result = v.resource.get(); },
			[&](const HAL::Views::RenderTarget& v)     { result = v.resource.get(); },
			[&](const HAL::Views::DepthStencil& v)     { result = v.resource.get(); },
			[&](const HAL::Views::ConstantBuffer& v)   { result = v.resource.get(); },
			[&](auto) { ASSERT(false); std::unreachable(); }
		}, view);
		return result;
	}

	bool ResourceInfo::is_valid() const
	{
		return view.index() != 0;
	}

	ResourceInfo& DescriptorHeap::get_resource_info(uint offset)
	{
		return resources[offset];
	}

	DescriptorHeapStorage::DescriptorHeapStorage(const DescriptorHeapAllocation& handle, bool deferred_gpu_write) : handle(handle), deferred_gpu_write(deferred_gpu_write) {}

	DescriptorHeapStorage::~DescriptorHeapStorage()
	{
		if (handle.can_free())
		{
			auto& heap = *get_heap();
			for (uint i = 0; i < get_count(); i++)
			{
				heap.get_resource_info(get_offset() + i) = HAL::Views::Null();
			}
			handle.free();
		}
	}

	HAL::DescriptorHeap::ptr DescriptorHeapStorage::get_heap() const { return handle.get_heap(); }
	bool DescriptorHeapStorage::is_valid() const { return !!handle; }
	uint DescriptorHeapStorage::get_offset() const { return static_cast<uint>(handle.get_offset()); }
	uint DescriptorHeapStorage::get_count() const { return static_cast<uint>(handle.get_size()); }
	bool DescriptorHeapStorage::can_free() const { return handle.can_free(); }
	std::shared_ptr<DescriptorHeapStorage> DescriptorHeapStorage::get_tracked() { return get_ptr<DescriptorHeapStorage>(); }

	Handle::Handle(std::shared_ptr<DescriptorHeapStorage> storage, uint offset) : storage(storage), offset(offset) {}

	bool Handle::is_valid() const
	{
		return storage && (offset != std::numeric_limits<uint>::max()) && storage->get_heap() != nullptr;
	}

	bool Handle::operator!=(const Handle& r)
	{
		if (offset != r.offset) return true;
		return false;
	}

	uint Handle::get_count() const
	{
		if (!storage) return 0;
		ASSERT(offset == 0);
		return storage->get_count();
	}

	void Handle::operator=(const Handle& r)
	{
		// Plain, unchecked copy -- this is used for generic whole-object
		// handle copies (e.g. StructuredBufferView's move-assignment
		// memberwise-copying every sub-handle, most structurally
		// inapplicable to the underlying resource and never read by
		// anything). The "is this handle actually safe to bind for shader
		// use" check lives at the narrower, correct point: the
		// HasTexture2D-etc.-constrained operator= overloads in HAL.HLSL.ixx
		// that pull ONE named view field out of a source struct to bind
		// into a Table field -- see is_written()'s comment.
		storage = r.storage;
		offset = r.offset;
		written = r.written;
	}

	Handle Handle::operator[](uint i) const
	{
		ASSERT(offset == 0);
		ASSERT(i < storage->get_count());
		return Handle(storage, i);
	}

	uint Handle::get_offset() const
	{
		return storage->get_offset() + offset;
	}

	std::shared_ptr<DescriptorHeapStorage> Handle::get_storage() const { return storage; }

	CPUDescriptorAddress Handle::get_cpu() const
	{
		auto& heap = *storage->get_heap();
		return { heap[get_offset()].get_cpu().ptr };
	}

	GPUDescriptorAddress Handle::get_gpu() const
	{
		auto& heap = *storage->get_heap();
		return { heap[get_offset()].get_gpu().ptr };
	}

	DescriptorHeapFactory::PtrType DescriptorHeapFactory::make_heap(DescriptorHeapIndex index, size_t size)
	{
		if (check(index.flags & DescriptorHeapFlags::ShaderVisible))
		{
			if (index.type == DescriptorHeapType::CBV_SRV_UAV)
				return gpu_cbv_srv_uav;
			else
				return gpu_sampler;
		}
		ASSERT(index.type != DescriptorHeapType::CBV_SRV_UAV);
		return std::make_shared<HAL::DescriptorHeap>(device, static_cast<uint>(size), index.type, index.flags);
	}

	DescriptorHeapFactory::DescriptorHeapFactory(Device& device) : device(device)
	{
		gpu_sampler = std::make_shared<HAL::DescriptorHeap>(device, 2048, DescriptorHeapType::SAMPLER, DescriptorHeapFlags::ShaderVisible);
		gpu_cbv_srv_uav = std::make_shared<HAL::DescriptorHeap>(device, 65536 * 8, DescriptorHeapType::CBV_SRV_UAV, DescriptorHeapFlags::ShaderVisible);
	}

	DescriptorHeapFactory::PtrType DescriptorHeapFactory::get_sampler_heap() { return gpu_sampler; }
	DescriptorHeapFactory::PtrType DescriptorHeapFactory::get_cbv_srv_uav_heap() { return gpu_cbv_srv_uav; }

	// ---- null descriptors ---------------------------------------------------

	namespace
	{
		Device*    null_descriptor_device = nullptr;
		std::mutex null_descriptor_mutex;

		// Keyed by which alternative of the view variant it is plus the format:
		// those two are exactly what CreateShaderResourceView needs when there is
		// no resource to read the rest from.
		std::map<std::pair<size_t, Format>, Handle> null_descriptors;
		std::map<std::pair<size_t, Format>, Handle> null_uav_descriptors;

		template<class View>
		const Handle& get_null(std::map<std::pair<size_t, Format>, Handle>& cache, const View& proto)
		{
			// Called from table compilation, which runs across FrameGraph workers.
			std::lock_guard<std::mutex> lock(null_descriptor_mutex);

			// init_null_descriptors() was never called -- a null descriptor cannot be
			// created without a device, and silently returning an invalid handle would
			// put the slot back at descriptor index 0, the exact bug this prevents.
			ASSERT(null_descriptor_device);

			const auto key = std::make_pair(proto.view.index(), proto.format);

			auto it = cache.find(key);
			if (it != cache.end()) return it->second;

			Handle h = null_descriptor_device->get_static_gpu_data().alloc_descriptor(
				1, DescriptorHeapIndex{ DescriptorHeapType::CBV_SRV_UAV, DescriptorHeapFlags::ShaderVisible });

			h = proto;   // Resource == nullptr -> a null view (Create*View(nullptr, ...))

			return cache.emplace(key, h).first->second;
		}
	}

	void init_null_descriptors(Device& device)
	{
		std::lock_guard<std::mutex> lock(null_descriptor_mutex);
		null_descriptor_device = &device;
		null_descriptors.clear();
		null_uav_descriptors.clear();
	}

	const Handle& get_null_descriptor(const Views::ShaderResource& proto)
	{
		return get_null(null_descriptors, proto);
	}

	const Handle& get_null_descriptor(const Views::UnorderedAccess& proto)
	{
		return get_null(null_uav_descriptors, proto);
	}
}
