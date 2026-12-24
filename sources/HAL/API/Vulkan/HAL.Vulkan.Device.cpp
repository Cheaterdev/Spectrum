module HAL:Device;

import :Debug;
import :Utils;
import :Impl;    // get_vk_instance()
import :Sampler;
import :HeapAllocators;

import stl.core;
import vulkan;
import Core;

namespace
{
    // Set once the device exists; check_device_lost() can be reached from any
    // thread that submits or waits, without a Device reference.
    VkDevice                    fault_device      = VK_NULL_HANDLE;
    PFN_vkGetDeviceFaultInfoEXT fn_get_fault_info = nullptr;
    std::atomic_bool            fault_reported    = false;
    PFN_vkGetQueueCheckpointDataNV fn_get_checkpoints = nullptr;

    struct TrackedBuffer
    {
        uint64_t    address = 0;
        uint64_t    size    = 0;
        bool        sparse  = false;
        std::string name;
    };

    // Kept for writes through a stale address: a buffer freed while the GPU still uses it.
    constexpr size_t freed_history = 1024;

    std::mutex                                       buffers_mutex;
    std::unordered_map<const void*, TrackedBuffer>   live_buffers;
    std::deque<TrackedBuffer>                        freed_buffers;

    std::mutex                                        checkpoint_mutex;
    std::vector<std::pair<VkQueue, std::string>>      checkpoint_queues;
    std::deque<std::string>                           checkpoint_labels;   // id -> label; never shrinks
    std::unordered_map<std::string, uintptr_t>        checkpoint_ids;

    std::string hex(uint64_t v)
    {
        std::ostringstream s;
        s << "0x" << std::hex << v;
        return s.str();
    }

    std::string describe(const TrackedBuffer& b)
    {
        return "'" + (b.name.empty() ? std::string("<unnamed>") : b.name) + "' [" + hex(b.address) + ", " +
               hex(b.address + b.size) + ") size " + std::to_string(b.size) + (b.sparse ? ", sparse" : "");
    }

    // [begin, end) is the fault's address range (reportedAddress at addressPrecision).
    void log_fault_buffers(uint64_t begin, uint64_t end)
    {
        std::lock_guard g(buffers_mutex);
        bool found = false;
        const TrackedBuffer* below = nullptr;
        uint64_t lowest = ~0ull;
        for (auto& [owner, b] : live_buffers)
        {
            if (b.address == 0) continue;
            lowest = std::min(lowest, b.address);
            if (b.address < end && b.address + b.size > begin)
            {
                found = true;
                Log::get() << Log::level_error << "[Vulkan]     in live buffer " << describe(b) << ", offset "
                           << hex(begin > b.address ? begin - b.address : 0) << Log::endl;
            }
            else if (b.address + b.size <= begin && (!below || b.address + b.size > below->address + below->size))
                below = &b;
        }
        for (auto& b : freed_buffers)
            if (b.address < end && b.address + b.size > begin)
                Log::get() << Log::level_error << "[Vulkan]     in recently freed buffer " << describe(b) << ", offset "
                           << hex(begin > b.address ? begin - b.address : 0) << Log::endl;
        if (found)
            return;

        Log::get() << Log::level_error << "[Vulkan]     no live buffer contains this address" << Log::endl;
        if (below)
            Log::get() << Log::level_error << "[Vulkan]     nearest live buffer below: " << describe(*below) << ", "
                       << hex(begin - (below->address + below->size)) << " bytes past its end" << Log::endl;
        if (begin < lowest)
            Log::get() << Log::level_error << "[Vulkan]     the address is below every live buffer (lowest " << hex(lowest)
                       << "): it may be an offset of " << hex(begin) << " from a null (0) base address" << Log::endl;
    }

    void log_checkpoints()
    {
        if (!fn_get_checkpoints)
        {
            Log::get() << Log::level_error << "[Vulkan] no diagnostic checkpoints (VK_NV_device_diagnostic_checkpoints unavailable)" << Log::endl;
            return;
        }
        std::lock_guard g(checkpoint_mutex);
        for (auto& [queue, name] : checkpoint_queues)
        {
            uint32_t count = 0;
            fn_get_checkpoints(queue, &count, nullptr);
            std::vector<VkCheckpointDataNV> data(count, VkCheckpointDataNV{ VK_STRUCTURE_TYPE_CHECKPOINT_DATA_NV });
            fn_get_checkpoints(queue, &count, data.data());
            Log::get() << Log::level_error << "[Vulkan] last checkpoints on queue " << name << ": " << count << Log::endl;
            for (uint32_t i = 0; i < count; i++)
            {
                const auto value = reinterpret_cast<uintptr_t>(data[i].pCheckpointMarker);
                const uintptr_t id = (value >> 1) - 1;
                const std::string label = value >= 2 && id < checkpoint_labels.size()
                    ? std::string((value & 1) ? "end " : "begin ") + "'" + checkpoint_labels[id] + "'"
                    : "marker " + hex(value);
                // magic_enum cannot name these: the flag values lie outside its enum range.
                const std::string stage = data[i].stage == VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT    ? "top of pipe"
                                        : data[i].stage == VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT ? "bottom of pipe"
                                        : "stage " + hex(data[i].stage);
                Log::get() << Log::level_error << "[Vulkan]   " << stage << ": " << label << Log::endl;
            }
        }
    }

    void log_device_fault(const char* where)
    {
        Log::get() << Log::level_error << "[Vulkan] VK_ERROR_DEVICE_LOST detected at " << where << Log::endl;
        if (!fn_get_fault_info || fault_device == VK_NULL_HANDLE)
        {
            Log::get() << Log::level_error << "[Vulkan] no VK_EXT_device_fault report available" << Log::endl;
            return;
        }

        VkDeviceFaultCountsEXT counts{ VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT };
        if (fn_get_fault_info(fault_device, &counts, nullptr) != VK_SUCCESS)
        {
            Log::get() << Log::level_error << "[Vulkan] vkGetDeviceFaultInfoEXT (counts) failed" << Log::endl;
            return;
        }

        std::vector<VkDeviceFaultAddressInfoEXT> addresses(counts.addressInfoCount);
        std::vector<VkDeviceFaultVendorInfoEXT>  vendors(counts.vendorInfoCount);
        counts.vendorBinarySize = 0;   // the vendor crash-dump blob isn't decoded here

        VkDeviceFaultInfoEXT info{ VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT };
        info.pAddressInfos = addresses.data();
        info.pVendorInfos  = vendors.data();
        VkResult r = fn_get_fault_info(fault_device, &counts, &info);
        if (r != VK_SUCCESS && r != VK_INCOMPLETE)
        {
            Log::get() << Log::level_error << "[Vulkan] vkGetDeviceFaultInfoEXT failed: " << static_cast<int>(r) << Log::endl;
            return;
        }

        Log::get() << Log::level_error << "[Vulkan] device fault: " << info.description
                   << " (" << addresses.size() << " addresses, " << vendors.size() << " vendor records)" << Log::endl;
        for (auto& a : addresses)
        {
            // The fault lies within reportedAddress rounded down/up to addressPrecision.
            const uint64_t mask = a.addressPrecision ? ~(a.addressPrecision - 1) : ~0ull;
            Log::get() << Log::level_error << "[Vulkan]   " << std::string(magic_enum::enum_name(a.addressType))
                       << " address 0x" << std::hex << a.reportedAddress
                       << " (range 0x" << (a.reportedAddress & mask) << " +0x" << a.addressPrecision << ")"
                       << std::dec << Log::endl;
            if (a.addressType != VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_UNKNOWN_EXT &&
                a.addressType != VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_INVALID_EXT &&
                a.addressType != VK_DEVICE_FAULT_ADDRESS_TYPE_INSTRUCTION_POINTER_FAULT_EXT)
            {
                const uint64_t begin = a.reportedAddress & mask;
                log_fault_buffers(begin, begin + std::max<uint64_t>(a.addressPrecision, 1));
            }
        }
        for (auto& v : vendors)
            Log::get() << Log::level_error << "[Vulkan]   vendor: " << v.description
                       << " code 0x" << std::hex << v.vendorFaultCode
                       << " data 0x" << v.vendorFaultData << std::dec << Log::endl;
    }
}

