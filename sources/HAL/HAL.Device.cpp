module HAL:Device;
import Core;
import :Queue;
import :FrameManager;

import :DescriptorHeap;
import :HeapAllocators;
import :PSO;
import :RootSignature;
import :SlotID;
import :PipelineReload;

namespace HAL
{
	void  Device::stop_all()
	{
		for (auto&& q : queues)
			q = nullptr;
	}

	Device::~Device()
	{
		// Before anything a PSO still being built uses, the cache included.
		if (engine_pso_holder)
			engine_pso_holder->cancel();
		if (pipeline_reload)
			pipeline_reload->stop();

		stop_all();

		pipeline_state_cache = nullptr;
	}

	std::shared_ptr<CommandList> Device::get_upload_list()
	{
		auto list = (queues[CommandListType::DIRECT]->get_free_list());
		list->begin(L"UploadList");
		return list;
	}

	void Device::register_promote(std::shared_ptr<Resource> resource)
	{
		std::lock_guard<std::mutex> g(upload_mutex);
		pending_promotes.push_back(std::move(resource));
	}

	void Device::flush_uploads()
	{
		std::vector<std::shared_ptr<Resource>> batch;
		{
			std::lock_guard<std::mutex> g(upload_mutex);
			if (pending_promotes.empty()) return;
			batch.swap(pending_promotes);
		}

		auto list = get_upload_list();

		for (auto& r : batch)
		{
			if (r->get_desc().is_buffer()) continue;   // buffers carry no layout

			auto layout = resting_layout(r.get());
			// Only promote resources that actually have a read state.
			if (!check(layout & (TextureLayout::SHADER_RESOURCE | TextureLayout::UNORDERED_ACCESS)))
				continue;

			// Record the read use. This is not a redundant hint: recording it is
			// what puts the resource in this list's used_resources at all, which
			// is what makes the group transition it out of COPY_DEST. The state
			// asked for is the resting layout, so the group's return-to-rest then
			// has nothing left to do.
			//
			// Per-subresource, not all_subresources: this is the resource's first
			// ever touch through the Transitions state tracker (its subresources
			// were written via DirectStorage, which bypasses Transitions entirely),
			// so an all_subresources call here hits the virgin/non_tracked_resources
			// fallback in compile_transitions() and drops the promotion for some
			// subresources (observed: subresource 0, the largest mip, left black).
			auto desired = check(layout & TextureLayout::SHADER_RESOURCE)
				? ResourceStates::SHADER_RESOURCE
				: ResourceStates::UNORDERED_ACCESS;

			for (uint s = 0; s < r->get_desc().as_texture().subresources(); s++)
				list->add_resource_usage(r.get(), desired, s);
		}

		// Submit on the DIRECT queue and wait. This runs on the MAIN thread at
		// frame-begin (unlike the old worker-thread finish_upload that deadlocked),
		// and only when there are pending promotes — a one-time cost after loads.
		// Waiting keeps the list alive until the GPU is done and orders the
		// transition ahead of this frame's rendering.
		list->execute_and_wait();
	}

	HAL::Queue::ptr& Device::get_queue(CommandListType type)
	{
		return queues[type];
	}

	void Device::wait_idle()
	{
		for (auto& queue : queues)
			if (queue)
				queue->signal_and_wait();

		API::Device::wait_device_idle();
	}

	Device::Device(HAL::DeviceDesc desc)
	{
		link_generated_lists();
		init(desc);
	}

