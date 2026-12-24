module HAL:Device;
import :Debug;
import :Streamline;
import :DLSS;
import :Utils;
import :HeapAllocators;

import d3d12;
import dxgi;
import dstorage;
import windows;
import Core;

namespace HAL
{
    TextureFootprint Device::get_texture_layout(const ResourceDesc& rdesc, uint sub_resource)
    {
        auto& desc = rdesc.as_texture();

        uint64 required_size = 0;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
        uint num_rows;
        uint64 row_sizes_in_bytes;
        D3D::ResourceDesc native_desc = ::to_native(rdesc);
        get_native_device()->GetCopyableFootprints1(&native_desc, sub_resource, 1, 0, &footprint, &num_rows,
                                                    &row_sizes_in_bytes, &required_size);

        return {
            required_size, num_rows, footprint.Footprint.RowPitch, static_cast<uint>(num_rows * footprint.Footprint.RowPitch),
            D3D12::TEXTURE_DATA_PLACEMENT_ALIGNMENT, from_native(footprint.Footprint.Format)
        };
    }

    TextureRangeLayout Device::get_texture_range_layout(const ResourceDesc& rdesc, uint first_subresource, uint count)
    {
        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(count);
        std::vector<uint> num_rows(count);
        std::vector<uint64> row_sizes(count);
        uint64 total_size = 0;
        D3D::ResourceDesc native_desc = ::to_native(rdesc);
        get_native_device()->GetCopyableFootprints1(&native_desc, first_subresource, count, 0, footprints.data(), num_rows.data(),
                                                    row_sizes.data(), &total_size);

        TextureRangeLayout result;
        result.total_size = total_size;
        result.subresources.resize(count);
        for (uint i = 0; i < count; i++)
        {
            auto& s = result.subresources[i];
            s.offset = footprints[i].Offset;
            s.row_pitch = footprints[i].Footprint.RowPitch;
            s.row_size = static_cast<uint>(row_sizes[i]);
            s.rows = num_rows[i];
            s.depth = footprints[i].Footprint.Depth;
            s.slice_pitch = uint64(s.row_pitch) * s.rows;
        }

        return result;
    }

    TextureFootprint Device::get_texture_layout(const ResourceDesc& rdesc, uint sub_resource, ivec3 box)
    {
        auto& desc = rdesc.as_texture();

        uint rows_count = box.y;

        // box.y is in texels; every block-compressed format packs rows in
        // groups of 4 texels per block row, not just BC7.
        if (desc.format.is_compressed())
            rows_count = (rows_count + 3) / 4;
        uint64 required_size = 0;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
        uint num_rows;
        uint64 row_sizes_in_bytes;
        D3D::ResourceDesc native_desc = ::to_native(rdesc);
        get_native_device()->GetCopyableFootprints1(&native_desc, sub_resource, 1, 0, &footprint, &num_rows,
                                                    &row_sizes_in_bytes, &required_size);
        uint64 res_stride = math::align_up(row_sizes_in_bytes, D3D12::TEXTURE_DATA_PITCH_ALIGNMENT);
        uint64 size = res_stride * rows_count * box.z;

        return {
            size, rows_count, static_cast<uint>(res_stride), static_cast<uint>(res_stride * rows_count),
            D3D12::TEXTURE_DATA_PLACEMENT_ALIGNMENT, from_native(footprint.Footprint.Format)
        };
    }

    std::vector<std::byte> Device::compress(std::span<std::byte> source)
    {
        // The codec is not thread safe (dstorage.h), and two assets can be saved at once. It spreads one call over
        // every core itself, so taking turns costs nothing.
        static std::mutex codec_mutex;
        std::lock_guard<std::mutex> g(codec_mutex);

        std::vector<std::byte> dest;

        size_t max_size = buffer_compression->CompressBufferBound(static_cast<uint32_t>(source.size()));

        dest.resize(max_size);

        size_t actual_compressed_size = 0;

        HRESULT compression_result = buffer_compression->CompressBuffer(
            reinterpret_cast<const void*>(source.data()),
            static_cast<uint32_t>(source.size()),
            DSTORAGE_COMPRESSION_BEST_RATIO,
            reinterpret_cast<void*>(dest.data()),
            static_cast<uint32_t>(dest.size()),
            &actual_compressed_size);

        TEST(*this, compression_result);
        dest.resize(actual_compressed_size);
        return dest;
    }

