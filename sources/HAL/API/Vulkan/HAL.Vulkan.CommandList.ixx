export module HAL:API.CommandList;
import Core;
import vulkan;
import :Types;

import :ResourceStates;
import :Resource;
import :DescriptorHeap;
import :Fence;
import :FrameManager;
import :PipelineState;
import :RootSignature;
import :API.IndirectCommand;
import :Debug;

export namespace HAL
{
    namespace API
    {
        class CommandList
        {
            void* debug_ptr = nullptr;
            friend class HAL::Queue;

            VkCommandBuffer vk_cmd      = VK_NULL_HANDLE;
            // Begin markers of the open debug labels, so end_event() can set the matching end checkpoint.
            std::vector<const void*> checkpoint_stack;
            // The pool that allocated vk_cmd.  Tracked so begin() can detect when
            // compile() rotates to a different CommandAllocator: in that case we must
            // allocate a fresh buffer from the new pool rather than calling
            // vkResetCommandBuffer on a buffer that belongs to a different pool —
            // doing so would access the old pool without holding its mutex, which
            // causes threading-validation errors when another thread uses that pool.
            VkCommandPool   vk_cmd_pool = VK_NULL_HANDLE;
            CommandListType type;
            Device*         device    = nullptr;

            // Pointer to the pool mutex; locked in begin(), unlocked in end().
            // Raw pointer (not unique_lock) so CommandList stays copy-constructible —
            // generic lambdas that take (auto list) copy the list by value, which would
            // fail if CommandList had a non-copyable unique_lock member.
            // The copy shares the pointer but never calls end(), so double-unlock cannot
            // occur.  Only the canonical begin()/end() pair manages the lock.
            std::mutex* _pool_mutex = nullptr;

        public:
            // Pass/list name from set_name(), for submission diagnostics.
            std::string debug_name;
        private:

            // Dynamic rendering state — populated by set_rtv(), consumed by draw calls.
            static constexpr uint32_t max_color_attachments = 8;   // D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT
            std::array<VkImageView, max_color_attachments> current_color_views{};
            uint32_t    current_color_count = 0;
            VkImageView current_depth_view  = VK_NULL_HANDLE;
            VkExtent2D  current_extent      = {};
            uint32_t    current_layers      = 1;
            bool        in_render_pass      = false;

            // Pipeline state
            // Last bound graphics pipeline — re-bound before each draw because the
            // recorder may split set_pipeline and the draw across command buffers.
            VkPipeline       current_graphics_pipeline = VK_NULL_HANDLE;
            VkPipeline       current_compute_pipeline  = VK_NULL_HANDLE;
            VkPipeline       current_ray_tracing_pipeline = VK_NULL_HANDLE;
            // Mesh pipelines have no primitive-topology dynamic state, so the
            // per-draw topology re-apply must be skipped for them.
            bool             current_is_mesh = false;
            // Last bound index buffer — re-bound before each indexed draw for the same reason.
            VkBuffer         current_index_buffer = VK_NULL_HANDLE;
            VkDeviceSize     current_index_offset = 0;
            VkIndexType      current_index_type   = VK_INDEX_TYPE_UINT16;
            // Last viewport(s) / scissor set by the engine.  Dynamic state does not
            // survive a command-buffer split, so these are re-applied before every draw;
            // without this the draw inherits an undefined/empty scissor and is fully
            // clipped → nothing renders (the classic Vulkan "black screen" here).
            std::vector<VkViewport> current_viewports;
            std::vector<VkRect2D>   current_scissors;
            VkPrimitiveTopology     current_topology  = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

            // Bound descriptor heaps (set by set_descriptor_heaps()): each shader-
            // visible heap is one descriptor set of the device-global pipeline
            // layout.  Every pipeline shares that layout, so like D3D12's
            // SetDescriptorHeaps the binding survives set_pipeline -- it is only
            // re-issued when the heaps change or a new command buffer begins.
            VkDescriptorSet resource_set = VK_NULL_HANDLE;
            VkDescriptorSet sampler_set  = VK_NULL_HANDLE;
            bool            heaps_dirty  = false;

            // Push constant staging (for graphics_set_constant / compute_set_constant),
            // re-pushed after a command-buffer split.  Sized to the pipeline
            // layout's push-constant range.
            std::array<uint32_t, 32> push_constants = {};

            // Deferred PRESENT_SRC_KHR transitions.
            //
            // The FrameGraph's non_tracked_resources loop places the swapchain's
            // RENDER_TARGET→PRESENT barrier immediately after set_rtv() (at P_post,
            // the next usage point), which fires BEFORE the draw calls.  On D3D12
            // this is harmless because PRESENT==COMMON and COMMON is implicitly
            // promoted back to RENDER_TARGET on use.  Vulkan has no such promotion:
            // draws would see the image in PRESENT_SRC_KHR rather than
            // COLOR_ATTACHMENT_OPTIMAL → black output.
            //
            // Fix: any barrier whose newLayout is PRESENT_SRC_KHR is held here and
            // flushed at end(), after ALL draws, so the image stays in
            // COLOR_ATTACHMENT_OPTIMAL throughout the render pass.
            std::vector<VkImageMemoryBarrier2> deferred_present_barriers;

