module HAL:DescriptorHeap;

import :Debug;
import :Resource;
import :Resource.Buffer;
import d3d12;
import Core;

namespace HAL
{

    Descriptor::Descriptor(DescriptorHeap& heap, uint offset) : heap(heap), offset(offset)
    {
        auto size = heap.handle_size;
        cpu_handle = { heap.cpu_start.ptr + size * offset };
        if (heap.gpu_heap)
            gpu_handle = { heap.gpu_start.ptr + size * offset };
    }

    void Descriptor::place(const Views::ShaderResource& view, bool skip_gpu_write)
    {
         PROFILE(L"place");

    	if constexpr (Debug::debug_views)
        {
            Log::get() << Log::level_debug << "Creating " << view << Log::endl;
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC desc;

        desc.Format = ::to_native(view.format);
        desc.Shader4ComponentMapping = D3D12::DEFAULT_SHADER_4_COMPONENT_MAPPING;// view.shader4_component_mapping;
        auto native_resource = (view.resource) ? (view.resource)->native_resource.Get() : nullptr;

        // A view with no resource is a NULL DESCRIPTOR: legal in D3D12, reads as
        // zero, and what [Auto = Texture_Null] binds into a table member nothing
        // assigned. There is no resource to derive a mip count from or to
        // bounds-check against, so the branches below guard their view.resource
        // dereferences on this. The null path must pass explicit non-zero
        // mip_levels -- "0 means all of them" cannot be resolved without a
        // resource to ask.
        const bool has_resource = !!view.resource;

        std::visit(overloaded{
            [&](const Views::ShaderResource::Buffer& buffer) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
                desc.Buffer.FirstElement = buffer.first_element;
                desc.Buffer.NumElements = buffer.num_elements;
                desc.Buffer.StructureByteStride = buffer.structure_byte_stride;
                desc.Buffer.Flags = buffer.raw ? D3D12_BUFFER_SRV_FLAG_RAW : D3D12_BUFFER_SRV_FLAG_NONE;

                ASSERT(buffer.structure_byte_stride == 0 || view.format == Format::UNKNOWN);
            },
            [&](const Views::ShaderResource::Texture1D& texture_1d) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE1D;
                desc.Texture1D.MostDetailedMip = texture_1d.most_detailed_mip;
                desc.Texture1D.MipLevels = texture_1d.mip_levels;
                desc.Texture1D.ResourceMinLODClamp = texture_1d.resource_min_lod_clamp;

                if (has_resource && desc.Texture1D.MipLevels == 0) desc.Texture1D.MipLevels = (view.resource)->get_desc().as_texture().mip_levels - desc.Texture1D.MostDetailedMip;
            },
            [&](const Views::ShaderResource::Texture1DArray& texture_1d_array) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE1DARRAY;
                desc.Texture1DArray.MostDetailedMip = texture_1d_array.most_detailed_mip;
                desc.Texture1DArray.MipLevels = texture_1d_array.mip_levels;
                desc.Texture1DArray.ResourceMinLODClamp = texture_1d_array.resource_min_lod_clamp;
                desc.Texture1DArray.FirstArraySlice = texture_1d_array.first_array_slice;
                desc.Texture1DArray.ArraySize = texture_1d_array.array_size;

                if (has_resource && desc.Texture1DArray.MipLevels == 0) desc.Texture1DArray.MipLevels = (view.resource)->get_desc().as_texture().mip_levels - texture_1d_array.most_detailed_mip;
            },
            [&](const Views::ShaderResource::Texture2D& texture_2d) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                desc.Texture2D.MostDetailedMip = texture_2d.most_detailed_mip;
                desc.Texture2D.MipLevels = texture_2d.mip_levels;
                desc.Texture2D.ResourceMinLODClamp = texture_2d.resource_min_lod_clamp;
                desc.Texture2D.PlaneSlice = texture_2d.plane_slice;

                if (has_resource && desc.Texture2D.MipLevels == 0) desc.Texture2D.MipLevels = (view.resource)->get_desc().as_texture().mip_levels - desc.Texture2D.MostDetailedMip;

                ASSERT(desc.Texture2D.PlaneSlice == 0);
                ASSERT(desc.Texture2D.MipLevels > 0);
                ASSERT(!has_resource || desc.Texture2D.MostDetailedMip + desc.Texture2D.MipLevels <= (view.resource)->get_desc().as_texture().mip_levels);
            },
            [&](const Views::ShaderResource::Texture2DArray& texture_2d_array) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
                desc.Texture2DArray.MostDetailedMip = texture_2d_array.most_detailed_mip;
                desc.Texture2DArray.MipLevels = texture_2d_array.mip_levels;
                desc.Texture2DArray.ResourceMinLODClamp = texture_2d_array.resource_min_lod_clamp;
                desc.Texture2DArray.PlaneSlice = texture_2d_array.plane_slice;
                desc.Texture2DArray.FirstArraySlice = texture_2d_array.first_array_slice;
                desc.Texture2DArray.ArraySize = texture_2d_array.array_size;