namespace HAL::API
{
    bool check_device_lost(VkResult result, const char* where)
    {
        if (result != VK_ERROR_DEVICE_LOST) return false;
        if (!fault_reported.exchange(true))
        {
            log_device_fault(where);
            log_checkpoints();
        }
        return true;
    }

    void track_buffer_address(const void* owner, uint64_t address, uint64_t size, bool sparse, std::string_view name)
    {
        std::lock_guard g(buffers_mutex);
        live_buffers.insert_or_assign(owner, TrackedBuffer{ address, size, sparse, std::string(name) });
    }

    void name_buffer_address(const void* owner, std::string_view name)
    {
        std::lock_guard g(buffers_mutex);
        if (auto it = live_buffers.find(owner); it != live_buffers.end())
            it->second.name = name;
    }

    void untrack_buffer_address(const void* owner)
    {
        std::lock_guard g(buffers_mutex);
        auto it = live_buffers.find(owner);
        if (it == live_buffers.end())
            return;
        freed_buffers.push_back(std::move(it->second));
        if (freed_buffers.size() > freed_history)
            freed_buffers.pop_front();
        live_buffers.erase(it);
    }

    void track_checkpoint_queue(VkQueue queue, std::string_view name)
    {
        std::lock_guard g(checkpoint_mutex);
        for (auto& [q, n] : checkpoint_queues)
            if (q == queue)
            {
                n += "/" + std::string(name);
                return;
            }
        checkpoint_queues.emplace_back(queue, std::string(name));
    }

    const void* checkpoint_marker(const std::string& label)
    {
        std::lock_guard g(checkpoint_mutex);
        auto [it, added] = checkpoint_ids.try_emplace(label, checkpoint_labels.size());
        if (added)
            checkpoint_labels.push_back(label);
        return reinterpret_cast<const void*>((it->second + 1) << 1);
    }

    // Becomes true at the first VK_ERROR_DEVICE_LOST any submit or wait saw.
    bool Device::is_lost() const
    {
        return fault_reported.load();
    }
}

// Vulkan native implementation of HAL::Device.
// Mirrors the partition layout of D3D12/HAL.D3D12.Device.cpp.

namespace HAL
{
    // ---- Common HAL::Device methods ----------------------------------------

    TextureFootprint Device::get_texture_layout(const ResourceDesc& rdesc, uint sub_resource)
    {
        auto& desc = rdesc.as_texture();
        // Use the actual mip level's dimensions (and depth for 3D) — NOT mip 0.
        // The previous version always returned the mip-0 layout, which corrupted
        // readback (and thus the texture cache) for multi-mip and volume textures.
        const uint mip = desc.get_mip(sub_resource);
        const uint w = std::max(1u, desc.dimensions.x >> mip);
        const uint h = desc.is_1d() ? 1u : std::max(1u, desc.dimensions.y >> mip);
        const uint d = desc.is_3d() ? std::max(1u, desc.dimensions.z >> mip) : 1u;
        auto info = desc.format.surface_info({ w, h });
        const uint64 size = static_cast<uint64>(info.num_bytes) * d;
        return {
            size, info.num_rows, info.row_bytes,
            static_cast<uint>(info.num_bytes), 256u, desc.format
        };
    }

    TextureRangeLayout Device::get_texture_range_layout(const ResourceDesc& rdesc, uint first_subresource, uint count)
    {
        // The D3D12 footprints, not this backend's tight copy rows: the layout is the file format (see TextureRangeLayout).
        return copyable_footprints(rdesc.as_texture(), first_subresource, count);
    }

    TextureFootprint Device::get_texture_layout(const ResourceDesc& rdesc, uint sub_resource, ivec3 box)
    {
        auto& desc = rdesc.as_texture();
        auto info = desc.format.surface_info({ (uint)box.x, (uint)box.y });
        uint64 res_stride = math::align_up((uint64)info.row_bytes, 256ull);
        uint64 size = res_stride * info.num_rows * box.z;
        return {
            size, info.num_rows, static_cast<uint>(res_stride),
            static_cast<uint>(res_stride * info.num_rows), 512u, desc.format
        };
    }

    std::vector<std::byte> Device::compress(std::span<std::byte> source)
    {
        std::vector<std::byte> dest;
        dest.assign(source.data(), source.data() + source.size());
        return dest;
    }

