export module HAL:API.Device;

import stl.core;
import vulkan;
import Core;

import :Types;
import :Sampler;
import :Utils;
import :Adapter;

using namespace HAL;

// Forward declarations for HAL-layer classes that live outside namespace API
// but must access protected API::Device fields (e.g. via static_cast<API::Device&>).
// Full definitions live in their own partitions; only names needed here.
// export: these are later defined as exported classes, and Clang rejects exporting a
// redeclaration of something first declared with module linkage.
export namespace HAL
{
    class Heap;
    class SwapChain;
    class CommandAllocator;
}

export namespace HAL
{
    namespace API
    {
        // True if `result` is VK_ERROR_DEVICE_LOST. The first loss logs `where`
        // and the VK_EXT_device_fault report (faulting addresses, vendor info),
        // when the device supports it. Call on the result of every submit,
        // present, acquire and semaphore wait/query.
        bool check_device_lost(VkResult result, const char* where);

        // Live buffers by device address (and the last few freed ones), so the device-loss report can name the
        // buffer a faulting address falls in. Only that report reads them. `owner` is the key; images have no
        // device address and are not tracked.
        void track_buffer_address(const void* owner, uint64_t address, uint64_t size, bool sparse, std::string_view name);
        void name_buffer_address(const void* owner, std::string_view name);
        void untrack_buffer_address(const void* owner);

        // VK_NV_device_diagnostic_checkpoints: the queues whose last checkpoints the device-loss report prints, and
        // the marker for a debug label. A marker is an interned label id, not a pointer (the driver never
        // dereferences it); the begin marker is even, its end marker is the same value | 1.
        void track_checkpoint_queue(VkQueue queue, std::string_view name);
        const void* checkpoint_marker(const std::string& label);

        class Device
        {
            std::map<ResourceDesc, ResourceAllocationInfo> alloc_info;

            // API-namespace sibling classes access fields directly (same module,
            // same namespace — friend grants protected access cleanly).
            friend class Resource;
            friend class Queue;

            // HAL-layer wrappers (namespace HAL, not API) that cast to API::Device
            // and touch Vulkan internals. Forward-declared above.
            friend class HAL::Heap;
            friend class HAL::SwapChain;
            friend class HAL::CommandAllocator;

        protected:
            void init(DeviceDesc& desc);
            virtual ~Device();

            // ---- Vulkan objects (backend-internal) ---------------------------
            // vk_instance is owned by HAL::init() (HAL.Impl.cpp static).
            VkInstance       vk_instance   = VK_NULL_HANDLE;
            VkPhysicalDevice vk_physical   = VK_NULL_HANDLE;
            VkDevice         vk_device     = VK_NULL_HANDLE;
            VmaAllocator     vma_allocator = VK_NULL_HANDLE;

            // Per HAL::CommandListType (DIRECT, COMPUTE, COPY, COMPUTE2, COMPUTE3):
            // queue family and queue index within it. Types get distinct queues
            // while the family has them, then share the family's last one.
            static constexpr uint32_t queue_type_count = 5;
            uint32_t queue_families[queue_type_count] = {
                static_cast<uint32_t>(-1), static_cast<uint32_t>(-1), static_cast<uint32_t>(-1),
                static_cast<uint32_t>(-1), static_cast<uint32_t>(-1)
            };
            uint32_t queue_indices[queue_type_count] = {};

            // VkQueue must be externally synchronized, so types that share a
            // VkQueue must share its mutex: queue_mutex_slot maps each type to
            // the first type using the same (family, index).
            std::array<std::mutex, queue_type_count> queue_mutexes;
            uint32_t queue_mutex_slot[queue_type_count] = { 0, 1, 2, 3, 4 };

            // Whether each type's queue family has VK_QUEUE_SPARSE_BINDING_BIT.
            // Adreno's compute-only family does not; those queues bind on DIRECT.
            bool queue_sparse[queue_type_count] = {};

            // ---- Sparse (reserved) resources ---------------------------------
            // Memory types every sparse resource kind accepts, probed at init.
            // Tile-backing heap memory is allocated from these.
            uint32_t sparse_memory_type_bits = 0;

            // Descriptor sizes — interface compat; always 0 in Vulkan.
            enum_array<DescriptorHeapType, uint> descriptor_sizes;