	void Device::init_managers()
	{
		for (auto type : magic_enum::enum_values<CommandListType>())
			queues[type] = std::make_shared<HAL::Queue>(type, *this);

		ds_queue = std::make_unique<DirectStorageQueue>(*this);
		auto forced_off = [](const char* var, const char* feature)
		{
			const char* v = std::getenv(var);
			bool off = v && *v && *v != '0';
			if (off)
				Log::get() << feature << " disabled by " << var << Log::endl;
			return off;
		};
		rtx = !Debug::run_for_pix && get_properties().rtx && !forced_off("SPECTRUM_DISABLE_RTX", "Raytracing");
		// Everything RTX needs from acceleration structures, so RTX implies it.
		ray_query = rtx || (!Debug::run_for_pix && get_properties().ray_query && !forced_off("SPECTRUM_DISABLE_RAY_QUERY", "Ray queries"));
		mesh_shader = get_properties().mesh_shader && !forced_off("SPECTRUM_DISABLE_MESH_SHADERS", "Mesh shaders");
		tiled_3d = get_properties().tiled_3d && !forced_off("SPECTRUM_DISABLE_TILED_3D", "Tiled 3D textures");
		tiled_depth = get_properties().tiled_depth && !forced_off("SPECTRUM_DISABLE_TILED_DEPTH", "Tiled depth textures");
		Log::get() << "Raytracing: " << (rtx ? "on" : "off") << ", ray queries: " << (ray_query ? "on" : "off") << ", mesh shaders: " << (mesh_shader ? "on" : "off")
			<< ", tiled 3D textures: " << (tiled_3d ? "on" : "off")
			<< ", tiled depth textures: " << (tiled_depth ? "on" : "off") << Log::endl;
		Log::get() << "Storage buffer offset alignment: " << get_properties().min_storage_buffer_offset_alignment
			<< ", counter prefix for an 8-byte element: " << counter_prefix(8) << Log::endl;

		heap_factory = std::make_unique<HeapFactory>(*this);
		descriptor_heap_factory = std::make_unique<DescriptorHeapFactory>(*this);
		query_heap_factory = std::make_unique<QueryHeapFactory>(*this);

		frame_manager = std::make_unique<FrameResourceManager>(*this);
		static_gpu_data = std::make_unique<StaticCompiledGPUData>(*this);

		// After static_gpu_data (null descriptors are allocated from it) and
		// before anything can compile a table.
		init_null_descriptors(*this);

		pipeline_reload = std::make_unique<PipelineReload>();
		pipeline_state_cache = std::make_unique<PipelineStateCache>(*this);

		root_signature = RootSignature::create_global(*this);

		engine_pso_holder = std::make_unique<EnginePSOHolder>();
		engine_pso_holder->init(*this);

		for (auto type : magic_enum::enum_values<CommandListType>())
		{
			command_allocators[type].create_func = [this, type]()
			{
				return std::make_shared<CommandAllocator>(*this, type);
			};
		}
	}
	FrameResourceManager& Device::get_frame_manager() const
	{
		return *frame_manager;
	}

	HeapFactory& Device::get_heap_factory() const
	{
		return *heap_factory;
	}

	StaticCompiledGPUData& Device::get_static_gpu_data() const
	{
		return *static_gpu_data;
	}

	PipelineStateCache& Device::get_pipeline_state_cache() const
	{
		return *pipeline_state_cache;
	}

	PipelineReload& Device::get_pipeline_reload() const
	{
		return *pipeline_reload;
	}

	const RootSignature::ptr& Device::get_root_signature() const
	{
		return root_signature;
	}

	EnginePSOHolder& Device::get_engine_pso_holder() const
	{
		return *engine_pso_holder;
	}

	QueryHeapFactory& Device::get_query_heap_factory() const
	{
		return *query_heap_factory;
	}
	DescriptorHeapFactory& Device::get_descriptor_heap_factory() const
	{
		return *descriptor_heap_factory;
	}

	DirectStorageQueue& Device::get_ds_queue() const
	{
		return *ds_queue;
	}
	void Device::free_ca(std::shared_ptr<CommandAllocator> e)
	{
		e->reset();
		command_allocators[e->get_type()].put(e);
	}

	std::shared_ptr<CommandAllocator> Device::get_ca(CommandListType type)
	{
		return command_allocators[type].get();
	}

	const HAL::DeviceProperties& Device::get_properties() const { return properties; }
	bool Device::is_rtx_supported() { return rtx; }
	bool Device::is_ray_query_supported() { return ray_query; }
	bool Device::is_mesh_shader_supported() { return mesh_shader; }
	bool Device::is_tiled_3d_supported() { return tiled_3d; }
	bool Device::is_tiled_depth_supported() { return tiled_depth; }
}