    namespace API
    {
        uint Device::get_descriptor_size(DescriptorHeapType type) const
        {
            return descriptor_sizes[type];
        }

        HRESULT Device::get_device_removed_reason() const
        {
            return native_device->GetDeviceRemovedReason();
        }

        uint Device::subresources(const ResourceDesc& desc) const
        {
            if (desc.is_buffer())
                return 1;

            auto texture_desc = desc.as_texture();
            uint count = D3D12GetFormatPlaneCount(native_device.Get(), ::to_native(texture_desc.format));
            return texture_desc.mip_levels * texture_desc.array_size * count;
        }

        void Device::dump_dred()
        {
            ComPtr<ID3D12DeviceRemovedExtendedData> dred;
            TEST(*this, native_device->QueryInterface(IID_PPV_ARGS(&dred)));

            D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT dred_auto_breadcrumbs_output = {};
            D3D12_DRED_PAGE_FAULT_OUTPUT dred_page_fault_output = {};
            TEST(*this, dred->GetAutoBreadcrumbsOutput(&dred_auto_breadcrumbs_output));
            TEST(*this, dred->GetPageFaultAllocationOutput(&dred_page_fault_output));

            auto parse_node = [](const D3D12_AUTO_BREADCRUMB_NODE& node)
            {
                Log::get() << node << Log::endl;
            };

            auto node = dred_auto_breadcrumbs_output.pHeadAutoBreadcrumbNode;

            while (node)
            {
                parse_node(*node);
                node = node->pNext;
            }

            // PageFaultVA == 0 with no allocation nodes means the removal was
            // a hang/TDR rather than a fault -- that distinction is itself the
            // first thing to know when reading a DRED dump.
            Log::get() << "DRED page fault VA = 0x" << std::format("{:016X}", dred_page_fault_output.PageFaultVA) << Log::endl;

            auto log_allocations = [](const char* title, auto* alloc)
            {
                for (; alloc; alloc = alloc->pNext)
                {
                    if (alloc->ObjectNameW)
                        Log::get() << title << " " << alloc->AllocationType << " " << std::wstring_view(alloc->ObjectNameW) << Log::endl;
                    else
                        Log::get() << title << " " << alloc->AllocationType << " " << std::string_view(alloc->ObjectNameA ? alloc->ObjectNameA : "<unnamed>") << Log::endl;
                }
            };

            log_allocations("DRED existing allocation at fault VA:", dred_page_fault_output.pHeadExistingAllocationNode);
            log_allocations("DRED recently freed allocation at fault VA:", dred_page_fault_output.pHeadRecentFreedAllocationNode);
        }

        void Device::process_result(HRESULT hr, std::string_view line) const
        {
            if (failed(hr))
            {
                Log::get().crash_error(hr, line);

                // A failed call after the device is actually gone (TDR/hang,
                // a bad ExecuteIndirect argument, an OOB UAV write) returns
                // one of these three regardless of which API call happened
                // to be the one that noticed -- that call site is rarely the
                // real cause, since the GPU had already stopped processing
                // commands earlier. DRED's breadcrumb trail is what actually
                // names the last GPU command that made progress, so log the
                // removed-reason HRESULT itself (previously computed and
                // silently discarded -- see the old dead store below) and the
                // breadcrumbs before ASSERT/__debugbreak() below stops
                // everything, or this diagnostic never makes it to log.txt.
                HRESULT removed_reason = get_device_removed_reason();
                if (is_device_lost(removed_reason) || is_device_lost(hr))
                {
                    Log::get() << "D3D12 DEVICE REMOVED: reason = " << std::system_category().message(removed_reason) << Log::endl;
                    const_cast<Device*>(this)->dump_dred();
                }

                __debugbreak();
                ASSERT(false);
            }
        }

        RaytracingPrebuildInfo Device::calculate_buffers(const RaytracingBuildDescBottomInputs& desc)
        {
            auto inputs = to_native(desc);

            inputs.NumDescs = static_cast<uint>(inputs.descs.size());
            inputs.pGeometryDescs = inputs.descs.data();

            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info;
            native_device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
            return { info.ResultDataMaxSizeInBytes, info.ScratchDataSizeInBytes, info.UpdateScratchDataSizeInBytes };
        }

