export module HAL:Device;

import Core;
import :API.Device;

import :Types;

export class EnginePSOHolder;
export namespace HAL
{
	class FrameResourceManager;

	class HeapFactory;
	class StaticCompiledGPUData;
	class PipelineStateCache;
	class PipelineReload;
	class RootSignature;
	class Queue;
	class DirectStorageQueue;
	class DescriptorHeapFactory;
	class QueryHeapFactory;
	class GPUTimeProfiler;
	class GPUEntityStorageInterface;
	class CommandAllocator;
	class CommandList;
	class Resource;
	class Device : public API::Device, public TypedObject<Device>
	{
		friend class API::Device;

	private:

		HAL::DeviceProperties properties;

		HAL::Adapter::ptr adapter;
		enum_array<HAL::CommandListType, std::shared_ptr<HAL::Queue>> queues;

		std::shared_ptr<HAL::DirectStorageQueue> ds_queue;

		::id_generator<thread::lockable> id_generator;
		friend class CommandList;
		bool rtx = false;
		bool ray_query = false;
		bool mesh_shader = false;
		bool tiled_3d = false;
		bool tiled_depth = false;
		std::unique_ptr<FrameResourceManager> frame_manager;

		std::unique_ptr<HeapFactory> heap_factory;
		std::unique_ptr<StaticCompiledGPUData> static_gpu_data;

		std::unique_ptr<PipelineReload> pipeline_reload;
		std::unique_ptr<PipelineStateCache> pipeline_state_cache;
		std::shared_ptr<RootSignature> root_signature;
		std::unique_ptr<EnginePSOHolder> engine_pso_holder;

		std::unique_ptr<QueryHeapFactory> query_heap_factory;
		std::unique_ptr<DescriptorHeapFactory> descriptor_heap_factory;

		enum_array<CommandListType, pool<std::shared_ptr<CommandAllocator>>> command_allocators;

		// Deferred upload-promote batch. Freshly-uploaded resources register here
		// (thread-safe, from asset-loading worker threads); flush_uploads() drains
		// the batch on the main thread at frame-begin, firing ONE direct-queue
		// transition list that moves them from COPY_QUEUE/COMMON into their
		// canonical read state. Batching avoids a per-asset execute_and_wait, which
		// deadlocks when called from worker threads.
		std::mutex upload_mutex;
		std::vector<std::shared_ptr<Resource>> pending_promotes;

	public:
		// Register a just-uploaded resource for promotion to its read state.
		// Thread-safe; records only — no GPU work here.
		void register_promote(std::shared_ptr<Resource> resource);
		// Drain the promote batch on the main thread (call at frame-begin, before
		// passes record). Submits one transition list on the DIRECT queue.
		void flush_uploads();

		Device(HAL::DeviceDesc desc);
		virtual ~Device();

		static HAL::DeviceProperties probe(HAL::Adapter::ptr adapter);

		void init_managers();
		void stop_all();

		const HAL::DeviceProperties& get_properties() const;

		// Offset alignment for a buffer region a structured view (element size
		// `stride`) will start at: a whole element, and a multiple of Vulkan's
		// minStorageBufferOffsetAlignment (1 on D3D12).
		uint64 structured_buffer_alignment(uint64 stride) const
		{
			return structured_buffer_alignment(stride, properties.min_storage_buffer_offset_alignment);
		}
		static uint64 structured_buffer_alignment(uint64 stride, uint64 min_offset_alignment)
		{
			return std::lcm(stride, std::max<uint64>(1, min_offset_alignment));
		}

		// Bytes a CounterType::Self buffer reserves in front of its elements: room
		// for the uint counter, a whole number of elements, and a legal structured
		// view offset on this adapter. Buffer creation, the FrameGraph's view desc
		// and StructuredBufferView::init must all agree on it.
		uint64 counter_prefix(uint64 stride) const
		{
			return counter_prefix(stride, properties.min_storage_buffer_offset_alignment);
		}
		static uint64 counter_prefix(uint64 stride, uint64 min_offset_alignment)
		{
			return math::round_up(4, structured_buffer_alignment(stride, min_offset_alignment));
		}
		::context_generator context_generator;
		std::shared_ptr<CommandList> get_upload_list();

		std::shared_ptr<HAL::Queue>& get_queue(HAL::CommandListType type);

		// Blocks until every queue has drained. Call before tearing down anything
		// the GPU may still reference (swapchain, resources, the device itself).
		void wait_idle();

		// Optional features. Each can be forced off on capable hardware with the
		// SPECTRUM_DISABLE_RTX / SPECTRUM_DISABLE_MESH_SHADERS /
		// SPECTRUM_DISABLE_TILED_3D / SPECTRUM_DISABLE_TILED_DEPTH environment
		// variables, to exercise the fallback paths a lesser GPU would take.
		bool is_rtx_supported();             // ray tracing pipelines (DispatchRays)
		bool is_ray_query_supported();       // acceleration structures + inline RayQuery; true whenever RTX is
		bool is_mesh_shader_supported();
		bool is_tiled_3d_supported();
		bool is_tiled_depth_supported();   // VSM's atlas

		mutable bool alive = true;

		FrameResourceManager& get_frame_manager() const;
		HeapFactory& get_heap_factory() const;
		StaticCompiledGPUData& get_static_gpu_data() const;

		PipelineStateCache& get_pipeline_state_cache() const;
		PipelineReload& get_pipeline_reload() const;
		const std::shared_ptr<RootSignature>& get_root_signature() const;
		EnginePSOHolder& get_engine_pso_holder() const;

		QueryHeapFactory& get_query_heap_factory() const;
		DescriptorHeapFactory& get_descriptor_heap_factory() const;

		DirectStorageQueue& get_ds_queue() const;

		TextureFootprint get_texture_layout(const ResourceDesc& desc, uint sub_resource, ivec3 box);

		TextureFootprint get_texture_layout(const ResourceDesc& rdesc, uint sub_resource);

		TextureRangeLayout get_texture_range_layout(const ResourceDesc& rdesc, uint first_subresource, uint count);

		std::vector<std::byte> compress(std::span<std::byte>);

		std::shared_ptr<CommandAllocator> get_ca(CommandListType);

		void free_ca(std::shared_ptr<CommandAllocator>);
	};

	// GDeflate, the format DirectStorage decompresses. They need no device and are defined per platform (a plain .cpp in
	// the platform's folder, extern "C++" so it links against a non-module definition). Where the platform has no
	// codec, gdeflate_supported() is false, gdeflate_compress() returns nothing and gdeflate_decompress() fails.
	extern "C++" bool gdeflate_supported();
	extern "C++" std::vector<uint8_t> gdeflate_compress(const uint8_t* data, size_t size);
	extern "C++" bool gdeflate_decompress(const uint8_t* source, size_t source_size, uint8_t* dest, size_t dest_size);
}