            // ---- Bindless descriptor model ----------------------------------
            // Every pipeline shares one layout, created here (see init() for the
            // set/binding table it must match).  A shader-visible heap is one
            // descriptor set of set_layouts[set].
            static constexpr uint32_t num_inline_smp     = 7;   // Frame::FrameLayout static samplers
            static constexpr uint32_t push_constant_size = 128; // Vulkan's guaranteed minimum
            VkSampler             inline_samplers[num_inline_smp] = {};
            VkDescriptorSetLayout resource_set_layout = VK_NULL_HANDLE;   // set 0
            VkDescriptorSetLayout sampler_set_layout  = VK_NULL_HANDLE;   // set 1
            VkPipelineLayout      pipeline_layout     = VK_NULL_HANDLE;
            uint32_t              resource_heap_capacity = 0;
            uint32_t              sampler_heap_capacity  = 0;
            bool                  null_descriptor        = false;   // VK_EXT_robustness2
            bool                  conservative_raster    = false;   // VK_EXT_conservative_rasterization

            // ---- Pending initial-layout transitions --------------------------
            // D3D12 creates resources directly in their initial state; Vulkan
            // images always start in UNDEFINED.  The HAL state manager assumes
            // the D3D12 model (resources rest in their initial layout between
            // command lists), so every freshly created VkImage queues a one-time
            // UNDEFINED -> initial_layout barrier here.  The next Queue::execute
            // flushes the batch in a small command buffer submitted ahead of the
            // real work, making the state manager's assumption true.
            // Acceleration-structure objects by (buffer, offset); see get_acceleration_structure().
            std::mutex as_mutex;
            std::map<std::pair<VkBuffer, VkDeviceSize>, VkAccelerationStructureKHR> acceleration_structures;

            std::mutex pending_init_mutex;
            std::vector<VkImageMemoryBarrier2> pending_init_barriers;

        public:
            using ptr = std::shared_ptr<Device>;

            // ---- HAL contract (public interface) -----------------------------
            void     process_result(VkResult result, std::string_view line) const;
            uint     get_descriptor_size(DescriptorHeapType type) const;
            VkDevice get_native_device() const;   // returns vk_device
            VkResult get_device_removed_reason() const;
            // The device is gone (VK_ERROR_DEVICE_LOST seen by any submit/wait).
            bool     is_lost() const;

            // Fence waits on the HAL queues miss work submitted outside them
            // (swapchain present transitions, presentation itself).
            void wait_device_idle();

            // ---- Backend accessors (used by sibling Vulkan modules) ----------
            // Cross-partition friend declarations are not reliably enforced by
            // MSVC, so we expose the Vulkan internals through thin inline getters
            // rather than relying on friend access across partition boundaries.
            VmaAllocator     get_vma_allocator()     const noexcept { return vma_allocator; }
            VkPhysicalDevice get_vk_physical_dev()   const noexcept { return vk_physical; }
            uint32_t         get_queue_family(int i) const noexcept { return queue_families[i]; }
            uint32_t         get_queue_index(int i)  const noexcept { return queue_indices[i]; }
            std::mutex&      get_queue_mutex(int i)        noexcept { return queue_mutexes[queue_mutex_slot[i]]; }
            bool             queue_supports_sparse(int i) const noexcept { return queue_sparse[i]; }

            // Sparse block size: D3D12's 64 KB tile, verified against the device at init.
            static constexpr VkDeviceSize sparse_tile_size = 64 * 1024;
            uint32_t         get_sparse_memory_type_bits() const noexcept { return sparse_memory_type_bits; }

            // ---- Bindless descriptor model accessors -------------------------
            // The types a resource-heap slot can hold. Every slot costs the size of
            // the largest of these, so keep the list minimal. Layouts and pools must
            // declare the same list; acceleration structures are appended at init
            // only when the device supports ray queries.
            std::vector<VkDescriptorType> mutable_resource_types = {
                VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            };

            // Usage every non-sparse-probe buffer is created with: any buffer can
            // be a slice source for any view, so they all declare the same set.
            // Resource creation, placed heaps and the allocation-info query must
            // agree, or the queried requirements don't match the real buffer.
            VkBufferUsageFlags buffer_usage =
                  VK_BUFFER_USAGE_TRANSFER_SRC_BIT  | VK_BUFFER_USAGE_TRANSFER_DST_BIT
                | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
                | VK_BUFFER_USAGE_INDEX_BUFFER_BIT   | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT
                | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT
                | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;   // + acceleration-structure storage/input with ray_query