            // Start/end dynamic rendering.  begin_rendering uses LOAD_OP_LOAD so
            // that clear_rtv (which uses its own begin/end with CLEAR) is not
            // overwritten.  end_rendering_if_active() is called from end() and
            // set_rtv() to close any open render pass before a new one starts.
            void end_rendering_if_active();
            void begin_rendering(VkAttachmentLoadOp color_load, VkClearValue color_clear,
                                 VkAttachmentLoadOp depth_load, VkClearValue depth_clear);
            void ensure_rendering_active(); // lazily start render pass for draw calls
            void flush_heaps();            // bind pending descriptor sets (resource + sampler)
            void push_full_constants();    // push the whole staged root-constant block
            void reapply_draw_state();     // re-bind pipeline + viewport/scissor before a draw

        public:
            VkCommandBuffer get_native() const { return vk_cmd; }

            // Backend-uniform handle, mirroring HAL::Resource::get_native().
            void* get_native_handle() const { return reinterpret_cast<void*>(vk_cmd); }

            void create(CommandListType type, Device& device);
            void begin(CommandAllocator& allocator);
            void end();

            operator bool() const { return vk_cmd != VK_NULL_HANDLE; }

            // --- Common recording API ---
            void global_barrier();
            void clear_uav(const Handles::UAV& h, vec4 clear_color);
            void clear_uav_uint(const Handles::UAV& h, uint4 clear_color);
        private:
            void clear_storage_image(VkImage img, const Views::UnorderedAccess& uav, const VkClearColorValue& cv);
            void clear_storage_buffer(const API::Resource& res, const Views::UnorderedAccess& uav, uint4 bits);
        public:
            void clear_rtv(const Handles::RTV& h, vec4 clear_color);
            void clear_stencil(const Handles::DSV& dsv, uint8 stencil);
            void clear_depth(const Handles::DSV& dsv, float depth);
            void clear_depth_rects(const Handles::DSV& dsv, float depth, std::vector<sizer_long> rects);
            void clear_depth_stencil(const Handles::DSV& dsv, bool depth, bool stencil, float fdepth, uint8 fstencil);
            void set_topology(HAL::PrimitiveTopologyType topology,
                              HAL::PrimitiveTopologyFeed feed_type = HAL::PrimitiveTopologyFeed::LIST,
                              bool adjusted = false, uint controlpoints = 0);
            void set_stencil_ref(uint ref);

            // Raytracing — no-op stubs for Vulkan Phase 0
            void dispatch_rays(uint hit_size, uint miss_size, uint raygen_size,
                               ivec3 size, HAL::ResourceAddress hit_buffer, uint hit_count,
                               HAL::ResourceAddress miss_buffer, uint miss_count,
                               HAL::ResourceAddress raygen_buffer);

            void set_name(std::wstring_view name);
            void discard(const HAL::Resource* resource);
            void set_descriptor_heaps(DescriptorHeap* cbv, DescriptorHeap* sampler);
            void insert_time(const QueryHandle& handle, uint offset);
            void resolve_times(const QueryHeap* query_heap, uint32_t num_queries, ResourceAddress destination);
            void set_graphics_signature(const HAL::RootSignature::ptr& s);
            void set_compute_signature(const HAL::RootSignature::ptr& s);
            void draw(uint vertex_count, uint vertex_offset, uint instance_count, uint instance_offset);
            void draw_indexed(uint index_count, uint index_offset, uint vertex_offset, uint instance_count, uint instance_offset);
            void set_index_buffer(HAL::Views::IndexBuffer index);
            void graphics_set_const_buffer(uint i, const ResourceAddress& address);
            void compute_set_const_buffer(uint i, const ResourceAddress& address);
            void graphics_set_constant(uint i, uint offset, uint value);
            void compute_set_constant(uint i, uint offset, uint value);
            void dispatch_mesh(ivec3 v);
            void dispatch(ivec3 v);
            void set_scissors(sizer_long rect);
            void set_scissors(std::vector<sizer_long> rects);
            void set_viewports(std::vector<Viewport> viewports);
            void copy_resource(HAL::Resource* dest, HAL::Resource* source);
            void copy_buffer(HAL::Resource* dest, uint64 dest_offset,
                             HAL::Resource* source, uint64 source_offset, uint64 size);
            void set_pipeline(std::shared_ptr<TrackedPipeline> pipeline);
            void execute_indirect(const IndirectCommand& command_types, uint max_commands,
                                  Resource* command_buffer, uint64 command_offset,
                                  Resource* counter_buffer, uint64 counter_offset);
            void set_rtv(int c, Handles::RTV rt, Handles::DSV h);
            void start_event(std::wstring_view str);
            void end_event();

            void build_ras(const HAL::RaytracingBuildDescStructure& build_desc,
                           const HAL::RaytracingBuildDescBottomInputs& bottom);
            void build_ras(const HAL::RaytracingBuildDescStructure& build_desc,
                           const HAL::RaytracingBuildDescTopInputs& top);

            void copy_texture(const Resource::ptr& dest, int dest_subres,
                              const Resource::ptr& source, int source_subres);
            void copy_texture(const Resource::ptr& to, ivec3 to_pos,
                              const Resource::ptr& from, ivec3 from_pos, ivec3 size);
            void update_texture(HAL::Resource* resource, ivec3 offset, ivec3 box,
                                uint sub_resource, ResourceAddress address, TextureFootprint layout);
            void read_texture(const HAL::Resource* resource, ivec3 offset, ivec3 box,
                              uint sub_resource, ResourceAddress target, TextureFootprint layout);
            void read_tiles(const HAL::Resource* resource, uint3 first_tile, uint3 tile_count,
                            uint sub_resource, ResourceAddress target);
            void write_tiles(const HAL::Resource* resource, uint3 first_tile, uint3 tile_count,
                             uint sub_resource, ResourceAddress source);
            void transitions(const HAL::Barriers& barriers);
        };
    }
}
