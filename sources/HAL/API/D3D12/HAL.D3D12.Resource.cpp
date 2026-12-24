module HAL:Resource;

import :FrameManager;
import d3d12;
import dxgi;
import wrl;
import Core;


HAL::ResourceDesc extract(D3D::Resource resource)
{
    auto native_desc = resource->GetDesc();

    if (native_desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
    {
        return HAL::ResourceDesc::buffer(native_desc.Width, from_native(native_desc.Flags));
    }
    else
    {
        if (native_desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE1D)
        {
            return HAL::ResourceDesc::tex1d(from_native(native_desc.Format), { uint(native_desc.Width) }, native_desc.DepthOrArraySize, native_desc.MipLevels, from_native(native_desc.Flags));
        }

        if (native_desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D)
        {
            return HAL::ResourceDesc::tex2d(from_native(native_desc.Format), { uint(native_desc.Width), native_desc.Height }, native_desc.DepthOrArraySize, native_desc.MipLevels, from_native(native_desc.Flags));
        }

        if (native_desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D)
        {
            return HAL::ResourceDesc::tex3d(from_native(native_desc.Format), { uint(native_desc.Width), native_desc.Height, native_desc.DepthOrArraySize }, native_desc.MipLevels, from_native(native_desc.Flags));
        }
    }

    ASSERT(false);

    return HAL::ResourceDesc::buffer(0);
}

namespace HAL
{

    namespace API
    {
        GPUAddressPtr Resource::get_address() { return address; }

        void* Resource::get_cpu_mapping()
        {
            void* ptr = nullptr;
            if (native_resource)
                native_resource->Map(0, nullptr, &ptr);
            return ptr;
        }

        void Resource::init(Device& device, const ResourceDesc& _desc, const PlacementAddress& address, TextureLayout initial_layout, vec4 clear_value)
        {
            auto self = static_cast<HAL::Resource*>(this);
            auto& desc = self->desc;
            auto& heap_type = self->heap_type;

            if (address.heap)
                heap_type = address.heap->get_type();
            else
                heap_type = HAL::HeapType::RESERVED;
            desc = _desc;

            auto resource_desc = to_native(desc);

            ResourceAllocationInfo info = device.get_alloc_info(_desc);

            resource_desc.Alignment = info.alignment;

            D3D12_CLEAR_VALUE value;

            D3D12_CLEAR_VALUE* pass_value = nullptr;

            std::vector<DXGI_FORMAT> castable_formats;

            if (desc.is_texture())
            {

                auto texture_desc = desc.as_texture();
                //            castable_formats.emplace_back(to_native(texture_desc.format));
                //    castable_formats.emplace_back(to_native(texture_desc.format.to_srv()));
                //    castable_formats.emplace_back(to_native(texture_desc.format.to_dsv()));

                ASSERT((texture_desc.is_1d() && resource_desc.Dimension == D3D12_RESOURCE_DIMENSION::D3D12_RESOURCE_DIMENSION_TEXTURE1D)
                    || (texture_desc.is_2d() && resource_desc.Dimension == D3D12_RESOURCE_DIMENSION::D3D12_RESOURCE_DIMENSION_TEXTURE2D)
                    || (texture_desc.is_3d() && resource_desc.Dimension == D3D12_RESOURCE_DIMENSION::D3D12_RESOURCE_DIMENSION_TEXTURE3D)
                );

                if (check(desc.flags & HAL::ResFlags::RenderTarget))
                {
                    // Honour the requested optimized clear value (was hardcoded to
                    // black, so any ClearRenderTargetView with another colour got
                    // D3D12 #820 MISMATCHINGCLEARVALUE and took the slow path).
                    // Defaults to (0,0,0,0), so existing callers are unaffected.
                    value.Format = to_native(texture_desc.format.to_srv());
                    value.Color[0] = clear_value.x;
                    value.Color[1] = clear_value.y;
                    value.Color[2] = clear_value.z;
                    value.Color[3] = clear_value.w;
                    pass_value = &value;
                }

                if (check(desc.flags & HAL::ResFlags::DepthStencil))
                {
                    // x = depth, y = stencil. The (0,0,0,0) default keeps the
                    // old hardcoded 0/0 -- reversed-Z, so 0 is the far plane.
                    value.Format = to_native(texture_desc.format.to_dsv());
                    value.DepthStencil.Depth = clear_value.x;
                    value.DepthStencil.Stencil = (uint8)clear_value.y;
                    pass_value = &value;
                }

                if (!texture_desc.format.is_shader_visible())
                {
                    self->desc.flags &= (~HAL::ResFlags::ShaderResource);
                }

                if (heap_type == HeapType::UPLOAD)
                {
                    initial_layout = TextureLayout::SHADER_RESOURCE | TextureLayout::COPY_SOURCE;
                }
                else if (heap_type == HeapType::READBACK)
                {
                    initial_layout = TextureLayout::COPY_DEST;
                }
                else     if (initial_layout == TextureLayout::UNDEFINED)
                {
                    if (check(desc.flags & HAL::ResFlags::ShaderResource))
                        initial_layout = TextureLayout::SHADER_RESOURCE;
                    else if (check(desc.flags & HAL::ResFlags::UnorderedAccess))
                        initial_layout = TextureLayout::UNORDERED_ACCESS;
                    else if (check(desc.flags & HAL::ResFlags::DepthStencil))
                        initial_layout = TextureLayout::DEPTH_STENCIL_WRITE | TextureLayout::DEPTH_STENCIL_READ;
                    else if (check(desc.flags & HAL::ResFlags::RenderTarget))
                        initial_layout = TextureLayout::RENDER_TARGET;
                    else
                        initial_layout = TextureLayout::COPY_DEST; // probably update from CPU or copy
                }

            // (Used to force SHADER_RESOURCE / COPY_SOURCE for
            // DisableStateTracking resources. That flag is gone, and its
            // replacement -- frame_graph_managed -- is set after creation, so it
            // cannot be consulted here. Nothing assumes the creation layout
            // anyway: a resource's first-ever barrier enters from UNDEFINED.)

            }
            else
            {
                initial_layout = TextureLayout::UNDEFINED;
            }

            D3D12_BARRIER_LAYOUT layout = to_native(initial_layout);

            if (address.heap)
            {
                TEST(device, device.native_device->CreatePlacedResource2(
                    address.heap->native_heap.Get(),
                    address.offset,
                    &resource_desc,
                    layout,
                    pass_value,
                    uint(castable_formats.size()), castable_formats.data(),
                    IID_PPV_ARGS(&native_resource)));
            }
            else
            {
                auto resource_desc1 = to_native_1(desc);

                if (resource_desc.Dimension != D3D12_RESOURCE_DIMENSION::D3D12_RESOURCE_DIMENSION_BUFFER)
                {
                    resource_desc1.Layout = D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE;
                    //resource_desc.Alignment = 4 * 1024;
                }

                TEST(device, device.native_device->CreateReservedResource2(
                    &resource_desc1,
                    layout,
                    pass_value,
                    nullptr,
                    uint(castable_formats.size()), castable_formats.data(),
                    IID_PPV_ARGS(&native_resource)));
            }
            auto prev_flags = self->desc.flags;
            init(NativeImportHandle{ native_resource }, initial_layout, device);
            self->desc.flags |= prev_flags;
        }

        void Resource::init(const NativeImportHandle& handle, TextureLayout layout, Device& device)
        {
            native_resource = handle.resource;

            auto self = static_cast<HAL::Resource*>(this);
            self->device = static_cast<HAL::Device*>(&device);

            self->desc = extract(native_resource);

            if (layout == TextureLayout::PRESENT)
                self->desc.flags |= ResFlags::Swapchain;

            if (self->desc.is_buffer())
                this->address = GPUAddressPtr(native_resource->GetGPUVirtualAddress());
            else
                this->address = 0;


            if (self->heap_type == HeapType::RESERVED)
                self->tiled_manager.init_tilings();

        }
    }

    void Resource::_init(Device& device, const ResourceDesc& desc, HeapType heap_type, TextureLayout initial_layout, vec4 clear_value)
    {
        auto t = CounterManager::get().start_count<Resource>();
        this->device = &device;
        baked_clear_value = clear_value;

        alloc_info = device.get_alloc_info(desc);

        PlacementAddress address = {};
        if (heap_type != HAL::HeapType::RESERVED)
        {
            HeapIndex index = { HAL::MemoryType::Committed , heap_type };

            alloc_handle = device.get_static_gpu_data().alloc_memory(alloc_info.size, alloc_info.alignment, index);
            address = { alloc_handle.get_heap().get(),alloc_handle.get_offset() };
        }

        // Forward the optimized clear value — it was being dropped here, so the
        // parameter plumbed through TextureResource/Resource never reached
        // resource creation.
        init(device, desc, address, initial_layout, clear_value);
    }
    Resource::Resource(Device& device, const ResourceDesc& desc, HeapType heap_type, TextureLayout initial_layout, vec4 clear_value) : tiled_manager(this)
    {
        _init(device, desc, heap_type, initial_layout, clear_value);

    }

    Resource::Resource(Device& device, const ResourceDesc& desc, ResourceHandle handle, bool own) :tiled_manager(this)
    {
        auto t = CounterManager::get().start_count<Resource>();
        this->device = &device;

        PlacementAddress address = { handle.get_heap().get(),handle.get_offset() };

        init(device, desc, address, TextureLayout::UNDEFINED);

        if (own)
        {
            alloc_handle = handle;
        }
    }

    Resource::Resource(Device& device, const ResourceDesc& desc, PlacementAddress address, vec4 clear_value) : tiled_manager(this)
    {
        auto t = CounterManager::get().start_count<Resource>();
        this->device = &device;
        baked_clear_value = clear_value;

        init(device, desc, address, TextureLayout::UNDEFINED, clear_value);
    }

    Resource::Resource(Device& device, const API::NativeImportHandle& handle, TextureLayout initial_layout) : tiled_manager(this)
    {
        native_resource = handle.resource;
        this->device = &device;

        D3D12_HEAP_PROPERTIES heap_properties;
        D3D12_HEAP_FLAGS  heap_flags;
        get_dx()->GetHeapProperties(&heap_properties, &heap_flags);

        heap_type = from_native(heap_properties.Type);

        init(handle, initial_layout, device);

    }

    void Resource::set_name(std::string name)
    {
        if (!this->name.empty() && name.empty()) return;
        ASSERT(name.size() > 0);
        this->name = name;
        get_dx()->SetName(convert(name).c_str());

    }

    Resource::~Resource()
    {
        alloc_handle.free();
    }

}