    HAL::DeviceProperties Device::probe(HAL::Adapter::ptr adapter)
    {
        HAL::DeviceProperties props;

        VkPhysicalDevice vk_physical = adapter ? adapter->get_vk_physical() : VK_NULL_HANDLE;
        if (vk_physical == VK_NULL_HANDLE)
            return props;

        VkPhysicalDeviceProperties2 phys_props{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
        vkGetPhysicalDeviceProperties2(vk_physical, &phys_props);
        props.name = phys_props.properties.deviceName;
        props.min_storage_buffer_offset_alignment =
            static_cast<uint32_t>(phys_props.properties.limits.minStorageBufferOffsetAlignment);

        uint32_t avail_count = 0;
        vkEnumerateDeviceExtensionProperties(vk_physical, nullptr, &avail_count, nullptr);
        std::vector<VkExtensionProperties> avail_exts(avail_count);
        vkEnumerateDeviceExtensionProperties(vk_physical, nullptr, &avail_count, avail_exts.data());

        auto has_ext = [&](const char* name) {
            for (auto& ext : avail_exts)
                if (strcmp(ext.extensionName, name) == 0) return true;
            return false;
        };

        props.mesh_shader   = has_ext(VK_EXT_MESH_SHADER_EXTENSION_NAME);
        props.full_bindless = has_ext(VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME);
        props.rtx           = false;

        return props;
    }

    // ---- HAL::API::Device --------------------------------------------------

    namespace API
    {
        void Device::queue_initial_transition(VkImage image, VkImageLayout layout, VkImageAspectFlags aspect)
        {
            if (image == VK_NULL_HANDLE || layout == VK_IMAGE_LAYOUT_UNDEFINED) return;

            VkImageMemoryBarrier2 b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
            b.srcStageMask     = VK_PIPELINE_STAGE_2_NONE;
            b.srcAccessMask    = 0;
            b.dstStageMask     = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            b.dstAccessMask    = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            b.oldLayout        = VK_IMAGE_LAYOUT_UNDEFINED;
            b.newLayout        = layout;
            b.image            = image;
            b.subresourceRange = { aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS };

            std::lock_guard lock(pending_init_mutex);
            pending_init_barriers.push_back(b);
        }

        void Device::cancel_pending_init_transition(VkImage image)
        {
            if (image == VK_NULL_HANDLE) return;
            std::lock_guard lock(pending_init_mutex);
            auto& v = pending_init_barriers;
            v.erase(std::remove_if(v.begin(), v.end(),
                [image](const VkImageMemoryBarrier2& b) { return b.image == image; }),
                v.end());
        }

        std::vector<VkImageMemoryBarrier2> Device::take_pending_init_transitions()
        {
            std::lock_guard lock(pending_init_mutex);
            return std::move(pending_init_barriers);
        }

        void Device::init(DeviceDesc& device_desc)
        {
            auto self = static_cast<HAL::Device*>(this);
            self->adapter = device_desc.adapter;
            vk_instance = HAL::get_vk_instance();
            vk_physical = device_desc.adapter ? device_desc.adapter->get_vk_physical() : VK_NULL_HANDLE;

            if (vk_physical == VK_NULL_HANDLE) return;

            // ---- Queue families --------------------------------------------
            uint32_t qf_count = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(vk_physical, &qf_count, nullptr);
            std::vector<VkQueueFamilyProperties> qf_props(qf_count);
            vkGetPhysicalDeviceQueueFamilyProperties(vk_physical, &qf_count, qf_props.data());

            constexpr uint32_t invalid_family = std::numeric_limits<uint32_t>::max();
            uint32_t graphics_family = invalid_family;
            uint32_t compute_family  = invalid_family;
            uint32_t transfer_family = invalid_family;

            for (uint32_t i = 0; i < qf_count; ++i)
            {
                if (graphics_family == invalid_family &&
                    (qf_props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))
                    graphics_family = i;

                if (compute_family == invalid_family &&
                    (qf_props[i].queueFlags & VK_QUEUE_COMPUTE_BIT) &&
                    !(qf_props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))
                    compute_family = i;

                if (transfer_family == invalid_family &&
                    (qf_props[i].queueFlags & VK_QUEUE_TRANSFER_BIT) &&
                    !(qf_props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
                    !(qf_props[i].queueFlags & VK_QUEUE_COMPUTE_BIT))
                    transfer_family = i;
            }
            // Fall back to graphics queue if dedicated queues not found
            if (compute_family  == invalid_family) compute_family  = graphics_family;
            if (transfer_family == invalid_family) transfer_family = graphics_family;

            // Store for Queue::construct() and CommandAllocator, indexed by
            // HAL::CommandListType. The async compute queues (COMPUTE2/3) take
            // further queues of the compute family.
            const uint32_t type_families[queue_type_count] = {
                graphics_family,   // DIRECT
                compute_family,    // COMPUTE
                transfer_family,   // COPY
                compute_family,    // COMPUTE2
                compute_family,    // COMPUTE3
            };

            std::map<uint32_t, uint32_t> family_queue_count;
            for (uint32_t t = 0; t < queue_type_count; ++t)
            {
                const uint32_t family = type_families[t];
                uint32_t& used        = family_queue_count[family];

                queue_families[t] = family;
                queue_indices[t]  = used < qf_props[family].queueCount ? used++ : used - 1;
                queue_sparse[t]   = (qf_props[family].queueFlags & VK_QUEUE_SPARSE_BINDING_BIT) != 0;

                for (uint32_t other = 0; other < t; ++other)
                    if (queue_families[other] == family && queue_indices[other] == queue_indices[t])
                    {
                        queue_mutex_slot[t] = queue_mutex_slot[other];
                        break;
                    }
            }

            // ---- Queue create infos ----------------------------------------
            const std::vector<float> priorities(queue_type_count, 1.0f);
            std::vector<VkDeviceQueueCreateInfo> queue_infos;
            for (auto [family, count] : family_queue_count)
            {
                VkDeviceQueueCreateInfo qi{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
                qi.queueFamilyIndex = family;
                qi.queueCount       = count;
                qi.pQueuePriorities = priorities.data();
                queue_infos.push_back(qi);
            }

            // ---- Extensions: only request what the device actually supports ----
            // Many of these are promoted to Vulkan 1.2/1.3 core.  Some drivers
            // reject listing already-core extensions in ppEnabledExtensionNames,
            // so we filter against the device's reported extension list first.
            const char* wanted_extensions[] = {
                VK_KHR_SWAPCHAIN_EXTENSION_NAME,
                VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME,
                VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME,
                VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME,
                VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME,
                VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME,
                VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME,
                // Required: DXC maps every ResourceDescriptorHeap[i] access, whatever
                // its type, onto one binding -- only a mutable binding can hold that.
                VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME,
                // Optional: VK_FORMAT_A8_UNORM (glyph atlases).
                VK_KHR_MAINTENANCE_5_EXTENSION_NAME,
                // Optional: allows vkCmdCopyImage between depth (D32) and color (R32)
                // images — needed to build the color Hi-Z pyramid from the depth GBuffer.
                VK_KHR_MAINTENANCE_8_EXTENSION_NAME,
                // Optional: faulting addresses/vendor info after VK_ERROR_DEVICE_LOST.
                VK_EXT_DEVICE_FAULT_EXTENSION_NAME,
                // Optional: the last debug labels each queue reached, after VK_ERROR_DEVICE_LOST.
                VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME,
                // Optional: acceleration structures + inline ray queries (ray_query).
                VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
                VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,   // required by acceleration_structure
                VK_KHR_RAY_QUERY_EXTENSION_NAME,
                // Optional: ray tracing pipelines (rtx).
                VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME,
                // Optional: vkCmdTraceRaysIndirect2KHR (D3D12 ExecuteIndirect DISPATCH_RAYS).
                VK_KHR_RAY_TRACING_MAINTENANCE_1_EXTENSION_NAME,
                // nullDescriptor: D3D12-style null views for unbound slots.
                VK_EXT_ROBUSTNESS_2_EXTENSION_NAME,
                // Required by DXC SPIRV for 'discard' in pixel shaders.
                VK_EXT_SHADER_DEMOTE_TO_HELPER_INVOCATION_EXTENSION_NAME,
                // Optional: ddx/ddy in compute shaders.
                VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME,
                // Optional: mesh/task shaders.
                VK_EXT_MESH_SHADER_EXTENSION_NAME,
                // Optional: D3D12 ConservativeRaster (VSMDepthDrawConservative).
                VK_EXT_CONSERVATIVE_RASTERIZATION_EXTENSION_NAME,
            };

            uint32_t avail_count = 0;
            vkEnumerateDeviceExtensionProperties(vk_physical, nullptr, &avail_count, nullptr);
            std::vector<VkExtensionProperties> avail_exts(avail_count);
            vkEnumerateDeviceExtensionProperties(vk_physical, nullptr, &avail_count, avail_exts.data());

            std::vector<const char*> device_extensions;
            for (auto wanted : wanted_extensions)
            {
                for (auto& ext : avail_exts)
                    if (strcmp(ext.extensionName, wanted) == 0)
                    { device_extensions.push_back(wanted); break; }
            }

            auto has_ext = [&](const char* name) {
                return std::any_of(device_extensions.begin(), device_extensions.end(),
                    [name](const char* e) { return strcmp(e, name) == 0; });
            };
            const bool has_mesh_shader    = has_ext(VK_EXT_MESH_SHADER_EXTENSION_NAME);
            const bool has_cs_derivatives = has_ext(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME);
            const bool has_maintenance8   = has_ext(VK_KHR_MAINTENANCE_8_EXTENSION_NAME);

            if (!has_ext(VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME))
            {
                Log::get().crash_error(
                    "[Vulkan] VK_EXT_mutable_descriptor_type is required but not supported "
                    "by this GPU/driver.");
                return;
            }

            // ---- Feature chain ----------------------------------------------
            // vkGetPhysicalDeviceFeatures2 below overwrites every struct in this
            // chain with what the device supports, and that same chain is what
            // vkCreateDevice enables -- so everything supported gets enabled and
            // the required features are checked after the query.
            // All Vulkan 1.2 promoted features must live in a single
            // VkPhysicalDeviceVulkan12Features — the individual VkPhysicalDevice*Features
            // structs for these cannot coexist with it in the same pNext chain.
            // shaderDrawParameters: DrawIndex, how indirect mesh draws find their
            // DrawMeshCommand (draw_data.hlsl).
            VkPhysicalDeviceVulkan11Features vk11_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES };

            VkPhysicalDeviceVulkan12Features vk12_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
            vk12_features.pNext = &vk11_features;

            VkPhysicalDeviceSynchronization2Features sync2_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES };
            sync2_features.synchronization2 = VK_TRUE;
            sync2_features.pNext = &vk12_features;

            VkPhysicalDeviceDynamicRenderingFeatures dr_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES };
            dr_features.dynamicRendering = VK_TRUE;
            dr_features.pNext = &sync2_features;

            VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT mutable_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT };
            mutable_features.pNext = &dr_features;

            // DemoteToHelperInvocation: 'discard' in pixel shaders uses this capability.
            VkPhysicalDeviceShaderDemoteToHelperInvocationFeatures demote_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DEMOTE_TO_HELPER_INVOCATION_FEATURES };
            demote_features.pNext = &mutable_features;