            // ---- Acceleration structures (VK_KHR_acceleration_structure) ------
            // Extension entry points: not exported by the loader, resolved at init.
            PFN_vkGetAccelerationStructureBuildSizesKHR    fn_get_as_build_sizes   = nullptr;
            PFN_vkCreateAccelerationStructureKHR           fn_create_as            = nullptr;
            PFN_vkDestroyAccelerationStructureKHR          fn_destroy_as           = nullptr;
            PFN_vkCmdBuildAccelerationStructuresKHR        fn_cmd_build_as         = nullptr;
            PFN_vkGetAccelerationStructureDeviceAddressKHR fn_get_as_address       = nullptr;

            // ---- Ray tracing pipelines (VK_KHR_ray_tracing_pipeline) ---------
            PFN_vkCreateRayTracingPipelinesKHR       fn_create_rt_pipelines  = nullptr;
            PFN_vkGetRayTracingShaderGroupHandlesKHR fn_get_rt_group_handles = nullptr;
            PFN_vkCmdTraceRaysKHR                    fn_cmd_trace_rays       = nullptr;
            PFN_vkCmdTraceRaysIndirect2KHR           fn_cmd_trace_rays_indirect2 = nullptr;   // null without ray_tracing_maintenance1
            uint32_t rt_max_recursion_depth = 0;

            // VK_NV_device_diagnostic_checkpoints; null where the device lacks it.
            PFN_vkCmdSetCheckpointNV fn_cmd_set_checkpoint = nullptr;

            // D3D12 names an acceleration structure by the GPU address of its
            // storage; Vulkan needs an object over that storage. One object per
            // (buffer, offset), spanning to the buffer's end -- a build writes
            // only the bytes it needs, and the BLAS address an instance stores
            // must be the object's address (checked equal to the storage's).
            VkAccelerationStructureKHR get_acceleration_structure(VkBuffer buffer, VkDeviceSize offset, VkDeviceSize buffer_size,
                                                                VkAccelerationStructureTypeKHR type = VK_ACCELERATION_STRUCTURE_TYPE_GENERIC_KHR);
            void forget_acceleration_structures(VkBuffer buffer);   // the buffer is being destroyed

            VkDescriptorSetLayout get_resource_set_layout()    const noexcept { return resource_set_layout; }
            VkDescriptorSetLayout get_sampler_set_layout()     const noexcept { return sampler_set_layout; }
            VkPipelineLayout      get_pipeline_layout()        const noexcept { return pipeline_layout; }
            uint32_t              get_resource_heap_capacity() const noexcept { return resource_heap_capacity; }
            uint32_t              get_sampler_heap_capacity()  const noexcept { return sampler_heap_capacity; }
            // Whether a descriptor may be written with a null resource (D3D12 null view).
            bool                  supports_null_descriptor()   const noexcept { return null_descriptor; }
            bool                  supports_conservative_raster() const noexcept { return conservative_raster; }
            static constexpr uint32_t get_push_constant_size()  noexcept { return push_constant_size; }
            static constexpr uint32_t get_inline_sampler_count() noexcept { return num_inline_smp; }

            // Queue a one-time UNDEFINED -> layout transition for a new image.
            // Flushed by the next Queue::execute on whichever queue submits first
            // (cross-queue first use is safe: queues sharing a resource are
            // already fence-synchronized by the FrameGraph).
            void queue_initial_transition(VkImage image, VkImageLayout layout, VkImageAspectFlags aspect);
            void cancel_pending_init_transition(VkImage image);
            std::vector<VkImageMemoryBarrier2> take_pending_init_transitions();

            ResourceAllocationInfo get_alloc_info(const ResourceDesc& desc);
            uint   subresources(const ResourceDesc& desc) const;
            size_t get_vram();
            size_t get_upload_heap();
            size_t get_readback_heap();

            RaytracingPrebuildInfo calculate_buffers(const RaytracingBuildDescBottomInputs& desc);
            RaytracingPrebuildInfo calculate_buffers(const RaytracingBuildDescTopInputs& desc);

            // The acceleration-structure object is made over [offset, end of the buffer) (acceleration_structure_at in
            // HAL.Vulkan.CommandList.cpp), so structures cannot be cut out of a larger buffer.
            static constexpr bool shares_blas_storage() noexcept { return false; }
        };
    }
}
