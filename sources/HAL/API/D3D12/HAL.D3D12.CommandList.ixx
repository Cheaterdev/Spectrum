export module HAL:API.CommandList;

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
import Core;

export namespace HAL {

    namespace API {
        class CommandList {
            void* debug_ptr = nullptr;
            friend class HAL::Queue;
            D3D::CommandList command_list;
            D3D_PRIMITIVE_TOPOLOGY  native_topology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
            CommandListType type;
            Device* device = nullptr;

            // Scratch for transitions(), kept alive between calls so their
            // capacity survives. Members rather than locals or thread_local:
            // transitions() is called once per barrier point (hundreds of times
            // per frame) and a fresh vector would malloc/free every time; a
            // list is only ever replayed by one thread at a time, so per-list
            // storage needs no synchronisation and costs no TLS lookup.
            std::vector<D3D12_TEXTURE_BARRIER> scratch_textures;
            std::vector<D3D12_BUFFER_BARRIER>  scratch_buffers;
        public:
            D3D::CommandList get_native() const {
                return command_list;
            }

            // Backend-uniform handle, mirroring HAL::Resource::get_native().
            void* get_native_handle() const {
                return command_list.Get();
            }

            void create(CommandListType type, Device& device);
            void begin(CommandAllocator& allocator);
            void end();

            operator bool() {
                return !!command_list;
            }

            void global_barrier();

            void clear_uav(const Handles::UAV& h, vec4 clear_color);
            void clear_uav_uint(const Handles::UAV& h, uint4 clear_color);
            void clear_rtv(const Handles::RTV& h, vec4 clear_color);
            void clear_stencil(const Handles::DSV& dsv, uint8 stencil);
            void clear_depth(const Handles::DSV& dsv, float depth);
            void clear_depth_rects(const Handles::DSV& dsv, float depth, std::vector<sizer_long> rects);
            void clear_depth_stencil(const Handles::DSV& dsv, bool depth, bool stencil, float fdepth, uint8 fstencil);
            void set_topology(HAL::PrimitiveTopologyType topology, HAL::PrimitiveTopologyFeed feed_type = HAL::PrimitiveTopologyFeed::LIST, bool adjusted = false, uint controlpoints = 0);
            void set_stencil_ref(uint ref);

            void dispatch_rays(uint hit_size, uint miss_size, uint raygen_sige, ivec3 size, HAL::ResourceAddress hit_buffer, uint hit_count, HAL::ResourceAddress miss_buffer, uint miss_count, HAL::ResourceAddress raygen_buffer);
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
            void graphics_set_const_buffer(uint i, const ResourceAddress& adress);
            void compute_set_const_buffer(uint i, const ResourceAddress& adress);
            void graphics_set_constant(uint i, uint offset, uint value);
            void compute_set_constant(uint i, uint offset, uint value);
            void dispatch_mesh(ivec3 v);
            void dispatch(ivec3 v);
            void set_scissors(sizer_long rect);
            void set_scissors(std::vector<sizer_long> rects);
            void set_viewports(std::vector<Viewport> viewports);
            void copy_resource(HAL::Resource* dest, HAL::Resource* source);
            void copy_buffer(HAL::Resource* dest, uint64 dest_offset, HAL::Resource* source, uint64 source_offset, uint64 size);
            void set_pipeline(std::shared_ptr<TrackedPipeline> pipeline);
            void execute_indirect(const IndirectCommand& command_types, uint max_commands, Resource* command_buffer, uint64 command_offset, Resource* counter_buffer, uint64 counter_offset);
            void set_rtv(int c, Handles::RTV rt, Handles::DSV h);
            void start_event(std::wstring_view str);
            void end_event();
            void build_ras(const HAL::RaytracingBuildDescStructure& build_desc, const HAL::RaytracingBuildDescBottomInputs& bottom);
            void build_ras(const HAL::RaytracingBuildDescStructure& build_desc, const HAL::RaytracingBuildDescTopInputs& top);
            void copy_texture(const Resource::ptr& dest, int dest_subres, const Resource::ptr& source, int source_subres);
            void copy_texture(const Resource::ptr& to, ivec3 to_pos, const Resource::ptr& from, ivec3 from_pos, ivec3 size);
            void update_texture(HAL::Resource* resource, ivec3 offset, ivec3 box, uint sub_resource, ResourceAddress address, TextureFootprint layout);
            void read_texture(const HAL::Resource* resource, ivec3 offset, ivec3 box, uint sub_resource, ResourceAddress target, TextureFootprint layout);
            void read_tiles(const HAL::Resource* resource, uint3 first_tile, uint3 tile_count, uint sub_resource, ResourceAddress target);
            void write_tiles(const HAL::Resource* resource, uint3 first_tile, uint3 tile_count, uint sub_resource, ResourceAddress source);
            void transitions(const HAL::Barriers& _barriers);
        };
    }
}