                if (has_resource && desc.Texture2DArray.MipLevels == 0) desc.Texture2DArray.MipLevels = (view.resource)->get_desc().as_texture().mip_levels - desc.Texture2DArray.MostDetailedMip;

                ASSERT(desc.Texture2DArray.PlaneSlice == 0);
                ASSERT(desc.Texture2DArray.MipLevels > 0);
                ASSERT(!has_resource || desc.Texture2DArray.MostDetailedMip + desc.Texture2DArray.MipLevels <= (view.resource)->get_desc().as_texture().mip_levels);
            },
            [&](const Views::ShaderResource::Texture3D& texture_3d) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
                desc.Texture3D.MostDetailedMip = texture_3d.most_detailed_mip;
                desc.Texture3D.MipLevels = texture_3d.mip_levels;
                desc.Texture3D.ResourceMinLODClamp = texture_3d.resource_min_lod_clamp;

                if (has_resource && desc.Texture3D.MipLevels == 0) desc.Texture3D.MipLevels = (view.resource)->get_desc().as_texture().mip_levels - desc.Texture3D.MostDetailedMip;
            },
            [&](const Views::ShaderResource::Texture2DMS& texture_2d_ms) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
            },
            [&](const Views::ShaderResource::Texture2DMSArray& texture_2d_ms_array) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY;
                desc.Texture2DMSArray.FirstArraySlice = texture_2d_ms_array.first_array_slice;
                desc.Texture2DMSArray.ArraySize = texture_2d_ms_array.array_size;
            },
            [&](const Views::ShaderResource::Cube& cube) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
                desc.TextureCube.MostDetailedMip = cube.most_detailed_mip;
                desc.TextureCube.MipLevels = cube.mip_levels;
                desc.TextureCube.ResourceMinLODClamp = cube.resource_min_lod_clamp;

                if (has_resource && desc.TextureCube.MipLevels == 0) desc.TextureCube.MipLevels = (view.resource)->get_desc().as_texture().mip_levels - desc.TextureCube.MostDetailedMip;

                ASSERT(desc.TextureCube.MipLevels > 0);
                ASSERT(!has_resource || desc.TextureCube.MostDetailedMip + desc.TextureCube.MipLevels <= (view.resource)->get_desc().as_texture().mip_levels);
            },
            [&](const Views::ShaderResource::CubeArray& cube_array) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
                desc.TextureCubeArray.MostDetailedMip = cube_array.most_detailed_mip;
                desc.TextureCubeArray.MipLevels = cube_array.mip_levels;
                desc.TextureCubeArray.ResourceMinLODClamp = cube_array.resource_min_lod_clamp;
                desc.TextureCubeArray.NumCubes = cube_array.num_cubes;
                desc.TextureCubeArray.First2DArrayFace = cube_array.first_2d_array_face;

                if (has_resource && desc.TextureCubeArray.MipLevels == 0) desc.TextureCubeArray.MipLevels = (view.resource)->get_desc().as_texture().mip_levels - desc.TextureCubeArray.MostDetailedMip;

            },
            [&](const Views::ShaderResource::Raytracing& raytracing) {
                desc.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
                desc.RaytracingAccelerationStructure.Location = to_native(static_cast<Buffer*>(view.resource.get())->get_resource_address().offset(raytracing.offset_in_bytes));
                native_resource = nullptr;
            },
            [&](auto other) {
                ASSERT(false);
                std::unreachable();
            }
            }, view.view);

        auto size = heap.device.get_descriptor_size(heap.desc.heap_type);

        {
            	  PROFILE(L"CPU");

            auto h = heap.cpu_start;
            h.Offset(offset, size);
            heap.device.native_device->CreateShaderResourceView(native_resource, &desc, h);
         //   if constexpr (Debug::check_errors)    TEST(heap.device, heap.device.native_device->GetDeviceRemovedReason());
        }

        if (heap.gpu_heap && !skip_gpu_write)
        {
             PROFILE(L"GPU");
            auto h = heap.gpu_cpu_start;
            h.Offset(offset, size);
            heap.device.native_device->CreateShaderResourceView(native_resource, &desc, h);
          //  if constexpr (Debug::check_errors)    TEST(heap.device, heap.device.native_device->GetDeviceRemovedReason());
        }
    }

    void Descriptor::place(const Views::RenderTarget& view, bool skip_gpu_write)
    {
        if constexpr (Debug::debug_views)
        {
            Log::get() << Log::level_debug << "Creating " << view << Log::endl;
        }

        D3D12_RENDER_TARGET_VIEW_DESC desc;
        desc.Format = ::to_native(view.format);

        std::visit(overloaded{
            [&](const Views::RenderTarget::Buffer& buffer) {
                desc.ViewDimension = D3D12_RTV_DIMENSION_BUFFER;
                desc.Buffer.FirstElement = buffer.first_element;
                desc.Buffer.NumElements = buffer.num_elements;
            },
            [&](const Views::RenderTarget::Texture1D& texture_1d) {
                desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE1D;
                desc.Texture1D.MipSlice = texture_1d.mip_slice;
            },
            [&](const Views::RenderTarget::Texture1DArray& texture_1d_array) {
                desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE1DARRAY;
                desc.Texture1DArray.MipSlice = texture_1d_array.mip_slice;
                desc.Texture1DArray.FirstArraySlice = texture_1d_array.first_array_slice;
                desc.Texture1DArray.ArraySize = texture_1d_array.array_size;
            },
            [&](const Views::RenderTarget::Texture2D& texture_2d) {
                desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
                desc.Texture2D.MipSlice = texture_2d.mip_slice;
                desc.Texture2D.PlaneSlice = texture_2d.plane_slice;

                ASSERT(desc.Texture2D.PlaneSlice == 0);
            },
            [&](const Views::RenderTarget::Texture2DArray& texture_2d_array) {
                desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
                desc.Texture2DArray.MipSlice = texture_2d_array.mip_slice;
                desc.Texture2DArray.PlaneSlice = texture_2d_array.plane_slice;
                desc.Texture2DArray.FirstArraySlice = texture_2d_array.first_array_slice;
                desc.Texture2DArray.ArraySize = texture_2d_array.array_size;

                ASSERT(desc.Texture2DArray.PlaneSlice == 0);
            },
            [&](const Views::RenderTarget::Texture3D& texture_3d) {
                desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE3D;
                desc.Texture3D.MipSlice = texture_3d.mip_slice;
                desc.Texture3D.FirstWSlice = texture_3d.first_w_slice;
                desc.Texture3D.WSize = texture_3d.w_size;
            },
            [&](const Views::RenderTarget::Texture2DMS& texture_2d_ms) {
                desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DMS;
            },
            [&](const Views::RenderTarget::Texture2DMSArray& texture_2d_ms_array) {
                desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DMSARRAY;
                desc.Texture2DMSArray.FirstArraySlice = texture_2d_ms_array.first_array_slice;
                desc.Texture2DMSArray.ArraySize = texture_2d_ms_array.array_size;
            },
            [&](auto other) {
                ASSERT(false);
                std::unreachable();
            }
            }, view.view);

        auto native_resource = (view.resource) ? (view.resource)->native_resource.Get() : nullptr;
        auto size = heap.device.get_descriptor_size(heap.desc.heap_type);

        {
            auto h = heap.cpu_start;
            h.Offset(offset, size);
            heap.device.native_device->CreateRenderTargetView(native_resource, &desc, h);
            if constexpr (Debug::check_errors)    TEST(heap.device, heap.device.native_device->GetDeviceRemovedReason());
        }

        if (heap.gpu_heap && !skip_gpu_write)
        {
            auto h = heap.gpu_cpu_start;
            h.Offset(offset, size);
            heap.device.native_device->CreateRenderTargetView(native_resource, &desc, h);
            if constexpr (Debug::check_errors)    TEST(heap.device, heap.device.native_device->GetDeviceRemovedReason());
        }
    }

    void Descriptor::place(const Views::DepthStencil& view, bool skip_gpu_write)
    {
        if constexpr (Debug::debug_views)
        {
            Log::get() << Log::level_debug << "Creating " << view << Log::endl;
        }

        D3D12_DEPTH_STENCIL_VIEW_DESC desc;
        desc.Format = ::to_native(view.format);
        desc.Flags = D3D12_DSV_FLAGS::D3D12_DSV_FLAG_NONE;

        if (check(view.flags & Views::DepthStencil::Flags::ReadOnlyDepth))
        {
            desc.Flags |= D3D12_DSV_FLAGS::D3D12_DSV_FLAG_READ_ONLY_DEPTH;
        }

        if (check(view.flags & Views::DepthStencil::Flags::ReadOnlyStencil))
        {
            desc.Flags |= D3D12_DSV_FLAGS::D3D12_DSV_FLAG_READ_ONLY_STENCIL;
        }

        std::visit(overloaded{
            [&](const Views::DepthStencil::Texture1D& texture_1d) {
                desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE1D;
                desc.Texture1D.MipSlice = texture_1d.mip_slice;
            },
            [&](const Views::DepthStencil::Texture1DArray& texture_1d_array) {
                desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE1DARRAY;
                desc.Texture1DArray.MipSlice = texture_1d_array.mip_slice;
                desc.Texture1DArray.FirstArraySlice = texture_1d_array.first_array_slice;
                desc.Texture1DArray.ArraySize = texture_1d_array.array_size;
            },
            [&](const Views::DepthStencil::Texture2D& texture_2d) {
                desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
                desc.Texture2D.MipSlice = texture_2d.mip_slice;
            },
            [&](const Views::DepthStencil::Texture2DArray& texture_2d_array) {
                desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
                desc.Texture2DArray.MipSlice = texture_2d_array.mip_slice;
                desc.Texture2DArray.FirstArraySlice = texture_2d_array.first_array_slice;
                desc.Texture2DArray.ArraySize = texture_2d_array.array_size;
            },
            [&](const Views::DepthStencil::Texture2DMS& texture_2d_ms) {
                desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DMS;
            },
            [&](const Views::DepthStencil::Texture2DMSArray& texture_2d_ms_array) {
                desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY;
                desc.Texture2DMSArray.FirstArraySlice = texture_2d_ms_array.first_array_slice;
                desc.Texture2DMSArray.ArraySize = texture_2d_ms_array.array_size;
            },
            [&](auto other) {
                ASSERT(false);
                std::unreachable();
            }
            }, view.view);

        auto native_resource = (view.resource) ? (view.resource)->native_resource.Get() : nullptr;
        auto size = heap.device.get_descriptor_size(heap.desc.heap_type);

        {
            auto h = heap.cpu_start;
            h.Offset(offset, size);
            heap.device.native_device->CreateDepthStencilView(native_resource, &desc, h);
        }

        if (heap.gpu_heap && !skip_gpu_write)
        {
            auto h = heap.gpu_cpu_start;
            h.Offset(offset, size);
            heap.device.native_device->CreateDepthStencilView(native_resource, &desc, h);
        }

        if constexpr (Debug::check_errors)    TEST(heap.device, heap.device.native_device->GetDeviceRemovedReason());

    }
    void Descriptor::place(const Views::UnorderedAccess& view, bool skip_gpu_write)
    {
        if constexpr (Debug::debug_views)
        {
            Log::get() << Log::level_debug << "Creating " << view << Log::endl;
        }

        Resource::ptr counter_resource = nullptr;
        D3D12_UNORDERED_ACCESS_VIEW_DESC desc;

        desc.Format = ::to_native(view.format);

        std::visit(overloaded{
            [&](const Views::UnorderedAccess::Buffer& buffer) {
                desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
                desc.Buffer.FirstElement = buffer.first_element;
                desc.Buffer.NumElements = buffer.num_elements;
                desc.Buffer.StructureByteStride = buffer.structure_byte_stride;
                desc.Buffer.Flags = buffer.raw ? D3D12_BUFFER_UAV_FLAG_RAW : D3D12_BUFFER_UAV_FLAG_NONE;
                desc.Buffer.CounterOffsetInBytes = buffer.counter_offset_in_bytes;

                counter_resource = buffer.counter_resource;

                // No resource: a null view ([Auto] fallback for an unbound member).
                ASSERT(!view.resource || (desc.Buffer.FirstElement + desc.Buffer.NumElements) * desc.Buffer.StructureByteStride <= view.resource->get_desc().as_buffer().size_in_bytes);
                ASSERT(!counter_resource || buffer.structure_byte_stride);
                ASSERT(!counter_resource || buffer.structure_byte_stride);
            },
            [&](const Views::UnorderedAccess::Texture1D& texture_1d) {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1D;
                desc.Texture1D.MipSlice = texture_1d.mip_slice;
            },
            [&](const Views::UnorderedAccess::Texture1DArray& texture_1d_array) {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1DARRAY;
                desc.Texture1DArray.MipSlice = texture_1d_array.mip_slice;
                desc.Texture1DArray.FirstArraySlice = texture_1d_array.first_array_slice;
                desc.Texture1DArray.ArraySize = texture_1d_array.array_size;
            },
            [&](const Views::UnorderedAccess::Texture2D& texture_2d) {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
                desc.Texture2D.MipSlice = texture_2d.mip_slice;
                desc.Texture2D.PlaneSlice = texture_2d.plane_slice;

                ASSERT(desc.Texture2D.PlaneSlice == 0);
            },
            [&](const Views::UnorderedAccess::Texture2DArray& texture_2d_array) {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
                desc.Texture2DArray.MipSlice = texture_2d_array.mip_slice;
                desc.Texture2DArray.PlaneSlice = texture_2d_array.plane_slice;
                desc.Texture2DArray.FirstArraySlice = texture_2d_array.first_array_slice;
                desc.Texture2DArray.ArraySize = texture_2d_array.array_size;

                ASSERT(desc.Texture2DArray.PlaneSlice == 0);
            },
            [&](const Views::UnorderedAccess::Texture3D& texture_3d) {
                desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
                desc.Texture3D.MipSlice = texture_3d.mip_slice;
                desc.Texture3D.FirstWSlice = texture_3d.first_w_slice;
                desc.Texture3D.WSize = texture_3d.w_size;
            },
            [&](auto other) {
                ASSERT(false);
                std::unreachable();
            }
            }, view.view);

        auto native_resource = (view.resource) ? (view.resource)->native_resource.Get() : nullptr;
        auto native_counter_resource = counter_resource ? counter_resource->native_resource.Get() : nullptr;

        auto size = heap.device.get_descriptor_size(heap.desc.heap_type);

        {
            auto h = heap.cpu_start;
            h.Offset(offset, size);

            heap.device.native_device->CreateUnorderedAccessView(native_resource, native_counter_resource, &desc, h);
            if constexpr (Debug::check_errors)    TEST(heap.device, heap.device.native_device->GetDeviceRemovedReason());
        }

        if (heap.gpu_heap && !skip_gpu_write)
        {
            auto h = heap.gpu_cpu_start;
            h.Offset(offset, size);
            heap.device.native_device->CreateUnorderedAccessView(native_resource, native_counter_resource, &desc, h);
            if constexpr (Debug::check_errors)    TEST(heap.device, heap.device.native_device->GetDeviceRemovedReason());
        }
    }

    void Descriptor::place(const Views::ConstantBuffer& view, bool skip_gpu_write)
    {
        if constexpr (Debug::debug_views)
        {
            Log::get() << Log::level_debug << "Creating " << view << Log::endl;
        }
        ASSERT(view.size_in_bytes % 256 == 0);
        D3D12_CONSTANT_BUFFER_VIEW_DESC desc;

        desc.BufferLocation = (view.resource)->get_address() + view.offset_in_bytes;
        desc.SizeInBytes = view.size_in_bytes;

        auto size = heap.device.get_descriptor_size(heap.desc.heap_type);

        {
            auto h = heap.cpu_start;
            h.Offset(offset, size);

            heap.device.native_device->CreateConstantBufferView(&desc, h);
            if constexpr (Debug::check_errors)    TEST(heap.device, heap.device.native_device->GetDeviceRemovedReason());
        }

        if (heap.gpu_heap && !skip_gpu_write)
        {
            auto h = heap.gpu_cpu_start;
            h.Offset(offset, size);
            heap.device.native_device->CreateConstantBufferView(&desc, h);
            if constexpr (Debug::check_errors)    TEST(heap.device, heap.device.native_device->GetDeviceRemovedReason());
        }
    }

    void Descriptor::operator=(const Descriptor& r)
    {
        ASSERT(heap.desc.heap_type == r.heap.desc.heap_type);
        D3D12_DESCRIPTOR_HEAP_TYPE type = (D3D12_DESCRIPTOR_HEAP_TYPE)::to_native(heap.desc.heap_type);

        auto my = heap.cpu_start;
        auto other = r.heap.cpu_start;
        auto size = heap.device.get_descriptor_size(heap.desc.heap_type);
        my.Offset(offset, size);
        other.Offset(r.offset, size);

        ASSERT(my != other);
        heap.device.native_device->CopyDescriptorsSimple(1, my, other, type);

        // The CopyDescriptors source must be non-shader-visible, so it always reads
        // from r's CPU-only mirror above. If the destination heap is also shader-visible,
        // mirror the copy into its GPU-visible heap too (source stays r's CPU heap).
        if (heap.gpu_heap)
        {
            auto my_gpu = heap.gpu_cpu_start;
            my_gpu.Offset(offset, size);
            heap.device.native_device->CopyDescriptorsSimple(1, my_gpu, other, type);
        }

        if constexpr (Debug::check_errors)    TEST(heap.device, heap.device.native_device->GetDeviceRemovedReason());
    }

    void API::DescriptorHeap::copy_ranges_to_gpu(std::span<const std::pair<uint64, uint64>> ranges)
    {
        PROFILE(L"copy_ranges_to_gpu");

        if (!gpu_heap || ranges.empty()) return;

        std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> dest_starts;
        std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> src_starts;
        std::vector<uint> sizes;
        dest_starts.reserve(ranges.size());
        src_starts.reserve(ranges.size());
        sizes.reserve(ranges.size());

        for (auto& [from, to] : ranges)
        {
            if (to <= from) continue;
            uint count = static_cast<uint>(to - from);

            auto dst = gpu_cpu_start;
            dst.Offset(static_cast<int>(from), handle_size);
            auto src = cpu_start;
            src.Offset(static_cast<int>(from), handle_size);

            dest_starts.push_back(dst);
            src_starts.push_back(src);
            sizes.push_back(count);
        }

        if (dest_starts.empty()) return;

        D3D12_DESCRIPTOR_HEAP_TYPE type = (D3D12_DESCRIPTOR_HEAP_TYPE)::to_native(desc.heap_type);
        device.native_device->CopyDescriptors(
            static_cast<uint>(dest_starts.size()), dest_starts.data(), sizes.data(),
            static_cast<uint>(src_starts.size()), src_starts.data(), sizes.data(),
            type);

        if constexpr (Debug::check_errors)    TEST(device, device.native_device->GetDeviceRemovedReason());
    }

    uint DescriptorHeap::get_size()
    {
        return desc.count;
    }
    namespace API
    {
        DescriptorHeap::DescriptorHeap(Device& device, const DescriptorHeapDesc& desc) : device(device), desc(desc)
        {
            D3D12_DESCRIPTOR_HEAP_DESC native_desc = {};
            native_desc.NumDescriptors = desc.count;
            native_desc.Type = to_native(desc.heap_type);
            native_desc.Flags = to_native(DescriptorHeapFlags::None);
            native_desc.NodeMask = 1;

            TEST(device, device.native_device->CreateDescriptorHeap(&native_desc, IID_PPV_ARGS(&cpu_heap)));
            cpu_start = cpu_heap->GetCPUDescriptorHandleForHeapStart();

            if (check(desc.flags & DescriptorHeapFlags::ShaderVisible))
            {
                native_desc.Flags = to_native(DescriptorHeapFlags::ShaderVisible);
                TEST(device, device.native_device->CreateDescriptorHeap(&native_desc, IID_PPV_ARGS(&gpu_heap)));
                gpu_cpu_start = gpu_heap->GetCPUDescriptorHandleForHeapStart();

                gpu_start = gpu_heap->GetGPUDescriptorHandleForHeapStart();
            }

            handle_size = device.get_descriptor_size(desc.heap_type);
        }

        HAL::Descriptor DescriptorHeap::operator[](uint i)
        {
            auto self = static_cast<HAL::DescriptorHeap*>(this);

            return HAL::Descriptor{ *self, i };
        }
    }
}

namespace Graphics
{

}