            // extendedDynamicState: required for vkCmdSetPrimitiveTopology (used by
            // set_topology / reapply_draw_state).
            VkPhysicalDeviceExtendedDynamicStateFeaturesEXT eds_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT };
            eds_features.extendedDynamicState = VK_TRUE;
            eds_features.pNext = &demote_features;

            // Optional feature structs — only inserted into the chain if the
            // extension is present.  Including structs for absent extensions in
            // vkCreateDevice's pNext may trigger VK_ERROR_EXTENSION_NOT_PRESENT.
            VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR cs_deriv_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR };
            cs_deriv_features.computeDerivativeGroupQuads  = VK_TRUE;
            cs_deriv_features.computeDerivativeGroupLinear = VK_TRUE;

            VkPhysicalDeviceMeshShaderFeaturesEXT mesh_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT };
            mesh_features.meshShader = VK_TRUE;
            mesh_features.taskShader = VK_TRUE;

            // maintenance8: depth<->color image copies (build color Hi-Z from depth GBuffer).
            VkPhysicalDeviceMaintenance8FeaturesKHR maint8_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_8_FEATURES_KHR };
            maint8_features.maintenance8 = VK_TRUE;

            VkPhysicalDeviceMaintenance5Features maint5_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES };

            void* feature_head = &eds_features;
            if (has_ext(VK_KHR_MAINTENANCE_5_EXTENSION_NAME)) {
                maint5_features.pNext = feature_head;
                feature_head = &maint5_features;
            }
            if (has_cs_derivatives) {
                cs_deriv_features.pNext = feature_head;
                feature_head = &cs_deriv_features;
            }
            if (has_mesh_shader) {
                mesh_features.pNext = feature_head;
                feature_head = &mesh_features;
            }
            VkPhysicalDeviceFaultFeaturesEXT fault_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT };
            const bool has_device_fault = has_ext(VK_EXT_DEVICE_FAULT_EXTENSION_NAME);
            if (has_device_fault) {
                fault_features.pNext = feature_head;
                feature_head = &fault_features;
            }
            VkPhysicalDeviceRobustness2FeaturesEXT robustness2_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT };
            const bool has_robustness2 = has_ext(VK_EXT_ROBUSTNESS_2_EXTENSION_NAME);
            if (has_robustness2) {
                robustness2_features.pNext = feature_head;
                feature_head = &robustness2_features;
            }

            if (has_maintenance8) {
                maint8_features.pNext = feature_head;
                feature_head = &maint8_features;
            }

            VkPhysicalDeviceAccelerationStructureFeaturesKHR as_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
            VkPhysicalDeviceRayQueryFeaturesKHR ray_query_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
            const bool has_ray_query_exts = has_ext(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME)
                && has_ext(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME) && has_ext(VK_KHR_RAY_QUERY_EXTENSION_NAME);
            if (has_ray_query_exts) {
                as_features.pNext = feature_head;
                ray_query_features.pNext = &as_features;
                feature_head = &ray_query_features;
            }
            VkPhysicalDeviceRayTracingPipelineFeaturesKHR rt_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR };
            const bool has_rt_pipeline_ext = has_ray_query_exts && has_ext(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME);
            if (has_rt_pipeline_ext) {
                rt_features.pNext = feature_head;
                feature_head = &rt_features;
            }
            VkPhysicalDeviceRayTracingMaintenance1FeaturesKHR rt_maint1_features{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_MAINTENANCE_1_FEATURES_KHR };
            const bool has_rt_maint1_ext = has_rt_pipeline_ext && has_ext(VK_KHR_RAY_TRACING_MAINTENANCE_1_EXTENSION_NAME);
            if (has_rt_maint1_ext) {
                rt_maint1_features.pNext = feature_head;
                feature_head = &rt_maint1_features;
            }

            VkPhysicalDeviceFeatures2 features2{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
            features2.pNext = feature_head;
            vkGetPhysicalDeviceFeatures2(vk_physical, &features2);

            // Their parent features (multiview, primitiveFragmentShadingRate) are not
            // in the chain, and enabling a dependent feature without its parent is invalid.
            mesh_features.multiviewMeshShader                    = VK_FALSE;
            mesh_features.primitiveFragmentShadingRateMeshShader = VK_FALSE;

            // Only nullDescriptor is wanted from robustness2; robust buffer/image
            // access would add bounds checks to every access.
            robustness2_features.robustBufferAccess2 = VK_FALSE;
            robustness2_features.robustImageAccess2  = VK_FALSE;

            // Only device-side builds are used: capture/replay and host or
            // indirect builds stay off.
            as_features.accelerationStructureCaptureReplay    = VK_FALSE;
            as_features.accelerationStructureIndirectBuild    = VK_FALSE;
            as_features.accelerationStructureHostCommands     = VK_FALSE;
            const bool ray_query_ok = has_ray_query_exts
                && as_features.accelerationStructure && ray_query_features.rayQuery
                && as_features.descriptorBindingAccelerationStructureUpdateAfterBind   // the bindless heap is update-after-bind
                && vk12_features.bufferDeviceAddress;
            if (has_ray_query_exts && !ray_query_ok)
            {
                // Present but unusable: don't enable half of it.
                as_features.accelerationStructure = VK_FALSE;
                ray_query_features.rayQuery       = VK_FALSE;
            }
            // Pipelines build on the acceleration structures; capture/replay of
            // group handles stays off.
            rt_features.rayTracingPipelineShaderGroupHandleCaptureReplay      = VK_FALSE;
            rt_features.rayTracingPipelineShaderGroupHandleCaptureReplayMixed = VK_FALSE;
            const bool rt_pipeline_features_ok = ray_query_ok && has_rt_pipeline_ext && rt_features.rayTracingPipeline;
            if (has_rt_pipeline_ext && !rt_pipeline_features_ok)
                rt_features.rayTracingPipeline = VK_FALSE;
            const bool trace_rays_indirect_ok = rt_pipeline_features_ok && has_rt_maint1_ext
                && rt_maint1_features.rayTracingPipelineTraceRaysIndirect2;
            if (!rt_pipeline_features_ok)
            {
                rt_maint1_features.rayTracingMaintenance1               = VK_FALSE;
                rt_maint1_features.rayTracingPipelineTraceRaysIndirect2 = VK_FALSE;
            }
            null_descriptor = has_robustness2 && robustness2_features.nullDescriptor;
            conservative_raster = has_ext(VK_EXT_CONSERVATIVE_RASTERIZATION_EXTENSION_NAME);
            if (!null_descriptor)
                Log::get() << Log::level_warning << "[Vulkan] nullDescriptor unsupported: unbound descriptor "
                              "slots stay unwritten (reading them is undefined)" << Log::endl;

            {
                const std::pair<VkBool32, const char*> required[] = {
                    { mutable_features.mutableDescriptorType,                       "mutableDescriptorType" },
                    { vk12_features.runtimeDescriptorArray,                         "runtimeDescriptorArray" },
                    { vk12_features.descriptorBindingPartiallyBound,                "descriptorBindingPartiallyBound" },
                    { vk12_features.descriptorBindingSampledImageUpdateAfterBind,   "descriptorBindingSampledImageUpdateAfterBind" },
                    { vk12_features.descriptorBindingStorageImageUpdateAfterBind,   "descriptorBindingStorageImageUpdateAfterBind" },
                    { vk12_features.descriptorBindingStorageBufferUpdateAfterBind,  "descriptorBindingStorageBufferUpdateAfterBind" },
                    { vk12_features.descriptorBindingUniformBufferUpdateAfterBind,  "descriptorBindingUniformBufferUpdateAfterBind" },
                    { vk12_features.shaderSampledImageArrayNonUniformIndexing,      "shaderSampledImageArrayNonUniformIndexing" },
                    { vk12_features.shaderStorageImageArrayNonUniformIndexing,      "shaderStorageImageArrayNonUniformIndexing" },
                    { vk12_features.shaderStorageBufferArrayNonUniformIndexing,     "shaderStorageBufferArrayNonUniformIndexing" },
                    { vk12_features.shaderUniformBufferArrayNonUniformIndexing,     "shaderUniformBufferArrayNonUniformIndexing" },
                    { vk11_features.shaderDrawParameters,                           "shaderDrawParameters" },
                    // Reserved resources (virtual GPU buffers, the VSM atlas) are sparse.
                    { features2.features.sparseBinding,                             "sparseBinding" },
                    { features2.features.sparseResidencyBuffer,                     "sparseResidencyBuffer" },
                    { features2.features.sparseResidencyImage2D,                    "sparseResidencyImage2D" },
                };
                for (auto& [supported, name] : required)
                    if (!supported)
                    {
                        Log::get().crash_error(std::string("[Vulkan] required feature not supported: ") + name);
                        return;
                    }
            }

            // ---- Create logical device --------------------------------------
            VkDeviceCreateInfo device_ci{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
            device_ci.queueCreateInfoCount    = static_cast<uint32_t>(queue_infos.size());
            device_ci.pQueueCreateInfos       = queue_infos.data();
            device_ci.enabledExtensionCount   = static_cast<uint32_t>(device_extensions.size());
            device_ci.ppEnabledExtensionNames = device_extensions.data();
            device_ci.pNext                   = &features2;

            VkResult result = vkCreateDevice(vk_physical, &device_ci, nullptr, &vk_device);
            if (result != VK_SUCCESS)
            {
                Log::get().crash_error(
                    std::string("vkCreateDevice failed, VkResult=") + std::to_string(static_cast<int>(result)));
                return;
            }

            {
                VkFormatProperties fp{};
                vkGetPhysicalDeviceFormatProperties(vk_physical, VK_FORMAT_D24_UNORM_S8_UINT, &fp);
                const bool d24s8 = fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
                set_d24s8_supported(d24s8);
                if (!d24s8)
                    Log::get() << "[Vulkan] D24_UNORM_S8_UINT unsupported: using D32_SFLOAT_S8_UINT" << Log::endl;
            }

            fault_device = vk_device;
            if (has_device_fault && fault_features.deviceFault)
                fn_get_fault_info = reinterpret_cast<PFN_vkGetDeviceFaultInfoEXT>(
                    vkGetDeviceProcAddr(vk_device, "vkGetDeviceFaultInfoEXT"));
            Log::get() << "[Vulkan] device fault reporting: " << (fn_get_fault_info ? "on" : "unavailable") << Log::endl;
            Log::get() << "[Vulkan] fault address -> buffer lookup: "
                       << (fn_get_fault_info ? "on (buffers by device address; images not covered)" : "unavailable (needs VK_EXT_device_fault)")
                       << Log::endl;

            {
                std::lock_guard g(checkpoint_mutex);
                checkpoint_queues.clear();   // a previous device's queues
            }
            fn_cmd_set_checkpoint = nullptr;
            fn_get_checkpoints    = nullptr;
            if (has_ext(VK_NV_DEVICE_DIAGNOSTIC_CHECKPOINTS_EXTENSION_NAME))
            {
                fn_cmd_set_checkpoint = reinterpret_cast<PFN_vkCmdSetCheckpointNV>(vkGetDeviceProcAddr(vk_device, "vkCmdSetCheckpointNV"));
                fn_get_checkpoints = reinterpret_cast<PFN_vkGetQueueCheckpointDataNV>(vkGetDeviceProcAddr(vk_device, "vkGetQueueCheckpointDataNV"));
                if (!fn_get_checkpoints)
                    fn_cmd_set_checkpoint = nullptr;
            }
            Log::get() << "[Vulkan] diagnostic checkpoints at debug labels: "
                       << (fn_cmd_set_checkpoint ? "on (VK_NV_device_diagnostic_checkpoints)" : "unavailable") << Log::endl;

            if (ray_query_ok)
            {
                auto load = [&](auto& fn, const char* name) {
                    fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(vkGetDeviceProcAddr(vk_device, name));
                };
                load(fn_get_as_build_sizes, "vkGetAccelerationStructureBuildSizesKHR");
                load(fn_create_as,          "vkCreateAccelerationStructureKHR");
                load(fn_destroy_as,         "vkDestroyAccelerationStructureKHR");
                load(fn_cmd_build_as,       "vkCmdBuildAccelerationStructuresKHR");
                load(fn_get_as_address,     "vkGetAccelerationStructureDeviceAddressKHR");
                mutable_resource_types.push_back(VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR);
                buffer_usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR
                              | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
            }
            if (rt_pipeline_features_ok)
            {
                auto load = [&](auto& fn, const char* name) {
                    fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(vkGetDeviceProcAddr(vk_device, name));
                };
                load(fn_create_rt_pipelines,  "vkCreateRayTracingPipelinesKHR");
                load(fn_get_rt_group_handles, "vkGetRayTracingShaderGroupHandlesKHR");
                load(fn_cmd_trace_rays,       "vkCmdTraceRaysKHR");
                if (trace_rays_indirect_ok)
                    load(fn_cmd_trace_rays_indirect2, "vkCmdTraceRaysIndirect2KHR");
                Log::get() << "[Vulkan] indirect ray dispatch: " << (fn_cmd_trace_rays_indirect2 ? "on" : "unavailable") << Log::endl;
                // Shader tables are read straight off buffers.
                buffer_usage |= VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR;
            }

            // ---- DeviceProperties -------------------------------------------
            VkPhysicalDeviceVulkan12Properties vk12_props{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES };
            VkPhysicalDeviceRayTracingPipelinePropertiesKHR rt_props{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR };
            VkPhysicalDeviceProperties2 props2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
            props2.pNext = &vk12_props;
            if (has_rt_pipeline_ext)
                vk12_props.pNext = &rt_props;
            vkGetPhysicalDeviceProperties2(vk_physical, &props2);

            auto& p = self->properties;
            p.name = props2.properties.deviceName;
            p.ray_query     = ray_query_ok && fn_get_as_build_sizes && fn_create_as && fn_destroy_as
                           && fn_cmd_build_as && fn_get_as_address;

            // The shader tables are laid out for D3D12 (RTX_sig.ixx): 32-byte
            // identifiers, records 32/64 bytes apart, table starts 64-aligned.
            // A device whose group handles or alignments differ can't use them.
            rt_max_recursion_depth = rt_props.maxRayRecursionDepth;
            const bool rt_layout_ok = rt_props.shaderGroupHandleSize == sizeof(HAL::ShaderIdentifier)
                && rt_props.shaderGroupBaseAlignment <= 64 && rt_props.shaderGroupHandleAlignment <= 32;
            p.rtx = p.ray_query && rt_pipeline_features_ok && rt_layout_ok
                 && fn_create_rt_pipelines && fn_get_rt_group_handles && fn_cmd_trace_rays;
            if (rt_pipeline_features_ok && !rt_layout_ok)
                Log::get() << Log::level_warning << "[Vulkan] ray tracing pipelines off: group handle size "
                           << rt_props.shaderGroupHandleSize << ", base alignment " << rt_props.shaderGroupBaseAlignment
                           << ", handle alignment " << rt_props.shaderGroupHandleAlignment << Log::endl;
            set_ray_tracing_pipeline_stage(p.rtx);
            p.mesh_shader   = has_mesh_shader && (mesh_features.meshShader == VK_TRUE);

            // D3D12 tiled-resource semantics the engine relies on: unmapped tiles
            // read 0 (voxel mip generation samples them), and tile shapes are the
            // standard 64 KB ones the tile grid math assumes.
            {
                const auto& sparse = props2.properties.sparseProperties;
                if (!sparse.residencyNonResidentStrict || !sparse.residencyStandard2DBlockShape)
                {
                    Log::get().crash_error("[Vulkan] sparse residency needs residencyNonResidentStrict and residencyStandard2DBlockShape");
                    return;
                }
                p.tiled_3d = features2.features.sparseResidencyImage3D && sparse.residencyStandard3DBlockShape;
            }
            p.min_storage_buffer_offset_alignment =
                static_cast<uint32_t>(props2.properties.limits.minStorageBufferOffsetAlignment);
            // full_bindless = true whenever the Vulkan device creates successfully.
            // The D3D12 version gates on shader model 6.6; on Vulkan, bindless is
            // always available once descriptor indexing features are enabled, so
            // we just require a working device.  This is what the common
            // Device::create_singleton() selection logic checks.
            p.full_bindless = true;

            // ---- VMA allocator ----------------------------------------------
            VmaAllocatorCreateInfo vma_info{};
            vma_info.physicalDevice   = vk_physical;
            vma_info.device           = vk_device;
            vma_info.instance         = vk_instance;
            vma_info.vulkanApiVersion = VK_API_VERSION_1_3;
            vma_info.flags            = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
            vmaCreateAllocator(&vma_info, &vma_allocator);

            // ---- Sparse memory types ----------------------------------------
            // Tile heaps are allocated before the resources they back exist, so
            // the memory type must suit every sparse resource kind up front:
            // intersect the requirements of one probe of each kind in use.
            {
                sparse_memory_type_bits = ~0u;
                auto merge = [&](const VkMemoryRequirements& req, const char* what) {
                    if (req.alignment != sparse_tile_size)
                        Log::get().crash_error(std::string("[Vulkan] sparse block size of ") + what + " is "
                            + std::to_string(req.alignment) + ", the tile grid assumes 64 KB");
                    sparse_memory_type_bits &= req.memoryTypeBits;

                };

                VkBufferCreateInfo bci{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
                bci.flags = VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT;
                bci.size  = sparse_tile_size;
                bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
                VkBuffer probe_buffer = VK_NULL_HANDLE;
                vkCreateBuffer(vk_device, &bci, nullptr, &probe_buffer);
                VkMemoryRequirements req{};
                vkGetBufferMemoryRequirements(vk_device, probe_buffer, &req);
                merge(req, "a buffer");
                vkDestroyBuffer(vk_device, probe_buffer, nullptr);

                auto probe_image = [&](VkImageType type, VkFormat format, VkImageUsageFlags usage, const char* what) {
                    VkImageCreateInfo ici{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
                    ici.flags       = VK_IMAGE_CREATE_SPARSE_BINDING_BIT | VK_IMAGE_CREATE_SPARSE_RESIDENCY_BIT;
                    ici.imageType   = type;
                    ici.format      = format;
                    ici.extent      = { 256, 256, type == VK_IMAGE_TYPE_3D ? 64u : 1u };
                    ici.mipLevels   = 1;
                    ici.arrayLayers = 1;
                    ici.samples     = VK_SAMPLE_COUNT_1_BIT;
                    ici.usage       = usage | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

                    uint32_t format_props = 0;
                    vkGetPhysicalDeviceSparseImageFormatProperties(vk_physical, format, type,
                        VK_SAMPLE_COUNT_1_BIT, ici.usage, VK_IMAGE_TILING_OPTIMAL, &format_props, nullptr);
                    VkImage image = VK_NULL_HANDLE;
                    if (!format_props || vkCreateImage(vk_device, &ici, nullptr, &image) != VK_SUCCESS)
                    {
                        Log::get() << Log::level_warning << "[Vulkan] sparse " << what << " unsupported" << Log::endl;
                        return false;
                    }
                    VkMemoryRequirements ireq{};
                    vkGetImageMemoryRequirements(vk_device, image, &ireq);
                    merge(ireq, what);
                    vkDestroyImage(vk_device, image, nullptr);
                    return true;
                };
                probe_image(VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_STORAGE_BIT, "2D color image");
                p.tiled_depth = probe_image(VK_IMAGE_TYPE_2D, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, "2D depth image");
                if (p.tiled_3d)
                    p.tiled_3d = probe_image(VK_IMAGE_TYPE_3D, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_STORAGE_BIT, "3D image");

                if (!sparse_memory_type_bits)
                {
                    // Adreno: sparse buffers and sparse images require different memory types, so no one tile
                    // heap can back every sparse kind. Heaps also carry the memory placed (non-sparse)
                    // resources are bound into, so fall back to a type every plain kind accepts and give up on
                    // sparse-bound (reserved) resources, which would need the tile heap.
                    Log::get() << Log::level_warning << "[Vulkan] no memory type accepts every sparse resource kind; "
                        "heaps use the placed-resource memory type, reserved (sparse) resources are unavailable" << Log::endl;

                    uint32_t plain_bits = ~0u;
                    VkBufferCreateInfo pbci{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
                    pbci.size  = sparse_tile_size;
                    pbci.usage = buffer_usage;
                    VkBuffer plain_buffer = VK_NULL_HANDLE;
                    vkCreateBuffer(vk_device, &pbci, nullptr, &plain_buffer);
                    VkMemoryRequirements preq{};
                    vkGetBufferMemoryRequirements(vk_device, plain_buffer, &preq);
                    plain_bits &= preq.memoryTypeBits;
                    vkDestroyBuffer(vk_device, plain_buffer, nullptr);

                    auto plain_image = [&](VkFormat format, VkImageUsageFlags usage) {
                        VkImageCreateInfo ici{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
                        ici.imageType   = VK_IMAGE_TYPE_2D;
                        ici.format      = format;
                        ici.extent      = { 256, 256, 1 };
                        ici.mipLevels   = 1;
                        ici.arrayLayers = 1;
                        ici.samples     = VK_SAMPLE_COUNT_1_BIT;
                        ici.usage       = usage | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
                        VkImage image = VK_NULL_HANDLE;
                        if (vkCreateImage(vk_device, &ici, nullptr, &image) != VK_SUCCESS)
                            return;
                        VkMemoryRequirements ireq{};
                        vkGetImageMemoryRequirements(vk_device, image, &ireq);
                        plain_bits &= ireq.memoryTypeBits;
                        vkDestroyImage(vk_device, image, nullptr);
                    };
                    plain_image(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_STORAGE_BIT);
                    plain_image(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);

                    Log::get() << Log::level_info << "[Vulkan] placed-resource memoryTypeBits 0x" << std::hex << plain_bits << std::dec << Log::endl;
                    if (!plain_bits)
                        Log::get().crash_error("[Vulkan] no memory type accepts every placed resource kind either");
                    sparse_memory_type_bits = plain_bits;
                }
            }

            // ---- VRAM info --------------------------------------------------
            VkPhysicalDeviceMemoryProperties mem_props{};
            vkGetPhysicalDeviceMemoryProperties(vk_physical, &mem_props);
            size_t vram = 0;
            for (uint32_t i = 0; i < mem_props.memoryHeapCount; ++i)
                if (mem_props.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                    vram += mem_props.memoryHeaps[i].size;

            // ---- Bindless descriptor layouts -------------------------------
            // Must match the DXC flags in HAL.Vulkan.ShaderReflection.cpp:
            //   set 0, binding 0        : ResourceDescriptorHeap -- MUTABLE[N]; every
            //                             CBV/SRV/UAV type aliases this one binding
            //   set 0, binding 2        : counter.var.ResourceDescriptorHeap -- the
            //                             Append/Consume counter of slot i is element i
            //   set 0, bindings 384..390: static samplers s0..s6 (s-shift 384)
            //   set 1, binding 0        : SamplerDescriptorHeap
            //   push constants          : one uint per SIG slot, offset = slot * 4
            {
                // DescriptorHeapFactory's shader-visible heap sizes; heaps clamp to
                // the capacities computed from them below.
                constexpr uint64_t requested_resources = 65536 * 8;
                constexpr uint64_t requested_samplers  = 2048;
                constexpr uint32_t smp_base            = 384;

                // A mutable descriptor counts against the limit of every type in its
                // list, and the counter binding adds another N storage buffers.
                const auto& L = vk12_props;
                uint64_t cap = requested_resources;
                for (uint64_t limit : {
                         uint64_t(L.maxDescriptorSetUpdateAfterBindSampledImages),
                         uint64_t(L.maxDescriptorSetUpdateAfterBindStorageImages),
                         uint64_t(L.maxDescriptorSetUpdateAfterBindUniformBuffers),
                         uint64_t(L.maxDescriptorSetUpdateAfterBindStorageBuffers) / 2,
                         uint64_t(L.maxPerStageDescriptorUpdateAfterBindSampledImages),
                         uint64_t(L.maxPerStageDescriptorUpdateAfterBindStorageImages),
                         uint64_t(L.maxPerStageDescriptorUpdateAfterBindUniformBuffers),
                         uint64_t(L.maxPerStageDescriptorUpdateAfterBindStorageBuffers) / 2,
                         uint64_t(L.maxPerStageUpdateAfterBindResources) / 5,
                         uint64_t(L.maxUpdateAfterBindDescriptorsInAllPools) / 2 })
                    cap = std::min(cap, limit);
                // Adreno: the Append/Consume counters are binding 2, behind the mutable resource array at binding 0.
                // At 524288 entries that array is large enough that binding 2 is out of the driver's reach: every
                // counter reads as unbound, so atomics return 0 and nothing counts (VSM's tile lists stayed empty).
                // 262144 works; both found with Core.Compute::AppendCounter.
                if (p.name.find("Adreno") != std::string::npos)
                    cap = std::min<uint64_t>(cap, 65536 * 4);
                resource_heap_capacity = static_cast<uint32_t>(cap);
                sampler_heap_capacity  = static_cast<uint32_t>(std::min<uint64_t>({ requested_samplers,
                    L.maxDescriptorSetUpdateAfterBindSamplers - num_inline_smp,
                    L.maxPerStageDescriptorUpdateAfterBindSamplers - num_inline_smp }));
                if (cap < requested_resources)
                    Log::get() << Log::level_warning << "[Vulkan] resource descriptor heap limited to "
                               << resource_heap_capacity << " of " << requested_resources << " by device limits" << Log::endl;

                // Static samplers, in Frame::FrameLayout order (register sN = binding
                // smp_base + N): linearWrap, pointClamp, linearClamp, anisoBorder,
                // pointBorder, vsmShadow (comparison), linearBorderBlack.
                const SamplerDesc* descs[num_inline_smp] = {
                    &Samplers::SamplerLinearWrapDesc,
                    &Samplers::SamplerPointClampDesc,
                    &Samplers::SamplerLinearClampDesc,
                    &Samplers::SamplerAnisoBorderDesc,
                    &Samplers::SamplerPointBorderDesc,
                    &Samplers::SamplerShadowComparisonDesc,
                    &Samplers::SamplerLinearBorderBlackDesc,
                };
                for (uint32_t i = 0; i < num_inline_smp; ++i)
                {
                    auto ci = to_native_sampler_ci(*descs[i]);
                    vkCreateSampler(vk_device, &ci, nullptr, &inline_samplers[i]);
                }

                constexpr VkDescriptorBindingFlags bindless_flags =
                    VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;

                // ---- Set 0 ----
                constexpr uint32_t set0_bindings = 2 + num_inline_smp;
                VkDescriptorSetLayoutBinding bindings[set0_bindings]{};
                VkDescriptorBindingFlags     flags[set0_bindings]{};
                VkMutableDescriptorTypeListEXT mutable_lists[set0_bindings]{};

                bindings[0] = { 0, VK_DESCRIPTOR_TYPE_MUTABLE_EXT, resource_heap_capacity, VK_SHADER_STAGE_ALL, nullptr };
                flags[0]    = bindless_flags;
                mutable_lists[0].descriptorTypeCount = static_cast<uint32_t>(mutable_resource_types.size());
                mutable_lists[0].pDescriptorTypes    = mutable_resource_types.data();

                bindings[1] = { 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, resource_heap_capacity, VK_SHADER_STAGE_ALL, nullptr };
                flags[1]    = bindless_flags;

                for (uint32_t i = 0; i < num_inline_smp; ++i)
                    bindings[2 + i] = { smp_base + i, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_ALL, &inline_samplers[i] };

                VkMutableDescriptorTypeCreateInfoEXT mutable_ci{ VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT };
                mutable_ci.mutableDescriptorTypeListCount = set0_bindings;
                mutable_ci.pMutableDescriptorTypeLists    = mutable_lists;

                VkDescriptorSetLayoutBindingFlagsCreateInfo flags_ci{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO };
                flags_ci.bindingCount  = set0_bindings;
                flags_ci.pBindingFlags = flags;
                flags_ci.pNext         = &mutable_ci;

                VkDescriptorSetLayoutCreateInfo set0_ci{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
                set0_ci.flags        = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
                set0_ci.bindingCount = set0_bindings;
                set0_ci.pBindings    = bindings;
                set0_ci.pNext        = &flags_ci;
                process_result(vkCreateDescriptorSetLayout(vk_device, &set0_ci, nullptr, &resource_set_layout), "resource set layout");

                // ---- Set 1 ----
                VkDescriptorSetLayoutBinding sampler_binding{ 0, VK_DESCRIPTOR_TYPE_SAMPLER, sampler_heap_capacity, VK_SHADER_STAGE_ALL, nullptr };
                VkDescriptorSetLayoutBindingFlagsCreateInfo sampler_flags_ci{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO };
                sampler_flags_ci.bindingCount  = 1;
                sampler_flags_ci.pBindingFlags = &bindless_flags;

                VkDescriptorSetLayoutCreateInfo set1_ci{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
                set1_ci.flags        = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
                set1_ci.bindingCount = 1;
                set1_ci.pBindings    = &sampler_binding;
                set1_ci.pNext        = &sampler_flags_ci;
                process_result(vkCreateDescriptorSetLayout(vk_device, &set1_ci, nullptr, &sampler_set_layout), "sampler set layout");

                // ---- Pipeline layout ----
                VkDescriptorSetLayout set_layouts[] = { resource_set_layout, sampler_set_layout };
                VkPushConstantRange push_range{ VK_SHADER_STAGE_ALL, 0, push_constant_size };

                VkPipelineLayoutCreateInfo pl_ci{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
                pl_ci.setLayoutCount         = static_cast<uint32_t>(std::size(set_layouts));
                pl_ci.pSetLayouts            = set_layouts;
                pl_ci.pushConstantRangeCount = 1;
                pl_ci.pPushConstantRanges    = &push_range;
                process_result(vkCreatePipelineLayout(vk_device, &pl_ci, nullptr, &pipeline_layout), "pipeline layout");

                Log::get() << "[Vulkan] bindless heap: " << resource_heap_capacity << " resources, "
                           << sampler_heap_capacity << " samplers" << Log::endl;
            }

            Log::get() << "Vulkan device: " << p.name.c_str()
                       << "  VRAM: " << (vram / 1024 / 1024) << " MB" << Log::endl;
        }

        Device::~Device()
        {
            if (fn_destroy_as)
                for (auto& [key, as] : acceleration_structures)
                    fn_destroy_as(vk_device, as, nullptr);
            if (pipeline_layout)     vkDestroyPipelineLayout(vk_device, pipeline_layout, nullptr);
            if (resource_set_layout) vkDestroyDescriptorSetLayout(vk_device, resource_set_layout, nullptr);
            if (sampler_set_layout)  vkDestroyDescriptorSetLayout(vk_device, sampler_set_layout, nullptr);
            for (VkSampler s : inline_samplers)
                if (s) vkDestroySampler(vk_device, s, nullptr);
            if (vma_allocator) vmaDestroyAllocator(vma_allocator);
            if (vk_device)     vkDestroyDevice(vk_device, nullptr);
            // Instance and debug messenger are owned by the static in HAL::init() /
            // HAL.Impl.cpp — do NOT destroy them here.
        }

        void Device::wait_device_idle()
        {
            if (!vk_device) return;

            // vkDeviceWaitIdle requires every VkQueue to be externally synchronized.
            std::array<std::unique_lock<std::mutex>, queue_type_count> locks;
            for (uint32_t i = 0; i < queue_type_count; ++i)
                if (queue_mutex_slot[i] == i)
                    locks[i] = std::unique_lock(queue_mutexes[i]);

            check_device_lost(vkDeviceWaitIdle(vk_device), "vkDeviceWaitIdle");
        }

        void Device::process_result(VkResult result, std::string_view line) const
        {
            if (result != VK_SUCCESS)
                Log::get().crash_error(static_cast<int>(result), line);
        }

        uint Device::get_descriptor_size(DescriptorHeapType) const { return 0; }
        VkDevice Device::get_native_device() const { return vk_device; }
        VkResult Device::get_device_removed_reason() const { return VK_SUCCESS; }

        uint Device::subresources(const ResourceDesc& desc) const
        {
            if (desc.is_buffer()) return 1;
            auto t = desc.as_texture();
            return t.mip_levels * t.array_size;
        }

        size_t Device::get_vram()
        {
            VkPhysicalDeviceMemoryProperties mem_props{};
            vkGetPhysicalDeviceMemoryProperties(vk_physical, &mem_props);
            size_t total = 0;
            for (uint32_t i = 0; i < mem_props.memoryHeapCount; ++i)
                if (mem_props.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                    total += mem_props.memoryHeaps[i].size;
            return total / 1024 / 1024;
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

        ResourceAllocationInfo Device::get_alloc_info(const ResourceDesc& desc)
        {
            auto it = alloc_info.find(desc);
            if (it != alloc_info.end()) return it->second;

            ResourceAllocationInfo result{};

            if (desc.is_buffer())
            {
                VkBufferCreateInfo bci{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
                bci.size  = desc.as_buffer().size_in_bytes;
                bci.usage = buffer_usage;

                VkMemoryRequirements2 req{ VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
                VkDeviceBufferMemoryRequirements info{ VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS };
                info.pCreateInfo = &bci;
                vkGetDeviceBufferMemoryRequirements(vk_device, &info, &req);

                result.size      = req.memoryRequirements.size;
                result.alignment = req.memoryRequirements.alignment;
                result.flags     = HeapFlags::BUFFERS_ONLY;
            }
            else if (desc.is_texture())
            {
                auto& t = desc.as_texture();
                VkImageCreateInfo ici{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
                ici.imageType   = t.is_3d() ? VK_IMAGE_TYPE_3D :
                                  t.is_1d() ? VK_IMAGE_TYPE_1D : VK_IMAGE_TYPE_2D;
                ici.format      = to_native(t.format);
                ici.extent      = { t.dimensions.x,
                                    t.is_1d() ? 1u : t.dimensions.y,
                                    t.is_3d() ? t.dimensions.z : 1u };
                // mip_levels=0 means "full chain" (resolved the same way in
                // Resource::init); vkGetDeviceImageMemoryRequirements requires >= 1.
                ici.mipLevels   = t.mip_levels;
                if (ici.mipLevels == 0)
                {
                    uint max_dim = std::max({ t.dimensions.x,
                                              t.is_1d() ? 1u : t.dimensions.y,
                                              t.is_3d() ? t.dimensions.z : 1u });
                    ici.mipLevels = max_dim > 0u
                        ? static_cast<uint>(std::floor(std::log2(
                              static_cast<float>(max_dim)))) + 1u
                        : 1u;
                }
                ici.arrayLayers = t.array_size;
                ici.samples     = VK_SAMPLE_COUNT_1_BIT;
                // Keep in sync with Resource::init — requirements must be queried
                // for the same usage the image is actually created with.
                ici.usage       = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT
                                | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
                if (check(desc.flags & ResFlags::UnorderedAccess))
                    ici.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
                if (check(desc.flags & ResFlags::RenderTarget))
                    ici.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
                if (check(desc.flags & ResFlags::DepthStencil))
                {
                    ici.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
                    // Same real depth format Resource::init creates the image with.
                    if (ici.format == VK_FORMAT_R32_SFLOAT) ici.format = VK_FORMAT_D32_SFLOAT;
                    else if (ici.format == VK_FORMAT_R16_SFLOAT || ici.format == VK_FORMAT_R16_UNORM) ici.format = VK_FORMAT_D16_UNORM;
                }
                if (ici.imageType == VK_IMAGE_TYPE_2D && ici.arrayLayers % 6 == 0 && ici.extent.width == ici.extent.height)
                    ici.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;

                VkMemoryRequirements2 req{ VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
                VkDeviceImageMemoryRequirements info{ VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS };
                info.pCreateInfo = &ici;
                vkGetDeviceImageMemoryRequirements(vk_device, &info, &req);

                result.size      = req.memoryRequirements.size;
                result.alignment = req.memoryRequirements.alignment;
                result.flags     = check(desc.flags & (ResFlags::RenderTarget | ResFlags::DepthStencil))
                                 ? HeapFlags::RTDS_ONLY : HeapFlags::TEXTURES_ONLY;
            }
            else
            {
                result.size = 0; result.alignment = 256;
                result.flags = HeapFlags::NONE;
            }

            alloc_info[desc] = result;
            return result;
        }

        static RaytracingPrebuildInfo build_sizes(const AccelerationStructureInputs& in,
                                                  PFN_vkGetAccelerationStructureBuildSizesKHR fn, VkDevice vk_device)
        {
            if (!fn) return {};
            const auto info = in.info(false);
            VkAccelerationStructureBuildSizesInfoKHR sizes{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
            fn(vk_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, in.primitive_counts.data(), &sizes);
            return { sizes.accelerationStructureSize, sizes.buildScratchSize, sizes.updateScratchSize };
        }

        RaytracingPrebuildInfo Device::calculate_buffers(const RaytracingBuildDescBottomInputs& inputs)
        {
            return build_sizes(to_native(inputs), fn_get_as_build_sizes, vk_device);
        }

        RaytracingPrebuildInfo Device::calculate_buffers(const RaytracingBuildDescTopInputs& inputs)
        {
            return build_sizes(to_native(inputs), fn_get_as_build_sizes, vk_device);
        }

        VkAccelerationStructureKHR Device::get_acceleration_structure(VkBuffer buffer, VkDeviceSize offset, VkDeviceSize buffer_size,
                                                                          VkAccelerationStructureTypeKHR type)
        {
            if (!fn_create_as || buffer == VK_NULL_HANDLE || offset >= buffer_size) return VK_NULL_HANDLE;

            std::lock_guard g(as_mutex);
            auto& as = acceleration_structures[{ buffer, offset }];
            if (as != VK_NULL_HANDLE) return as;

            // GENERIC: one object serves as BLAS or TLAS, whichever build targets it.
            VkAccelerationStructureCreateInfoKHR ci{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
            ci.buffer = buffer;
            ci.offset = offset;
            ci.size   = buffer_size - offset;
            ci.type   = type;
            fn_create_as(vk_device, &ci, nullptr, &as);
            ASSERT(as != VK_NULL_HANDLE && "vkCreateAccelerationStructureKHR failed");
            return as;
        }

        void Device::forget_acceleration_structures(VkBuffer buffer)
        {
            if (!fn_destroy_as) return;
            std::lock_guard g(as_mutex);
            for (auto it = acceleration_structures.lower_bound({ buffer, 0 });
                 it != acceleration_structures.end() && it->first.first == buffer;)
            {
                fn_destroy_as(vk_device, it->second, nullptr);
                it = acceleration_structures.erase(it);
            }
        }
    }
}