        RaytracingPrebuildInfo Device::calculate_buffers(const RaytracingBuildDescTopInputs& desc)
        {
            auto inputs = to_native(desc);
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info;
            native_device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
            return { info.ResultDataMaxSizeInBytes, info.ScratchDataSizeInBytes, info.UpdateScratchDataSizeInBytes };
        }

        Device::~Device()
        {
            buffer_compression.Reset();

            native_device.Reset();

            IDXGIDebug* debug_device = nullptr;
            HRESULT hr = DXGIGetDebugInterface1(0, IID_PPV_ARGS(&debug_device));
            if (succeeded(hr) && debug_device)
                debug_device->ReportLiveObjects(DXGI::DEBUG_ALL, DXGI::DEBUG_RLO_ALL);
        }

    } // namespace API

    HAL::DeviceProperties Device::probe(HAL::Adapter::ptr adapter)
    {
        HAL::DeviceProperties props;

        ComPtr<ID3D12Device> temp_device;
        D3D12CreateDevice(adapter->native_adapter.Get(), D3D_FEATURE_LEVEL_12_2, IID_PPV_ARGS(&temp_device));
        if (!temp_device)
            return props;

        props.name = convert(std::wstring_view(adapter->get_desc().Description));

        D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
        D3D12_FEATURE_DATA_D3D12_OPTIONS7 options7 = {};
        D3D12_FEATURE_DATA_D3D12_OPTIONS16 options16 = {};
        D3D12_FEATURE_DATA_SHADER_MODEL supported_shader_model = { D3D_SHADER_MODEL_6_8 };

        temp_device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5));
        temp_device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &options7, sizeof(options7));
        temp_device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &options16, sizeof(options16));
        temp_device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &supported_shader_model, sizeof(supported_shader_model));

        props.rtx                    = options5.RaytracingTier != D3D12_RAYTRACING_TIER_NOT_SUPPORTED;
        props.ray_query              = options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1;
        props.mesh_shader            = options7.MeshShaderTier >= D3D12_MESH_SHADER_TIER_1;
        props.full_bindless          = supported_shader_model.HighestShaderModel >= D3D_SHADER_MODEL_6_6;
        props.direct_gpu_upload_heap = options16.GPUUploadHeapSupported;

        {   // NVIDIA Streamline capability, per adapter.
            auto& sl = Nvidia::Streamline::get();
            const auto luid = adapter->get_desc().AdapterLuid;
            props.dlss    = sl.supports(Nvidia::Feature::DLSS,              &luid, sizeof(luid));
            props.dlss_rr = sl.supports(Nvidia::Feature::RayReconstruction, &luid, sizeof(luid));
        }

        return props;
    }

    namespace API
    {

        size_t Device::get_vram()
        {
            auto self = static_cast<HAL::Device*>(this);

            DXGI_QUERY_VIDEO_MEMORY_INFO video_memory_info;
            self->adapter->native_adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &video_memory_info);
            size_t used_vram = video_memory_info.CurrentUsage / 1024 / 1024;
            return used_vram;
        }

        size_t Device::get_upload_heap()
        {
            auto self = static_cast<HAL::Device*>(this);
            return self->get_heap_factory().get_upload_bytes() / 1024 / 1024;
        }

        size_t Device::get_readback_heap()
        {
            auto self = static_cast<HAL::Device*>(this);
            return self->get_heap_factory().get_readback_bytes() / 1024 / 1024;
        }

        void Device::init(DeviceDesc& desc)
        {
            auto self = static_cast<HAL::Device*>(this);

            D3D12CreateDevice(
                desc.adapter->native_adapter.Get(),
                D3D_FEATURE_LEVEL_12_2,
                IID_PPV_ARGS(&native_device)
            );

            if (!native_device) return;

            // Manual hooking: hand the device to Streamline ourselves.
            Nvidia::Streamline::get().bind_device(native_device);

            // Resolve DLSS's entry points now (must happen after bind_device,
            // and DLSS::get() only resolves once as a singleton).
            if (Nvidia::Streamline::get().available())
            {
                auto& dlss = Nvidia::DLSS::get();

                // One-shot end-to-end check that resolution + a real query work.
                Nvidia::DLSSOptimalSettings settings{};
                const bool queried = dlss.available()
                    && dlss.get_optimal_settings(Nvidia::DLSSMode::Balanced, { 1920, 1080 }, /*hdr=*/true, settings);

                Log::get() << (std::string("[Streamline] DLSS available=") + (dlss.available() ? "yes" : "no")
                              + (queried ? (", Balanced@1920x1080 -> render "
                                            + std::to_string(settings.render_size.x) + "x"
                                            + std::to_string(settings.render_size.y))
                                         : "")) << Log::endl;
            }

            self->adapter = desc.adapter;
            self->properties.name = convert(std::wstring_view(desc.adapter->get_desc().Description));

            for (auto type : magic_enum::enum_values<DescriptorHeapType>())
            {
                descriptor_sizes[type] = native_device->GetDescriptorHandleIncrementSize(::to_native(type));
            }

            D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
            D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
            D3D12_FEATURE_DATA_D3D12_OPTIONS7 options7 = {};
            D3D12_FEATURE_DATA_D3D12_OPTIONS12 options12 = {};
            D3D12_FEATURE_DATA_D3D12_OPTIONS16 options16 = {};
            D3D12_FEATURE_DATA_SHADER_MODEL supported_shader_model = { D3D_SHADER_MODEL_6_8 };

            TEST(*this,
                 native_device->CheckFeatureSupport(D3D12_FEATURE::D3D12_FEATURE_D3D12_OPTIONS16, &options16, sizeof(
                     options16)));
            TEST(*this,
                 native_device->CheckFeatureSupport(D3D12_FEATURE::D3D12_FEATURE_D3D12_OPTIONS12, &options12, sizeof(
                     options12)));
            TEST(*this,
                 native_device->CheckFeatureSupport(D3D12_FEATURE::D3D12_FEATURE_D3D12_OPTIONS7, &options7, sizeof(
                     options7)));
            TEST(*this, native_device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5)));
            TEST(*this,
                 native_device->CheckFeatureSupport(D3D12_FEATURE::D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options
                 )));
            TEST(*this,
                 native_device->CheckFeatureSupport(D3D12_FEATURE::D3D12_FEATURE_SHADER_MODEL, &supported_shader_model,
                     sizeof(supported_shader_model)));

            auto& properties = self->properties;
            properties.rtx                    = options5.RaytracingTier != D3D12_RAYTRACING_TIER_NOT_SUPPORTED;
            properties.ray_query              = options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1;
            properties.full_bindless          = supported_shader_model.HighestShaderModel >= D3D_SHADER_MODEL_6_6;
            properties.mesh_shader            = options7.MeshShaderTier >= D3D12_MESH_SHADER_TIER_1;
            properties.tiled_3d               = options.TiledResourcesTier >= D3D12_TILED_RESOURCES_TIER_3;
            properties.tiled_depth            = options.TiledResourcesTier >= D3D12_TILED_RESOURCES_TIER_2;
            properties.streamed_textures      = options.TiledResourcesTier >= D3D12_TILED_RESOURCES_TIER_1;
            properties.direct_gpu_upload_heap = options16.GPUUploadHeapSupported;

            if constexpr (HAL::Debug::validation_errors)
            {
                ComPtr<ID3D12InfoQueue> info_queue;
                if (succeeded(native_device.As(&info_queue)))
                {
                    D3D12_MESSAGE_ID hide[] =
                    {
                        D3D12_MESSAGE_ID::D3D12_MESSAGE_ID_HEAP_ADDRESS_RANGE_INTERSECTS_MULTIPLE_BUFFERS,
                        D3D12_MESSAGE_ID::D3D12_MESSAGE_ID_GETHEAPPROPERTIES_INVALIDRESOURCE,
                        D3D12_MESSAGE_ID::D3D12_MESSAGE_ID_CREATERESOURCE_INVALIDALIGNMENT,
                        D3D12_MESSAGE_ID::D3D12_MESSAGE_ID_NON_RETAIL_SHADER_MODEL_WONT_VALIDATE,
                        D3D12_MESSAGE_ID::D3D12_MESSAGE_ID_CREATEPIPELINESTATE_CACHEDBLOBDESCMISMATCH,
                        D3D12_MESSAGE_ID::D3D12_MESSAGE_ID_EMPTY_DISPATCH,
                        D3D12_MESSAGE_ID::D3D12_MESSAGE_ID_RESOLVE_QUERY_INVALID_QUERY_STATE,
                        D3D12_MESSAGE_ID::D3D12_MESSAGE_ID_NON_OPTIMAL_BARRIER_ONLY_EXECUTE_COMMAND_LISTS,
                        D3D12_MESSAGE_ID(1380)
                        //D3D12_MESSAGE_ID::D3D12_MESSAGE_ID_CREATERESOURCE_INVALIDALIGNMENT_SMALLRESOURCE
                    };

                    D3D12_INFO_QUEUE_FILTER filter = {};
                    filter.DenyList.NumIDs = static_cast<uint>(std::size(hide));
                    filter.DenyList.pIDList = hide;
                    info_queue->AddStorageFilterEntries(&filter);
                }

                // Mirror debug-layer output into workdir/log.txt. Without this the
                // messages only reach the attached debugger's output window, which
                // makes barrier work (where the validation layer IS the test) hard
                // to iterate on from a plain console run.
                ComPtr<ID3D12InfoQueue1> info_queue1;
                if (succeeded(native_device.As(&info_queue1)))
                {
                    DWORD cookie = 0;
                    info_queue1->RegisterMessageCallback(
                        [](D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity,
                           D3D12_MESSAGE_ID id, LPCSTR description, void*)
                        {
                            const char* tag =
                                severity == D3D12_MESSAGE_SEVERITY_CORRUPTION ? "D3D12 CORRUPTION" :
                                severity == D3D12_MESSAGE_SEVERITY_ERROR      ? "D3D12 ERROR"      :
                                severity == D3D12_MESSAGE_SEVERITY_WARNING    ? "D3D12 WARNING"    :
                                nullptr;

                            if (!tag) return;   // INFO/MESSAGE would drown the log

                            Log::get() << tag << " #" << int(id) << ": " << description << Log::endl;

                            if (severity == D3D12_MESSAGE_SEVERITY_CORRUPTION || severity == D3D12_MESSAGE_SEVERITY_ERROR)
                                Debug::ValidationLog::report(std::string(tag) + " #" + std::to_string(int(id)) + ": " + description);
                        },
                        D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr, &cookie);

                    Log::get() << "D3D12 SETUP: message callback registered, cookie " << int(cookie) << Log::endl;
                }
                else
                {
                    Log::get() << "D3D12 SETUP: ID3D12InfoQueue1 unavailable — no callback" << Log::endl;
                }
            }

            DSTORAGE_CONFIGURATION ds_config{};
            DStorageSetConfiguration(&ds_config);

            DStorageCreateCompressionCodec(
                DSTORAGE_COMPRESSION_FORMAT_GDEFLATE,
                0,
                IID_PPV_ARGS(&buffer_compression));
        }

        D3D::Device Device::get_native_device()
        {
            return native_device;
        }

        ResourceAllocationInfo Device::get_alloc_info(const ResourceDesc& desc)
        {
            auto it = alloc_info.find(desc);
            if (it != alloc_info.end())
            {
                return (it->second);
            }

            auto native_desc = ::to_native(desc);
            if (native_desc.Dimension != D3D12_RESOURCE_DIMENSION_BUFFER)
            {
                if ((native_desc.Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET |
                                          D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) == 0)
                {
                    native_desc.Alignment = D3D12::SMALL_RESOURCE_PLACEMENT_ALIGNMENT;
                }
            }
            if (native_desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D)
            {
                ASSERT(native_desc.SampleDesc.Count > 0);
            }

            D3D12_RESOURCE_ALLOCATION_INFO1 info2;

            auto info = native_device->GetResourceAllocationInfo2(0, 1, &native_desc, &info2);
            if (info.SizeInBytes == std::numeric_limits<uint64_t>::max())
            {
                native_desc.Alignment = 0;
                info = native_device->GetResourceAllocationInfo2(0, 1, &native_desc, &info2);
            }
            ASSERT(info.SizeInBytes != std::numeric_limits<uint64_t>::max());

            native_desc.Alignment = info.Alignment;

            ResourceAllocationInfo result;

            result.size = info.SizeInBytes;
            result.alignment = info.Alignment;
            result.flags = HeapFlags::NONE;

            if (native_desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
            {
                result.flags |= HeapFlags::BUFFERS_ONLY;
            }
            else if (native_desc.Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET |
                     D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL))
            {
                result.flags |= HeapFlags::RTDS_ONLY;
            }
            else
            {
                result.flags |= HeapFlags::TEXTURES_ONLY;
            }
            if constexpr (Debug::check_errors)
                TEST(*this, native_device->GetDeviceRemovedReason());

            alloc_info[desc] = result;
            ASSERT(result.size != std::numeric_limits<uint64_t>::max());
            return result;
        }
    }
}