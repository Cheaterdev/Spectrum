module HAL:CommandList;


import :Device;
import :ShaderCompiler;
import :Autogen.Slots;
import :Queue;
import :SubresRangeMap;
import Core;

// File-local template — full HAL::Resource available here, no std::function overhead.
//
// Reports each resource a view touches ONCE, with the SubresRange it covers,
// rather than calling back per subresource. A view already IS a range -- the
// mip/array/plane fields below are the same six numbers -- so shredding it here
// only to have the caller (and formerly the backend) put it back together was
// wasted work: a 256-slice view meant 256 callbacks, 256 shared_ptr passes and
// 256 identical resource comparisons in the caller's filter.
//
// SubresRange::all() is still preferred wherever the view covers the whole
// resource: D3D12 has a dedicated sentinel for that and it stays cheaper than an
// equivalent range all the way down.
template<typename F>
static void visit_subres(const HAL::ResourceInfo& info, F&& f)
{
	using HAL::SubresRange;

	std::visit(overloaded{
		[&](const HAL::Views::ShaderResource& v) {
			std::visit(overloaded{
				[&](const HAL::Views::ShaderResource::Buffer&) { f(v.resource, SubresRange::all()); },
				[&](const HAL::Views::ShaderResource::Texture2D& t) {
					auto& desc = v.resource->get_desc().as_texture();
					if (t.mip_levels == desc.mip_levels && t.most_detailed_mip == 0 && desc.is_2d())
						f(v.resource, SubresRange::all());
					else
						f(v.resource, SubresRange{ t.most_detailed_mip, t.mip_levels, 0, 1, t.plane_slice, 1 });
				},
				[&](const HAL::Views::ShaderResource::Texture2DArray& t) {
					auto& desc = v.resource->get_desc().as_texture();
					if (t.mip_levels == desc.mip_levels && t.most_detailed_mip == 0 && t.first_array_slice == 0 && t.array_size == desc.array_size && desc.is_2d())
						f(v.resource, SubresRange::all());
					else
						f(v.resource, SubresRange{ t.most_detailed_mip, t.mip_levels, t.first_array_slice, t.array_size, t.plane_slice, 1 });
				},
				[&](const HAL::Views::ShaderResource::Texture3D& t) {
					auto& desc = v.resource->get_desc().as_texture();
					if (t.mip_levels == desc.mip_levels && t.most_detailed_mip == 0)
						f(v.resource, SubresRange::all());
					else
						f(v.resource, SubresRange{ t.most_detailed_mip, t.mip_levels, 0, 1, 0, 1 });
				},
				[&](const HAL::Views::ShaderResource::Cube& t) {
					auto& desc = v.resource->get_desc().as_texture();
					if (t.mip_levels == desc.mip_levels && t.most_detailed_mip == 0)
						f(v.resource, SubresRange::all());
					else
						f(v.resource, SubresRange{ t.most_detailed_mip, t.mip_levels, 0, 6, 0, 1 });
				},
				[&](const HAL::Views::ShaderResource::Raytracing&) { f(v.resource, SubresRange::all()); },
				[&](auto) { ASSERT(false); std::unreachable(); }
			}, v.view);
		},
		[&](const HAL::Views::UnorderedAccess& v) {
			std::visit(overloaded{
				[&](const HAL::Views::UnorderedAccess::Buffer& b) {
					f(v.resource, SubresRange::all());
					if (b.counter_resource) f(b.counter_resource, SubresRange::all());
				},
				[&](const HAL::Views::UnorderedAccess::Texture2D& t) {
					auto& desc = v.resource->get_desc().as_texture();
					if (desc.mip_levels == 1 && desc.is_2d())
						f(v.resource, SubresRange::all());
					else
						f(v.resource, SubresRange{ t.mip_slice, 1, 0, 1, t.plane_slice, 1 });
				},
				[&](const HAL::Views::UnorderedAccess::Texture2DArray& t) {
					auto& desc = v.resource->get_desc().as_texture();
					if (desc.mip_levels == 1 && desc.is_2d() && desc.array_size == 1)
						f(v.resource, SubresRange::all());
					else
						f(v.resource, SubresRange{ t.mip_slice, 1, t.first_array_slice, t.array_size, t.plane_slice, 1 });
				},
				[&](const HAL::Views::UnorderedAccess::Texture3D& t) {
					auto& desc = v.resource->get_desc().as_texture();
					if (t.first_w_slice == 0 && t.w_size == desc.dimensions.z && desc.mip_levels == 1)
						f(v.resource, SubresRange::all());
					else
						f(v.resource, SubresRange{ t.mip_slice, 1, 0, 1, 0, 1 });
				},
				[&](auto) { ASSERT(false); std::unreachable(); }
			}, v.view);
		},
		[&](const HAL::Views::RenderTarget& v) {
			std::visit(overloaded{
				[&](const HAL::Views::RenderTarget::Texture2D& t) {
					auto& desc = v.resource->get_desc().as_texture();
					if (desc.mip_levels == 1 && desc.is_2d() == 1)
						f(v.resource, SubresRange::all());
					else
						f(v.resource, SubresRange{ t.mip_slice, 1, 0, 1, t.plane_slice, 1 });
				},
				[&](const HAL::Views::RenderTarget::Texture2DArray& t) {
					f(v.resource, SubresRange{ t.mip_slice, 1, t.first_array_slice, t.array_size, t.plane_slice, 1 });
				},
				[&](auto) { ASSERT(false); std::unreachable(); }
			}, v.view);
		},
		[&](const HAL::Views::DepthStencil& v) {
			std::visit(overloaded{
				[&](const HAL::Views::DepthStencil::Texture2D& t) {
					f(v.resource, SubresRange{ t.mip_slice, 1, 0, 1, 0, 1 });
				},
				[&](const HAL::Views::DepthStencil::Texture2DArray& t) {
					f(v.resource, SubresRange{ t.mip_slice, 1, t.first_array_slice, t.array_size, 0, 1 });
				},
				[&](auto) { ASSERT(false); std::unreachable(); }
			}, v.view);
		},
		[&](const HAL::Views::ConstantBuffer& v) { f(v.resource, SubresRange::all()); },
		[&](auto) { ASSERT(false); std::unreachable(); }
	}, info.view);
}

//using namespace HAL;
namespace HAL

{
	void GPUBlock::start(Eventer* list)
	{
		gpu_timer.start(list);
	}

	void GPUBlock::end(Eventer* list)
	{
		gpu_timer.end(list);
	}

	GPUTimer::GPUTimer()
	{
	}

	GPUTimer::~GPUTimer()
	{
	}

	void GPUTimer::start(Eventer* list)
	{
		queue_type = list->get_type();

		querys.free();

		querys = list->alloc_query(2, QueryType::Timestamp);


		if (querys)
			list->insert_time(querys, 0);
	}

	void GPUTimer::end(Eventer* list)
	{
		if (querys)
			list->insert_time(querys, 1);
	}


	uint64 GPUTimer::get_start()
	{
		if (!querys) return 0;

		return querys.get_heap()->read_back_data[querys.get_offset() + 0];
	}

	uint64 GPUTimer::get_end()
	{
		if (!querys) return 0;
		return querys.get_heap()->read_back_data[querys.get_offset() + 1];
	}

	struct CommandList::DebugBuffers
	{
		StructuredBufferView<Table::Dev::DebugStruct> entries;
		StructuredBufferView<uint> log_count;
	};

	CommandList::CommandList(CommandListType type, Device& device) : Eventer(device)
	{
		this->type = type;

		compiler.create(type, device);

		if (type == CommandListType::DIRECT || is_compute_queue(type))
			compute.reset(new ComputeContext(*this));

		copy.reset(new CopyContext(*this));

		if (type == CommandListType::DIRECT)
			graphics.reset(new GraphicsContext(*this));

		compiler.set_name(L"SpectrumCommandList");


		debug_buffers = std::make_shared<DebugBuffers>();
		debug_buffers->entries = StructuredBufferView<Table::Dev::DebugStruct>(device, 64, HAL::CounterType::None,
			HAL::ResFlags::ShaderResource |
			HAL::ResFlags::UnorderedAccess);
		// Claimed by Log()'s InterlockedAdd to hand out a distinct slot per
		// call within one dispatch/draw -- not read back to the CPU (see
		// print_debug: an unwritten DebugStruct::format_id is indistinguishable
		// from 0 either way, so the readback just skips zero entries instead).
		debug_buffers->log_count = StructuredBufferView<uint>(device, 1, HAL::CounterType::None,
			HAL::ResFlags::ShaderResource |
			HAL::ResFlags::UnorderedAccess);
	}

	void CommandList::setup_debug(SignatureDataSetter* setter)
	{
		if (!current_pipeline || !current_pipeline->debuggable) return;
		Slots::Dev::DebugInfo info;
		info.debug = debug_buffers->entries;
		info.logCount = debug_buffers->log_count;
		setter->set(info);
	}

	void CommandList::print_debug()
	{
		if (!current_pipeline->debuggable) return;

		auto pso_name = current_pipeline->name;

		// Captured by value, not read live inside try_print: op_step keeps
		// bumping as later draws/dispatches get recorded on this same
		// command list while this readback is still in flight, and we want
		// the value that identified *this* draw/dispatch, not whatever it
		// is by the time the async callback actually runs.
		uint captured_op_step = op_step;

		// Two independent reads (never one nested inside the other's
		// callback -- not valid here), joined through shared state: read the
		// full 64-entry buffer unconditionally, read the write count
		// separately, and once BOTH have arrived print only the entries the
		// count says are real. Never trust unwritten slots' own content as a
		// "was this written" signal -- a freshly allocated UAV buffer is
		// uninitialized (D3D12 doesn't zero it), so before the very first
		// clear() below has ever run, unwritten slots can hold anything,
		// including a nonzero format_id that looks like a real (but
		// garbage) entry.
		struct PendingDebug
		{
			std::mutex m;
			std::optional<uint32_t> count;
			std::vector<Table::Dev::DebugStruct> entries;
			bool entries_ready = false;
		};
		auto pending = std::make_shared<PendingDebug>();

		auto try_print = [this, pso_name, pending, captured_op_step]()
		{
			std::lock_guard<std::mutex> g(pending->m);
			if (!pending->count || !pending->entries_ready) return;

			uint32_t count = std::min<uint32_t>(*pending->count, (uint32_t)pending->entries.size());
			if (count == 0) return;

			LogBlock block(Log::get(), LogLevelInternal::All);

			if (first_debug_log)
			{
				block << "-----------------------------------------\n";

				first_debug_log = false;
			}

			block << "DEBUG(cmdlist=" << name.ptr << ", op=" << captured_op_step << "): " << pso_name << "\n";
			for (uint32_t i = 0; i < count; i++)
				block << "debug(" << i << "): " << HAL::DebugLogStrings::get().format(pending->entries[i].format_id, pending->entries[i].args) << "\n";
			Log::get() << block;
		};

		get_copy().read<uint>(debug_buffers->log_count, 0, 1, [pending, try_print](std::span<uint> result)
			{
				{
					std::lock_guard<std::mutex> g(pending->m);
					pending->count = result.empty() ? 0u : result[0];
				}
				try_print();
			});

		get_copy().read<Table::Dev::DebugStruct>(debug_buffers->entries, 0, 64, [pending, try_print](std::span<Table::Dev::DebugStruct> result)
			{
				{
					std::lock_guard<std::mutex> g(pending->m);
					pending->entries.assign(result.begin(), result.end());
					pending->entries_ready = true;
				}
				try_print();
			});

		get_compute().clear(debug_buffers->entries);
		get_compute().clear(debug_buffers->log_count);
	}


	void CommandList::begin(LiteralWStr name)
	{
		active = true;
		compiler.set_name(name.ptr);


		compiler.reset();
#ifdef DEV
		begin_stack = Exceptions::get_stack_trace();
#endif

		device.context_generator.generate(this);
		first_debug_log = true;

		if (!frame_resources)
		{
			frame_resources = device.get_frame_manager().begin_frame();
			owns_frame_resources = true;
		}
		auto proxy = frame_resources->get_storage();
		set_proxy(proxy);


		first_pipeline = nullptr;

		if (graphics) graphics->begin();
		if (compute) compute->begin();


		Transitions::begin();
		Eventer::begin(name);

		if (type != CommandListType::COPY)
		{
			compiler.set_descriptor_heaps(
				device.get_descriptor_heap_factory().get_cbv_srv_uav_heap().get(),
				device.get_descriptor_heap_factory().get_sampler_heap().get()
			);

			if (graphics)
			{
				graphics->set_signature(Layouts::DefaultLayout);
				graphics->set_proxy(proxy);
			}
			if (compute)
			{
				compute->set_signature(Layouts::DefaultLayout);
				compute->set_proxy(proxy);
			}
		}
	}

	void CommandList::invalidate_state()
	{
		current_pipeline = nullptr;
		if (graphics) { graphics->invalidate_signature(); graphics->invalidate_tables(); }
		if (compute)  { compute->invalidate_signature();  compute->invalidate_tables();  }

		// Record time, so this pushes a real Cmd (replayed in sequence right
		// after the func() call that prompted this) — not a live D3D12 call.
		compiler.set_descriptor_heaps(
			device.get_descriptor_heap_factory().get_cbv_srv_uav_heap().get(),
			device.get_descriptor_heap_factory().get_sampler_heap().get()
		);
	}


	void CommandList::end()
	{
		current_pipeline = nullptr;

		// Reserve the last operation's barriers_after point -- nothing follows
		// it to trigger the close in begin_op.
		end_op();

		if (graphics) graphics->end();
		if (compute) compute->end();

		Eventer::end();
		proxy->resolve_timers([&, this](const QueryType& type, uint64 from, uint64 to, QueryHeap::ptr heap)
			{
				ASSERT(from == 0);
				resolve_times(heap.get(), static_cast<uint>(to), [heap](std::span<uint64> data)
					{
						std::copy(data.begin(), data.end(), heap->read_back_data.begin());
					});
			});
		active = false;
		frame_resources->free_storage(proxy);

		// If this command list created its own frame_resources (nobody else shares it,
		// e.g. FrameGraph::start_list()), it's the sole owner and commits now. Shared
		// frame_resources (FrameGraph's current_frame) are committed once by the owner
		// after all passes for the frame have been compiled.
		if (owns_frame_resources)
			frame_resources->commit_descriptors_to_gpu();

		set_proxy(nullptr);
		if (graphics) graphics->set_proxy(nullptr);
		if (compute) compute->set_proxy(nullptr);
	}

	void CommandList::discard(HAL::Resource* resource)
	{
	}


	void GraphicsContext::begin()
	{
		reset();
	}

	void GraphicsContext::end()
	{
		index = HAL::Views::IndexBuffer();
		compiled_rt = CompiledRT();
		reset_tables();
	}

	void ComputeContext::begin()
	{
		reset();
	}

	void ComputeContext::end()
	{
		current_compute_root_signature = nullptr;
		reset_tables();
	}

	void GraphicsContext::on_execute()
	{
	}

	void ComputeContext::on_execute()
	{
	}


	void Sendable::on_done(std::function<void()> f)
	{
		on_execute_funcs.emplace_back(f);
	}

	// Compile a standalone list -- one that is not part of a FrameGraph batch.
	// It still goes through a group (of one), because that is what computes the
	// barriers and then replays the list; running either half directly here
	// would be a second, independent computation over the same command stream.
	void Sendable::compile()
	{
		if (active)
			end();

		CommandListGroup group;
		group.add(dynamic_cast<CommandList*>(this)->get_ptr());
		group.plan_resources();
		group.compile_transitions();
		group.compile();
	}

	FenceWaiter Sendable::execute(std::function<void()> f)
	{
		if (!compiler.is_compiled())
			Sendable::compile();

		if (f)
			on_execute_funcs.emplace_back(f);


		CommandListGroup group;
		group.add(dynamic_cast<CommandList*>(this)->get_ptr());
		auto fence = dynamic_cast<CommandList*>(this)->get_device().get_queue(type)->execute(group);

		return fence;
	}

	void Sendable::execute_and_wait(std::function<void()> f)
	{
		execute(f).wait();
	}


	void Eventer::insert_time(QueryHandle& handle, uint offset)
	{
		track_object(*handle.get_heap());
		compiler.insert_time(handle, offset);
	}

	void Eventer::resolve_times(QueryHeap* query_heap, uint32_t num_queries, std::function<void(std::span<uint64>)> f)
	{
		auto info = read_data(num_queries * sizeof(uint64), GPUEntityStorageInterface::default_align,
		                      static_cast<uint>(type));

		compiler.resolve_times(query_heap, num_queries, info);
		on_execute_funcs.emplace_back([info, f, num_queries]()
		{
			auto data = reinterpret_cast<uint64*>(info.get_cpu_data());
			f(std::span(data, num_queries));
		});
	}

	void GraphicsContext::on_set_signature(const RootSignature::ptr& s)
	{
		list->set_graphics_signature(s);
	}

	void GraphicsContext::set_heaps(DescriptorHeap::ptr& a, DescriptorHeap::ptr& b)
	{
		list->set_descriptor_heaps(a.get(), b.get());
	}


	void GraphicsContext::set_const_buffer(uint i, uint offset, uint v)
	{
		list->graphics_set_constant(i, offset, v);
	}

	void GraphicsContext::validate()
	{
		if constexpr (Debug::check_errors)
		{
			auto graphics = dynamic_cast<PipelineState*>(get_base().current_pipeline);
			if (graphics)
			{
				{
					auto& pipeline_formats = graphics->desc.rtv.rtv_formats;
					std::vector<HAL::Format> rtv_formats = compiled_rt.get_formats();

					// Once per pipeline: this runs per draw.
					static std::mutex reported_mutex;
					if (pipeline_formats != rtv_formats)
					{
						std::lock_guard g(reported_mutex);
						static std::set<std::string> reported;
						if (reported.insert(std::string(graphics->name)).second)
							Log::get() << "Wrong rendertarget format for pipeline " << graphics->name << Log::endl;
					}
				}


				{
					auto& pipeline_format = graphics->desc.rtv.ds_format;
					HAL::Format ds_format = compiled_rt.get_depth_format();

					static std::mutex reported_mutex;
					if (pipeline_format != ds_format)
					{
						std::lock_guard g(reported_mutex);
						static std::set<std::string> reported;
						if (reported.insert(std::string(graphics->name)).second)
							Log::get() << "Wrong depthstencil format for pipeline " << graphics->name << Log::endl;
					}
				}
			}
		}
	}

	// Every draw records the bound targets, for the same reason commit_tables
	// records bound tables on every command rather than only when dirty:
	// set_rtv records them only in the operation it opens, and set_pipeline
	// starts a new one. A draw in that new operation then had no usage for its
	// own render target, so for a texture the FrameGraph doesn't own the
	// barrier pass took set_rtv's clear as the last use and rested the target
	// right after it -- the draw ran with it in its resting layout (#1334,
	// SHADER_RESOURCE / COPY_DEST where RENDER_TARGET / DEPTH_WRITE is needed).
	void GraphicsContext::record_target_usage()
	{
		PROFILE(L"target_usage");

		const Handles::RTV& table_rtv = compiled_rt.table_rtv;
		const Handles::DSV& table_dsv = compiled_rt.table_dsv;

		for (uint i = 0; i < table_rtv.get_count(); i++)
			get_base().add_resource_usage(table_rtv[i].get_resource_info());
		if (table_dsv)
			get_base().add_resource_usage(table_dsv.get_resource_info());
	}

	// The clear value baked into the resource behind a bound view -- what a clear
	// uses when its caller passed none. A view that isn't bound (Null) gets zero.
	template<class View, class H>
	static vec4 resource_clear_value(const H& h)
	{
		if (auto* v = std::get_if<View>(&h.get_resource_info().view); v && v->resource)
			return v->resource->get_clear_value();
		return vec4(0, 0, 0, 0);
	}

	void GraphicsContext::set_rtv(const CompiledRT& rt, RTOptions options, std::optional<float> depth, std::optional<uint> stencil, std::optional<vec4> clear_color)
	{
		compiled_rt = rt;
		const Handles::RTV& table_rtv = rt.table_rtv;
		const Handles::DSV& table_dsv = rt.table_dsv;

		// Changing the render target ends the batch: see Transitions::break_op.
		// Before pre_command, so the begin_op inside it is the call that opens
		// the new operation and stamps it with the right class -- the RTV
		// usages and clears recorded below then land in that new operation
		// rather than in the run being closed.
		get_base().break_op();

		{ PROFILE(L"pre_command"); base.pre_command<false, false>(*this, BarrierSync::DRAW); }

		{ PROFILE(L"rt_transitions");
		for (uint i = 0; i < table_rtv.get_count(); i++)
			get_base().add_resource_usage(table_rtv[i].get_resource_info());
		if (table_dsv)
			get_base().add_resource_usage(table_dsv.get_resource_info());
		}

		if (check(options & RTOptions::SetHandles))
			list->set_rtv(table_rtv.get_count(), table_rtv, table_dsv);

		if (check(options & RTOptions::ClearColor))
		{
			for (uint i = 0; i < table_rtv.get_count(); i++)
				list->clear_rtv(table_rtv[i], clear_color ? *clear_color : resource_clear_value<Views::RenderTarget>(table_rtv[i]));
		}

		if (table_dsv && check(options & (RTOptions::ClearStencil | RTOptions::ClearDepth)))
		{
			const vec4 baked = resource_clear_value<Views::DepthStencil>(table_dsv[0]);
			list->clear_depth_stencil(table_dsv[0], check(options & RTOptions::ClearDepth),
			                          check(options & RTOptions::ClearStencil),
			                          depth ? *depth : baked.x, stencil ? (uint8)*stencil : (uint8)baked.y);
		}

		{ PROFILE(L"post_command"); base.post_command<false, false>(*this, BarrierSync::DRAW); }
		uint2 size;


		if (table_rtv)
		{
			auto& view = std::get<HAL::Views::RenderTarget>(table_rtv.get_resource_info().view);

			std::visit(overloaded{
				           [&](const HAL::Views::RenderTarget::Buffer& buffer)
					           {
					           ASSERT(false);
					           std::unreachable();
					           },
				           [&](const HAL::Views::RenderTarget::Texture1D& texture_1d)
				           {
					           size = view.resource->get_desc().as_texture().get_size(texture_1d.mip_slice).xy;
				           },
				           [&](const HAL::Views::RenderTarget::Texture1DArray& texture_1d_array)
				           {
					           size = view.resource->get_desc().as_texture().get_size(texture_1d_array.mip_slice).xy;
				           },
				           [&](const HAL::Views::RenderTarget::Texture2D& texture_2d)
				           {
					           size = view.resource->get_desc().as_texture().get_size(texture_2d.mip_slice).xy;
				           },
				           [&](const HAL::Views::RenderTarget::Texture2DArray& texture_2d_array)
				           {
					           size = view.resource->get_desc().as_texture().get_size(texture_2d_array.mip_slice).xy;
				           },
				           [&](const HAL::Views::RenderTarget::Texture3D& texture_3d)
				           {
					           size = view.resource->get_desc().as_texture().get_size(texture_3d.mip_slice).xy;
				           },
				           [&](const HAL::Views::RenderTarget::Texture2DMS& texture_2d_ms)
					           {
					           ASSERT(false);
					           std::unreachable();
					           },
				           [&](const HAL::Views::RenderTarget::Texture2DMSArray& texture_2d_ms_array)
					           {
					           ASSERT(false);
					           std::unreachable();
					           },
				           [&](auto other)
					           {
					           ASSERT(false);
					           std::unreachable();
					           }
			           }, view.view);
		}
		else if (table_dsv)
		{
			auto& view = std::get<HAL::Views::DepthStencil>(table_dsv.get_resource_info().view);

			std::visit(overloaded{
				           [&](const HAL::Views::DepthStencil::Texture1D& texture_1d)
				           {
					           size = view.resource->get_desc().as_texture().get_size(texture_1d.mip_slice).xy;
				           },
				           [&](const HAL::Views::DepthStencil::Texture1DArray& texture_1d_array)
				           {
					           size = view.resource->get_desc().as_texture().get_size(texture_1d_array.mip_slice).xy;
				           },
				           [&](const HAL::Views::DepthStencil::Texture2D& texture_2d)
				           {
					           size = view.resource->get_desc().as_texture().get_size(texture_2d.mip_slice).xy;
				           },
				           [&](const HAL::Views::DepthStencil::Texture2DArray& texture_2d_array)
				           {
					           size = view.resource->get_desc().as_texture().get_size(texture_2d_array.mip_slice).xy;
				           },
				           [&](const HAL::Views::DepthStencil::Texture2DMS& texture_2d_ms)
					           {
					           ASSERT(false);
					           std::unreachable();
					           },
				           [&](const HAL::Views::DepthStencil::Texture2DMSArray& texture_2d_ms_array)
					           {
					           ASSERT(false);
					           std::unreachable();
					           },
				           [&](auto other)
					           {
					           ASSERT(false);
					           std::unreachable();
					           }
			           }, view.view);
		}

		if (size.x)
		{
			if (check(options & RTOptions::SetViewport))
			{
				std::vector<HAL::Viewport> vps(1);
				vps[0].size = size;
				vps[0].pos = {0, 0};
				vps[0].depths = {0, 1};

				set_viewports(vps);
			}

			if (check(options & RTOptions::SetScissors))
			{
				sizer_long scissors = {0, 0, size.x, size.y};
				set_scissors(scissors);
			}
		}
	}

	void GraphicsContext::draw(uint vertex_count, uint vertex_offset, uint instance_count, uint instance_offset)
	{
		PROFILE_GPU(L"draw");

		base.pre_command<false, true>(*this, BarrierSync::DRAW);
		list->draw(vertex_count, vertex_offset, instance_count, instance_offset);
		base.post_command<false, true>(*this, BarrierSync::DRAW);
	}

	void GraphicsContext::draw_indexed(uint index_count, uint index_offset, uint vertex_offset, uint instance_count,
	                                   uint instance_offset)
	{
		if (instance_count == 0) return;
		PROFILE_GPU(L"draw_indexed");
		base.pre_command<false, true>(*this, BarrierSync::DRAW);

		get_base().add_resource_usage(index.resource, ResourceStates::INDEX_BUFFER);
		list->set_index_buffer(index);

		list->draw_indexed(index_count, index_offset, vertex_offset, instance_count, instance_offset);
		base.post_command<false, true>(*this, BarrierSync::DRAW);
	}

	void GraphicsContext::dispatch_mesh(DispatchMeshArguments args)
	{
		dispatch_mesh(ivec3{args.thread_group_count_x, args.thread_group_count_y, args.thread_group_count_z});
	}

	void GraphicsContext::dispatch_mesh(ivec3 v)
	{
		PROFILE_GPU(L"dispatch_mesh");
		base.pre_command<false, true>(*this, BarrierSync::DRAW);
		list->dispatch_mesh(v);
		base.post_command<false, true>(*this, BarrierSync::DRAW);
	}


	void GraphicsContext::clear_depth_rects(std::vector<sizer_long> rects, float depth)
	{
		if (compiled_rt.table_dsv)
			list->clear_depth_rects(compiled_rt.table_dsv[0], depth, rects);
	}

	void GraphicsContext::set_scissors(sizer_long rect)
	{
		list->set_scissors(rect);
	}

	void GraphicsContext::set_scissors(std::vector<sizer_long> rects)
	{
		list->set_scissors(rects);
	}

	void GraphicsContext::set_viewports(std::vector<Viewport> viewports)
	{
		this->viewports = viewports;
		list->set_viewports(viewports);
	}

	void GraphicsContext::set_scissor(sizer_long rect)
	{
		list->set_scissors(rect);
	}

	void GraphicsContext::set_viewport(Viewport v)
	{
		this->viewports.resize(1);
		this->viewports[0] = v;

		set_viewports(viewports);
	}

	void GraphicsContext::set_viewport(vec4 v)
	{
		this->viewports.resize(1);
		this->viewports[0].pos.x = v.x;
		this->viewports[0].pos.y = v.y;
		this->viewports[0].size.x = v.z;
		this->viewports[0].size.y = v.w;
		this->viewports[0].depths = {0, 1};
		set_viewports(viewports);
	}

	void CopyContext::update_buffer(Resource::ptr resource, uint64 offset, const char* data, uint64 size)
	{
		update_buffer(resource.get(), offset, data, size);
	}

	void CopyContext::update_buffer(Resource* resource, uint64 offset, const char* data, uint64 size)
	{
		base.pre_command<false, false>(*this, BarrierSync::COPY);

		base.add_resource_usage(resource, ResourceStates::COPY_DEST);

		auto info = base.place_data(size);
		std::memcpy(info.get_cpu_data(), data, size);
		list->copy_buffer(resource, offset, info.resource, info.resource_offset, size);
		base.post_command<false, false>(*this, BarrierSync::COPY);;
	}


	void CopyContext::update_buffer_batch(Resource* resource, std::span<const BufferWrite> writes)
	{
		std::vector<const BufferWrite*> order;
		order.reserve(writes.size());
		for (const BufferWrite& write : writes)
			if (!write.bytes.empty())
				order.push_back(&write);
		if (order.empty())
			return;

		// Sorted by destination so neighbours can merge; but a copy order only matters when writes overlap, and then the
		// given order is the one that decides, so such a batch is copied as given, unmerged.
		std::vector<const BufferWrite*> sorted = order;
		std::stable_sort(sorted.begin(), sorted.end(), [](const BufferWrite* a, const BufferWrite* b) { return a->offset < b->offset; });
		bool overlap = false;
		for (size_t i = 1; i < sorted.size() && !overlap; i++)
			overlap = sorted[i]->offset < sorted[i - 1]->offset + sorted[i - 1]->bytes.size();
		if (!overlap)
			order = std::move(sorted);

		base.pre_command<false, false>(*this, BarrierSync::COPY);
		base.add_resource_usage(resource, ResourceStates::COPY_DEST);

		// One upload allocation per chunk, not per batch: a batch can be every page of a freshly loaded scene, and the
		// upload allocator sizes are 32-bit and meant for per-frame amounts.
		constexpr uint64 chunk_bytes = 16ull * 1024 * 1024;

		for (size_t first = 0; first < order.size();)
		{
			size_t last = first;
			uint64 chunk = 0;
			do
				chunk += order[last++]->bytes.size();
			while (last < order.size() && chunk + order[last]->bytes.size() <= chunk_bytes);

			auto info = base.place_data(chunk);
			std::byte* cpu = info.get_cpu_data();

			uint64 run_dest = 0, run_source = 0, run_size = 0, used = 0;
			auto flush = [&]
			{
				if (run_size)
					list->copy_buffer(resource, run_dest, info.resource, info.resource_offset + run_source, run_size);
				run_size = 0;
			};
			for (size_t i = first; i < last; i++)
			{
				const BufferWrite* write = order[i];
				std::memcpy(cpu + used, write->bytes.data(), write->bytes.size());
				if (run_size && !overlap && run_dest + run_size == write->offset)
				{
					run_size += write->bytes.size();
				}
				else
				{
					flush();
					run_dest = write->offset;
					run_source = used;
					run_size = write->bytes.size();
				}
				used += write->bytes.size();
			}
			flush();

			first = last;
		}

		base.post_command<false, false>(*this, BarrierSync::COPY);
	}

	void CopyContext::update_texture(Resource::ptr resource, ivec3 offset, ivec3 box, uint sub_resource,
	                                 const char* data, uint row_stride, uint slice_stride)
	{
		update_texture(resource.get(), offset, box, sub_resource, data, row_stride, slice_stride);
	}

	void CopyContext::update_texture(Resource* resource, ivec3 offset, ivec3 box, uint sub_resource, const char* data,
	                                 uint row_stride, uint slice_stride)
	{
		base.pre_command<false, false>(*this, BarrierSync::COPY);

		base.add_resource_usage(resource, ResourceStates::COPY_DEST, sub_resource);
		auto layout = base.get_device().get_texture_layout(resource->get_desc(), sub_resource, box);
		auto info = base.place_data(layout.size, layout.alignment);

		{
			// Only each row's real bytes are read: a source in the footprint file layout ends at the last row's real
			// bytes, not at a full pitch, so copying whole pitches would run past the end of the caller's data.
			const uint64 row_bytes = resource->get_desc().as_texture().format.surface_info({ static_cast<uint>(box.x), static_cast<uint>(box.y) }).row_bytes;
			const uint64 src_slice = slice_stride ? slice_stride : uint64(row_stride) * layout.rows_count;
			const auto* src = reinterpret_cast<const std::byte*>(data);
			std::byte* dst = info.get_cpu_data();
			const uint depth = static_cast<uint>(box.z);

			if (depth > 0 && layout.row_stride == row_stride && layout.slice_stride == src_slice)
				std::memcpy(dst, src, uint64(layout.slice_stride) * (depth - 1) + uint64(layout.row_stride) * (layout.rows_count - 1) + row_bytes);
			else
				for (uint z = 0; z < depth; ++z)
					for (uint y = 0; y < layout.rows_count; ++y)
						std::memcpy(dst + uint64(layout.slice_stride) * z + uint64(layout.row_stride) * y,
						            src + src_slice * z + uint64(row_stride) * y,
						            row_bytes);
		}


		list->update_texture(resource, offset, box, sub_resource, info, layout);
		if constexpr (Debug::check_errors)
			TEST(base.get_device(), base.get_device().get_device_removed_reason());
		base.post_command<false, false>(*this, BarrierSync::COPY);
	}

	std::future<bool> CopyContext::read_texture(Resource::ptr resource, ivec3 offset, ivec3 box, uint sub_resource,
	                                            std::function<void(std::span<std::byte>, TextureFootprint)> f)
	{
		return read_texture(resource.get(), offset, box, sub_resource, f);
	}

	std::future<bool> CopyContext::read_texture(const Resource* resource, ivec3 offset, ivec3 box, uint sub_resource,
	                                            std::function<void(std::span<std::byte>, TextureFootprint)> f)
	{
		base.pre_command<false, false>(*this, BarrierSync::COPY);

		base.add_resource_usage(resource, ResourceStates::COPY_SOURCE, sub_resource);

		auto layout = base.get_device().get_texture_layout(resource->get_desc(), sub_resource, box);
		auto info = base.read_data(layout.size, layout.alignment, static_cast<uint>(base.get_type()));
		list->read_texture(resource, offset, box, sub_resource, info, layout);

		if constexpr (Debug::check_errors)
			TEST(base.get_device(), base.get_device().get_device_removed_reason());
		auto result = std::make_shared<std::promise<bool>>();
		base.on_execute_funcs.push_back([result, info, f, layout]()
		{
			f({info.get_cpu_data(), info.size}, layout);
			result->set_value(true);
		});

		base.post_command<false, false>(*this, BarrierSync::COPY);

		return result->get_future();
	}

	std::future<bool> CopyContext::read_texture(const HAL::Resource* resource, uint sub_resource,
	                                            std::function<void(std::span<std::byte>, TextureFootprint)> f)
	{
		base.pre_command<false, false>(*this, BarrierSync::COPY);
		base.add_resource_usage(resource, ResourceStates::COPY_SOURCE, sub_resource);

		auto layout = base.get_device().get_texture_layout(resource->get_desc(), sub_resource);
		auto info = base.read_data(layout.size, layout.alignment, static_cast<uint>(base.get_type()));
		list->read_texture(resource, 0, resource->get_desc().as_texture().get_size(sub_resource), sub_resource, info,
		                   layout);

		if constexpr (Debug::check_errors)
			TEST(base.get_device(), base.get_device().get_device_removed_reason());
		auto result = std::make_shared<std::promise<bool>>();
		base.on_execute_funcs.push_back([result, info, f, layout]()
		{
			f({info.get_cpu_data(), info.size}, layout);
			result->set_value(true);
		});

		base.post_command<false, false>(*this, BarrierSync::COPY);

		return result->get_future();
	}

	std::future<bool> CopyContext::read_tiles(const HAL::Resource* resource, uint3 first_tile, uint3 tile_count, uint sub_resource,
	                                          std::function<void(std::span<std::byte>)> f)
	{
		constexpr uint64 tile_bytes = 64 * 1024;

		base.pre_command<false, false>(*this, BarrierSync::COPY);
		base.add_resource_usage(resource, ResourceStates::COPY_SOURCE, sub_resource);

		const uint64 size = uint64(tile_count.x) * tile_count.y * tile_count.z * tile_bytes;
		auto info = base.read_data(size, tile_bytes, static_cast<uint>(base.get_type()));
		list->read_tiles(resource, first_tile, tile_count, sub_resource, info);

		if constexpr (Debug::check_errors)
			TEST(base.get_device(), base.get_device().get_device_removed_reason());
		auto result = std::make_shared<std::promise<bool>>();
		base.on_execute_funcs.push_back([result, info, f]()
		{
			f({info.get_cpu_data(), info.size});
			result->set_value(true);
		});

		base.post_command<false, false>(*this, BarrierSync::COPY);

		return result->get_future();
	}

	void CopyContext::write_tiles(const HAL::Resource* resource, uint3 first_tile, uint3 tile_count, uint sub_resource, std::span<const std::byte> data)
	{
		constexpr uint64 tile_bytes = 64 * 1024;
		ASSERT(data.size() == uint64(tile_count.x) * tile_count.y * tile_count.z * tile_bytes);

		base.pre_command<false, false>(*this, BarrierSync::COPY);
		base.add_resource_usage(resource, ResourceStates::COPY_DEST, sub_resource);

		auto info = base.place_data(data.size(), tile_bytes);
		std::memcpy(info.get_cpu_data(), data.data(), data.size());
		list->write_tiles(resource, first_tile, tile_count, sub_resource, info);

		base.post_command<false, false>(*this, BarrierSync::COPY);
	}

	std::future<bool> CopyContext::read_buffer(Resource* resource, uint64 offset, uint64 size,
	                                           std::function<void(std::span<std::byte>)> f)
	{
		auto result = std::make_shared<std::promise<bool>>();

		if (size == 0)
		{
			f({});
			result->set_value(true);
			return result->get_future();
		}

		base.pre_command<false, false>(*this, BarrierSync::COPY);

		base.add_resource_usage(resource, ResourceStates::COPY_SOURCE);

		auto info = base.read_data(size, GPUEntityStorageInterface::default_align, static_cast<uint>(base.get_type()));
		list->copy_buffer(info.resource, info.resource_offset, resource, offset, size);
		if constexpr (Debug::check_errors)
			TEST(base.get_device(), base.get_device().get_device_removed_reason());
		base.on_execute_funcs.push_back([result, info, f, size]()
		{
			f({reinterpret_cast<std::byte*>(info.get_cpu_data()), size});
			result->set_value(true);
		});

		base.post_command<false, false>(*this, BarrierSync::COPY);

		return result->get_future();
	}

	std::future<bool> CopyContext::read_query(std::shared_ptr<QueryHeap>& query_heap, unsigned int offset,
	                                          unsigned int size, std::function<void(std::span<std::byte>)> f)
	{
		if (size == 0)
		{
			auto result = std::make_shared<std::promise<bool>>();
			f({});
			result->set_value(true);
			return result->get_future();
		}

		auto info = base.read_data(size, GPUEntityStorageInterface::default_align, static_cast<uint>(base.get_type()));
		ASSERT(false);
		if constexpr (Debug::check_errors)
			TEST(base.get_device(), base.get_device().get_device_removed_reason());
		auto result = std::make_shared<std::promise<bool>>();
		base.on_execute_funcs.push_back([result, info, f, size]()
		{
			f({reinterpret_cast<std::byte*>(info.get_cpu_data()), size});
			result->set_value(true);
		});
		return result->get_future();
	}

	void CommandList::on_execute()
	{
		for (auto&& t : on_execute_funcs)
			t();

		if (graphics) graphics->on_execute();
		if (compute) compute->on_execute();

		on_execute_funcs.clear();

		Eventer::reset();

		Transitions::on_execute();
		frame_resources = nullptr;

		free_tracked_objects();

		device.context_generator.free(this);
	}


			// Grow this list's operation sequence: a run of same-class work stays
			// ONE CmdListOperation, so only a change of class appends a new one.
			//
			// Reserves the barrier points as it goes, which is what fixes their
			// POSITION in the command stream (the groups themselves are filled
			// in later): the outgoing operation's barriers_after closes right
			// after its last command, then the new operation's barriers_before
			// opens immediately ahead of its first. Recording a list therefore
			// produces
			//     [op0.before] op0 cmds [op0.after] [op1.before] op1 cmds ...
			void Transitions::begin_op(BarrierSync op)
			{
				// Counts commands, not operations -- a run of same-class work
				// merges below but each call is still a distinct dispatch/draw.
				op_step++;

				// A CLOSED operation must never be grown. end_op() has already
				// reserved its barriers_after point, and its barriers_before was
				// reserved when it was created -- so work appended now lands
				// AFTER both, and the barriers meant to bracket that work sit in
				// front of it instead.
				//
				// This is not hypothetical: transition_to() closes its operation
				// (it runs after CommandList::end()), and the FrameGraph debugger
				// appends a thumbnail dispatch from FrameContext::end() after
				// exactly that. Merging put the thumbnail's
				// SHADER_RESOURCE->UNORDERED_ACCESS transition AND the rest back
				// to SHADER_RESOURCE both ahead of the dispatch, which then ran
				// against SHADER_RESOURCE (GBV #1358).
				//
				// break_op's own emptiness guard cannot catch this: it keys on
				// op_step, which counts COMMANDS, and transition_to records a
				// usage without one.
				if (!force_new_op && !operations.empty() && operations.back().type == op
					&& !operations.back().closed)
					return;                                      // same class -> keep growing

				force_new_op = false;

				end_op();

				auto& operation = operations.emplace_back(type, op, static_cast<uint>(operations.size()));
				compiler.func_barrier(&operation.barriers_before, operation.index, false, operation.type);
				op_first_step = op_step;
			}

			void Transitions::split_op()
			{
				if (operations.empty()) return;

				const BarrierSync op = operations.back().type;

				end_op();

				auto& operation = operations.emplace_back(type, op, static_cast<uint>(operations.size()));
				compiler.func_barrier(&operation.barriers_before, operation.index, false, operation.type);
				op_first_step = op_step;
			}

			void Transitions::break_op()
			{
				// Nothing recorded into the current operation yet -- it already
				// IS the fresh one the caller wants, and breaking would strand
				// an empty operation with two reserved barrier points.
				if (operations.empty() || op_step == op_first_step) return;

				// DEFERRED, not an immediate split: the new operation's class
				// must come from the next command, not from the one being
				// closed. set_pipeline runs BEFORE the following draw's
				// pre_command, so splitting here would create an operation of
				// the OUTGOING class -- switching a compute run to a graphics
				// one would leave an empty COMPUTE operation behind. Letting
				// begin_op honour the flag makes it pick the right class.
				force_new_op = true;
			}

			// Close the operation currently at the back, reserving the point its
			// barriers_after will be emitted at. Idempotent-by-position: only the
			// transition from one operation to the next (or to end of list) calls
			// it, so a group is never reserved twice.
			void Transitions::end_op()
			{
				if (operations.empty()) return;

				// Idempotent: reserving the same barriers_after twice emits that
				// group twice, and the second run's LayoutBefore is stale by
				// definition. CommandList::end() closes the final operation, and
				// anything appending afterwards (process_transitions) would
				// otherwise close it a second time.
				auto& operation = operations.back();
				if (operation.closed) return;
				operation.closed = true;

				compiler.func_barrier(&operation.barriers_after, operation.index, true, operation.type);
			}

			void Transitions::transition_present(const HAL::Resource* resource_ptr)
			{
				begin_op(BarrierSync::NONE);
				add_resource_usage(resource_ptr, { BarrierSync::NONE, BarrierAccess::NO_ACCESS, TextureLayout::PRESENT }, all_subresources);
			}


			void Transitions::begin_external_op(BarrierSync op)
			{
				// begin_op without its merge check: a run of same-class work
				// merges by design, but external work must be its own operation
				// or its barriers would be hoisted in front of unrelated commands
				// that happen to share the class.
				end_op();

				auto& operation = operations.emplace_back(type, op, static_cast<uint>(operations.size()));
				compiler.func_barrier(&operation.barriers_before, operation.index, false, operation.type);
			}

			void Transitions::transition_to(const HAL::Resource* resource, ResourceState state)
			{
				// NO new operation. The state goes into the LATEST operation's
				// barriers_after, which is precisely what that group is for:
				// "when this operation is done, leave the resource here".
				//
				// A new operation used to be created for exactly one reason --
				// to guarantee the transition landed after the work already
				// recorded. barriers_after gives that ordering directly, without
				// an operation per rested resource, each carrying two reserved
				// barrier points.
				//
				// The usage itself is still recorded (marked after_op), and that
				// matters: it is what puts the resource in the operation's state
				// map and gives it a last_use. Replacing it with a standalone
				// declaration was tried (2026-09-01) and cost 8344 x #1334 plus
				// 1043 x #1417, because nothing linked the resource across groups
				// any more.
				if (operations.empty())
					begin_op(BarrierSync::NONE);

				const uint op_index = operations.back().index;

				use_resource(resource);
				track_object(*const_cast<HAL::Resource*>(resource));

				auto& usages = const_cast<HAL::Resource*>(resource)->get_state(this).operations[op_index];
				usages.emplace_back(all_subresources, state);
				usages.back().step     = op_step;
				usages.back().after_op = true;

				// Close it: its barriers_after now carries a trailing state, so
				// nothing more may be appended to this operation. begin_op refuses
				// to merge into a closed operation, so later work opens a new one
				// and lands after these barriers rather than in front of them.
				end_op();
			}

			void Transitions::transition_to_rest(const HAL::Resource* resource)
			{
				transition_to(resource, state_at_rest(resting_layout(resource)));
			}


			void Transitions::add_resource_usage(const ResourceInfo& info, BarrierSync operation, bool whole_resource )
			{
				if (!info.is_valid()) return;
				ResourceState target_state;//= ResourceState::COMMON;

				// The queue-wide shading class below would otherwise erase it:
				// HAL's ALL_SHADING does not include RAYTRACING, and a DXR
				// dispatch's bindings synced as compute are not waited on.
				const bool raytracing = operation == BarrierSync::RAYTRACING;


				if (std::holds_alternative<HAL::Views::ShaderResource>(info.view))
				{
					if (type == CommandListType::DIRECT)
					{
						operation = raytracing ? BarrierSync::RAYTRACING : BarrierSync::ALL_SHADING;
					}

					if (is_compute_queue(type))
					{
						operation = raytracing ? BarrierSync::RAYTRACING : BarrierSync::COMPUTE_SHADING;
					}

					target_state = { operation, BarrierAccess::SHADER_RESOURCE, TextureLayout::SHADER_RESOURCE };  //TODO BarrierSync::ALL

				}
				else 	if (std::holds_alternative<HAL::Views::UnorderedAccess>(info.view))
				{
					//ASSERT( operation != BarrierSync::NONE);

					if (type == CommandListType::DIRECT)
					{
						operation = raytracing ? BarrierSync::RAYTRACING : BarrierSync::ALL_SHADING;
					}

					if (is_compute_queue(type))
					{
						operation = raytracing ? BarrierSync::RAYTRACING : BarrierSync::COMPUTE_SHADING;
					}

					target_state = { operation, BarrierAccess::UNORDERED_ACCESS, TextureLayout::UNORDERED_ACCESS };  //TODO BarrierSync::ALL
				}
				else 	if (std::holds_alternative<HAL::Views::RenderTarget>(info.view))
				{
					target_state = ResourceStates::RENDER_TARGET;
				}
				else 	if (std::holds_alternative<HAL::Views::DepthStencil>(info.view))
				{
					target_state = ResourceStates::DEPTH_STENCIL;

				}
				else if (std::holds_alternative<HAL::Views::ConstantBuffer>(info.view))
				{
					if (type == CommandListType::DIRECT)
					{
						operation = raytracing ? BarrierSync::RAYTRACING : BarrierSync::ALL_SHADING;
					}

					if (is_compute_queue(type))
					{
						operation = raytracing ? BarrierSync::RAYTRACING : BarrierSync::COMPUTE_SHADING;
					}

					target_state = { operation, BarrierAccess::CONSTANT_BUFFER, TextureLayout::UNDEFINED };  //TODO BarrierSync::ALL

				}
				else ASSERT(false);

				auto resource= 		 info.get_resource();

		if (!resource->frame_graph_managed)
			track_object(*const_cast<Resource*>(resource));

		if (resource->get_heap_type() == HeapType::DEFAULT || resource->get_heap_type() == HeapType::RESERVED)
		{
			use_resource(resource);

			// Record the VIEW, not its expanded subresource list. The view
			// already names its mip/array/plane range, so expanding it here
			// would pay a per-subresource cost on every bind for information
			// that can be recovered later, once, only for resources that
			// actually need a barrier.
			//
			// [Barrier = ALL] drops the view entirely and records a bare
			// whole-resource use: there is then no range to expand at all, so
			// the resource stays on compile_transitions' single
			// current[all_subresources] entry instead of diverging into one
			// per slice.
			record_usage(resource, whole_resource
				? HAL::OperationUsage(all_subresources, target_state)
				: HAL::OperationUsage(&info, target_state));
		}
			}

	void Transitions::add_resource_usage(const Resource::ptr& resource, ResourceState to, uint subres)
	{
		add_resource_usage(resource.get(), to, subres);
	}

	bool Transitions::would_split(const Resource* resource, bool uav_involved) const
	{
		if (!resource || operations.empty()) return false;

		const uint op_index = operations.back().index;

		auto& tracked = const_cast<Resource*>(resource)->get_state(const_cast<Transitions*>(this));

		auto it = tracked.operations.find(op_index);
		if (it == tracked.operations.end()) return false;

		for (const auto& prev : it->second)
		{
			if (prev.step == op_step) continue;
			if (!uav_involved && !check(prev.state.access & BarrierAccess::UNORDERED_ACCESS)) continue;
			return true;
		}

		return false;
	}

	void Transitions::use_resource(const Resource* resource)
	{
		auto& state = const_cast<Resource*>(resource)->get_state(this);
		if (!state.listed)
		{
			state.listed = true;
			used_resources.emplace_back(const_cast<Resource*>(resource));
		}
	}

	// Append one use of `resource` to the operation currently being recorded.
	// Cheap by construction: a lookup of this resource's per-list state and a
	// push_back. No state comparison, no barrier decision, no subresource
	// expansion -- all of that happens later, once, over the recorded
	// operations.
	void Transitions::record_usage(const Resource* resource, const HAL::OperationUsage& usage)
	{
		// A usage always belongs to an operation. Paths that transition a
		// resource without issuing GPU work through pre_command -- the upload
		// flush, and other direct add_resource_usage callers -- never open one,
		// so open it here. Without this the usage is recorded against operation
		// 0 while `operations` stays empty, and the barrier pass indexes off the
		// end of it.
		if (operations.empty())
			begin_op(BarrierSync::NONE);

		uint op_index = operations.back().index;

		auto& state = const_cast<Resource*>(resource)->get_state(this);

		// Every use that can change the contents. Recorded, not executed, is enough: a copy of the contents kept
		// elsewhere is given up as soon as a write is on its way.
		const BarrierAccess writes = BarrierAccess::COPY_DEST | BarrierAccess::UNORDERED_ACCESS | BarrierAccess::RENDER_TARGET
			| BarrierAccess::DEPTH_STENCIL_WRITE | BarrierAccess::RESOLVE_DEST | BarrierAccess::STREAM_OUTPUT
			| BarrierAccess::RAYTRACING_ACCELERATION_STRUCTURE_WRITE;
		if (check(usage.state.access & writes))
			resource->note_write();

		// Unordered access is the one case where re-touching a resource inside
		// a single operation is a real hazard: two dispatches writing the same
		// UAV (or one writing and the next reading it) must be ordered, and the
		// state does not change to signal it. Render-target and depth writes are
		// ordered by the pipeline, so they are deliberately not included.
		//
		// `step` is what separates "bound twice for the same dispatch" -- which
		// is fine, those binds merge -- from "touched again by a later dispatch
		// in the same run", which needs the operation split so a barrier can sit
		// between the two halves.
		const bool uav_involved = check(usage.state.access & BarrierAccess::UNORDERED_ACCESS);

		bool need_split = false;

		for (const auto& prev : state.operations[op_index])
		{
			if (prev.step == op_step) continue;   // same dispatch, just another bind
			if (!uav_involved && !check(prev.state.access & BarrierAccess::UNORDERED_ACCESS)) continue;

			need_split = true;
			break;
		}

		// KNOWN DEFECT, deliberately left as-is for now.
		//
		// The split is per-resource and happens mid-commit_tables, which records
		// one dispatch's resources one at a time. A hazard found on the fifth
		// resource splits an operation the first four are already sitting in, so
		// a SINGLE dispatch's binds end up straddling two operations: the
		// stragglers are bracketed by the OLD operation's barriers -- transitioned
		// for it, then rested at its end -- before the dispatch that uses them
		// runs.
		//
		// Measured: the FrameGraph debugger's thumbnails get their
		// SHADER_RESOURCE->UNORDERED_ACCESS and the rest back to SHADER_RESOURCE
		// around operation N while their dispatch sits in operation N+1, so the
		// dispatch runs against SHADER_RESOURCE (GBV #1358).
		//
		// Migrating the current step's usages to the new operation was tried
		// (2026-09-01) and is NOT the fix: moving a resource's first appearance
		// between operations changes what the group derives as its entry state,
		// which cost 264 x #1334 ('GBuffer_Speed' on 'ScreenReflection' declaring
		// LayoutBefore=SHADER_RESOURCE against an actual COMMON). The hazard has
		// to be detected BEFORE any of the command's binds are recorded -- i.e.
		// scanned in pre_command ahead of commit_tables -- not repaired after.
		if (need_split)
		{
			split_op();
			op_index = operations.back().index;
		}

		auto& usages = state.operations[op_index];
		usages.push_back(usage);
		usages.back().step = op_step;
	}

	void Transitions::add_resource_usage(const Resource* resource, ResourceState to, uint subres)
	{
		if (!resource) return;

		if (!resource->frame_graph_managed)
			track_object(*const_cast<Resource*>(resource));

		if (resource->get_heap_type() == HeapType::DEFAULT || resource->get_heap_type() == HeapType::RESERVED)
		{
			use_resource(resource);

			// No view here -- the subresource is named directly (copies, and
			// anything else that transitions a resource without binding it).
			record_usage(resource, HAL::OperationUsage(subres, to));
		}
	}


	void Transitions::set_entry_state(const HAL::Resource* resource, ResourceState state)
	{
		auto& tracked = const_cast<Resource*>(resource)->get_state(this);
		tracked.has_entry_state = true;
		tracked.entry_state     = state;
	}

	std::optional<ResourceState> Transitions::get_exit_state(const HAL::Resource* resource) const
	{
		auto& tracked = const_cast<Resource*>(resource)->get_state(const_cast<Transitions*>(this));
		if (tracked.operations.empty()) return std::nullopt;

		// operations is ordered by index, so the last entry is the last
		// operation, and its last usage is the one that leaves the resource
		// where it ends up.
		const auto& usages = tracked.operations.rbegin()->second;
		if (usages.empty()) return std::nullopt;

		return usages.back().state;
	}

	std::optional<ResourceState> Transitions::get_first_use_state(const HAL::Resource* resource) const
	{
		auto& tracked = const_cast<Resource*>(resource)->get_state(const_cast<Transitions*>(this));
		if (tracked.operations.empty()) return std::nullopt;

		// Mirror of get_exit_state: ordered map, so the FIRST entry is the
		// earliest operation, and its first usage is the state this list needs
		// the resource to already be in when it starts.
		const auto& usages = tracked.operations.begin()->second;
		if (usages.empty()) return std::nullopt;

		return usages.front().state;
	}

	void Transitions::alias_begin(HAL::Resource* resource)
	{
		resource->get_state(this).alias_ended = false;
		track_object(*resource);

		// The aliased-into resource has no meaningful contents -- its first use
		// is entered from UNKNOWN with a discard. compile_transitions already
		// does that for a virgin resource, so re-arm the flag here.
		//
		// BOTH flags, because they gate different halves of that and only
		// re-arming `virgin` produced a barrier from UNDEFINED with no DISCARD:
		// `virgin` decides the before-state (from_undefined), while
		// `initialized` decides whether the first write carries the discard.
		// Left initialized, the resource claims UNDEFINED and then preserves
		// contents that are another resource's memory.
		resource->virgin = true;
		resource->initialized = false;
	}

	void Transitions::alias_end(HAL::Resource* resource)
	{
		track_object(*resource);


		// End-of-aliasing barriers belong in the operation's barriers_after --
		// that group is reserved and waiting, not wired up yet.
		resource->get_state(this).alias_ended = true;

	}


	void CopyContext::copy_buffer(Resource* dest, uint64 dest_offset, Resource* source, uint64 source_offset, uint64 size)
	{
		base.pre_command<false, false>(*this, BarrierSync::COPY);

		base.add_resource_usage(source, ResourceStates::COPY_SOURCE);
		base.add_resource_usage(dest, ResourceStates::COPY_DEST);


		list->copy_buffer(dest, dest_offset, source, source_offset, size);
		base.post_command<false, false>(*this, BarrierSync::COPY);
	}

	void CopyContext::copy_resource(Resource* dest, Resource* source)
	{
		base.pre_command<false, false>(*this, BarrierSync::COPY);

		base.add_resource_usage(source, ResourceStates::COPY_SOURCE);
		base.add_resource_usage(dest, ResourceStates::COPY_DEST);
		list->copy_resource(dest, source);
		base.post_command<false, false>(*this, BarrierSync::COPY);
	}

	void CopyContext::copy_resource(const Resource::ptr& dest, const Resource::ptr& source)
	{
		copy_resource(dest.get(), source.get());
	}

	void CopyContext::copy_texture(const Resource::ptr& dest, int dest_subres, const Resource::ptr& source,
	                               int source_subres)
	{
		base.pre_command<false, false>(*this, BarrierSync::COPY);

		base.add_resource_usage(source, ResourceStates::COPY_SOURCE, source_subres);
		base.add_resource_usage(dest, ResourceStates::COPY_DEST, dest_subres);

		list->copy_texture(dest, dest_subres, source, source_subres);
		if constexpr (Debug::check_errors)
			TEST(base.get_device(), base.get_device().get_device_removed_reason());
		base.post_command<false, false>(*this, BarrierSync::COPY);
	}

	void CopyContext::copy_texture(const Resource::ptr& to, ivec3 to_pos, const Resource::ptr& from, ivec3 from_pos,
	                               ivec3 size)
	{
		base.pre_command<false, false>(*this, BarrierSync::COPY);

		base.add_resource_usage(from, ResourceStates::COPY_SOURCE);
		base.add_resource_usage(to, ResourceStates::COPY_DEST);
		list->copy_texture(to, to_pos, from, from_pos, size);
		if constexpr (Debug::check_errors)
			TEST(base.get_device(), base.get_device().get_device_removed_reason());
		base.post_command<false, false>(*this, BarrierSync::COPY);
	}


	GraphicsContext& CommandList::get_graphics()
	{
		return *graphics.get(); // reinterpret_cast<GraphicsContext&>(*this);
	}

	ComputeContext& CommandList::get_compute()
	{
		return *compute.get(); //return reinterpret_cast<ComputeContext&>(*this);
	}

	CopyContext& CommandList::get_copy()
	{
		return *copy.get(); //return reinterpret_cast<ComputeContext&>(*this);
	}

	void ComputeContext::on_set_signature(const RootSignature::ptr& s)
	{
		list->set_compute_signature(s);
	}

	void ComputeContext::dispatch(int x, int y, int z)
	{
		PROFILE_GPU(L"dispatch");

		base.pre_command<true, false>(*this, BarrierSync::COMPUTE_SHADING);

		list->dispatch({x, y, z});
		base.post_command<true, false>(*this, BarrierSync::COMPUTE_SHADING);
	}


	void ComputeContext::dispatch(ivec2 a, ivec2 b)
	{
		dispatch(ivec3(a, 1), ivec3(b, 1));
	}

	void ComputeContext::dispatch(ivec3 a, ivec3 b)
	{
		ivec3 res;
		res.x = math::divide_by_multiple(a.x, b.x);
		res.y = math::divide_by_multiple(a.y, b.y);
		res.z = math::divide_by_multiple(a.z, b.z);
		dispatch(res.x, res.y, res.z);
	}

	
	void ComputeContext::dispatch2(ivec2 a, ivec2 b)
	{
		PROFILE_GPU(L"Dispatch");
		ASSERT(false);
		base.pre_command<true, false>(*this, BarrierSync::COMPUTE_SHADING);
		base.post_command<true, false>(*this, BarrierSync::COMPUTE_SHADING);
	}

	void CommandList::set_pipeline_internal(PipelineStateBase* pipeline)
	{
		if (current_pipeline != pipeline)
		{
			// A PSO change ends the batch, for the same reason set_rtv does: one
			// operation gets ONE set of entry barriers, so every resource it
			// touches must hold a single state across the whole run. Two draws
			// with different pipelines bind different resources for different
			// purposes, and merging them means a resource written by the first
			// and read by the second collapses to whichever use came last.
			//
			// Only fires on a real change (this branch) and only when the
			// current operation has recorded something (break_op's own guard),
			// so redundant set_pipeline calls and a pass's opening bind are
			// free.
			break_op();

			if (pipeline)
			{
				compiler.set_pipeline(pipeline);
				track_object(*pipeline);

				if (!first_pipeline) first_pipeline = pipeline;
			}
			current_pipeline = pipeline;
		}
	}

	void Eventer::on_start(Timer* timer)
	{
		start_event(timer->get_block().get_name());

		auto b = static_cast<GPUBlock*>(&timer->get_block());
		gpu_timers.emplace_back(b->get_ptr<GPUBlock>());
		b->start(this);

		current = &timer->get_block();
	}

	void Eventer::on_end(Timer* timer)
	{
		auto b = static_cast<GPUBlock*>(&timer->get_block());
		b->end(this);

		current = timer->get_block().parent;
		end_event();
	}

	thread_local Eventer* Eventer::thread_current = nullptr;

	void Eventer::reset()
	{
		for (auto& block : gpu_timers)
		{
			Profiler::get().on_gpu_timer(std::make_pair<TimedBlock*, GPUTimerInterface*>(block.get(), &block->gpu_timer));
		}
		gpu_timers.clear();
	}

	

	void Eventer::begin(LiteralWStr name)
	{
		ASSERT(!started);
		started = true;
		this->name = name;
		thread_current = this;
		TimedRoot::parent = &Profiler::get();   

		current = Profiler::get().get_current();

		if (type != CommandListType::COPY)
		{
			ASSERT(!timer);
			timer.reset(new Timer(start(name)));
		}
		else		  
		{
			current = nullptr;
			timer.reset();
	}


	}

	Timer Eventer::start(LiteralWStr name)
	{
		if (Profiler::get().enabled)
			return Timer(std::make_shared<GPUBlock>(name, current, device), this);
		else
			return Timer();
	}

	
	void Eventer::end()
	{
		started = false;
		thread_current = nullptr;
		timer.reset();
	}

	void Eventer::start_event(std::wstring_view str)
	{
		compiler.start_event(str);
	}

	void Eventer::end_event()
	{
		compiler.end_event();
	}

	void Eventer::set_marker(const wchar_t* label)
	{
	}


	void GraphicsContext::execute_indirect(IndirectCommand& command_types, uint max_commands, Resource* command_buffer,
	                                       uint64 command_offset, Resource* counter_buffer, uint64 counter_offset)
	{
		ASSERT(command_buffer);
		//	ASSERT(dynamic_cast<PipelineState*>(get_base().current_pipeline));
		PROFILE_GPU(L"execute_indirect");

		bool graphics = dynamic_cast<PipelineState*>(get_base().current_pipeline);

		{ PROFILE(L"pre_command");
		  if (graphics)
			  base.pre_command<false, true>(get_base().get_graphics(), BarrierSync::ALL_SHADING, &command_types.slots);
		  else
			  base.pre_command<true, false>(get_base().get_compute(), BarrierSync::COMPUTE_SHADING, &command_types.slots); }

		{ PROFILE(L"transitions");
		  if (command_buffer) get_base().add_resource_usage(command_buffer, ResourceStates::INDIRECT_ARGUMENT);
		  if (counter_buffer) get_base().add_resource_usage(counter_buffer, ResourceStates::INDIRECT_ARGUMENT);
		  get_base().add_resource_usage(static_cast<HAL::Resource*>(index.resource.get()), ResourceStates::INDEX_BUFFER); }

		list->set_index_buffer(index);

		list->execute_indirect(
			command_types,
			max_commands,
			command_buffer,
			command_offset,
			counter_buffer,
			counter_offset);

		{ PROFILE(L"post_command");
		  if (graphics)
			  base.post_command<false, true>(get_base().get_graphics(), BarrierSync::ALL_SHADING);
		  else
			  base.post_command<true, false>(get_base().get_compute(), BarrierSync::COMPUTE_SHADING); }
	}

	void ComputeContext::execute_indirect(IndirectCommand& command_types, uint max_commands, Resource* command_buffer,
	                                      uint64 command_offset, Resource* counter_buffer, uint64 counter_offset, BarrierSync operation,
	                                      const UsedSlots* check_scope)
	{
		ASSERT(command_buffer);
		PROFILE_GPU(L"execute_indirect");

		{ PROFILE(L"pre_command");
		  base.pre_command<true, false>(*this, operation, nullptr, check_scope); }

		{ PROFILE(L"transitions");
		  if (command_buffer) get_base().add_resource_usage(command_buffer, ResourceStates::INDIRECT_ARGUMENT);
		  if (counter_buffer) get_base().add_resource_usage(counter_buffer, ResourceStates::INDIRECT_ARGUMENT); }


		list->execute_indirect(
			command_types,
			max_commands,
			command_buffer,
			command_offset,
			counter_buffer,
			counter_offset);

		{ PROFILE(L"post_command");
		  base.post_command<true, false>(*this, operation); }
	}

	void ComputeContext::build_ras(const HAL::RaytracingBuildDescStructure& build_desc,
	                               const HAL::RaytracingBuildDescBottomInputs& bottom)
	{
		base.pre_command<false, false>(*this, BarrierSync::BUILD_RAYTRACING_ACCELERATION_STRUCTURE);

		for (auto g : bottom.geometry)
		{
			base.add_resource_usage(g.index_buffer.resource,
			                HAL::ResourceState(BarrierSync::COMPUTE_SHADING, BarrierAccess::SHADER_RESOURCE,
			                                   TextureLayout::UNDEFINED));
			base.add_resource_usage(g.vertex_buffer.resource, {
				                BarrierSync::COMPUTE_SHADING, BarrierAccess::SHADER_RESOURCE, TextureLayout::UNDEFINED
			                });
			base.add_resource_usage(g.transform_3x4.resource, {
				                BarrierSync::COMPUTE_SHADING, BarrierAccess::SHADER_RESOURCE, TextureLayout::UNDEFINED
			                });
		}

		base.add_resource_usage(build_desc.dest_acceleration_structure_data.resource, ResourceStates::RAYTRACING_STRUCTURE_WRITE);
		base.add_resource_usage(build_desc.source_acceleration_structure_data.resource,
		                ResourceStates::RAYTRACING_STRUCTURE_WRITE);

		base.add_resource_usage(build_desc.scratch_acceleration_structure_data.resource, {
			                BarrierSync::COMPUTE_SHADING, BarrierAccess::UNORDERED_ACCESS, TextureLayout::UNDEFINED
		                });
		list->build_ras(build_desc, bottom);

		base.post_command<false, false>(*this, BarrierSync::BUILD_RAYTRACING_ACCELERATION_STRUCTURE);
	}


	void ComputeContext::build_ras(const HAL::RaytracingBuildDescStructure& build_desc,
	                               const HAL::RaytracingBuildDescTopInputs& top)
	{
		base.pre_command<false, false>(*this, BarrierSync::BUILD_RAYTRACING_ACCELERATION_STRUCTURE);

		base.add_resource_usage(build_desc.dest_acceleration_structure_data.resource, ResourceStates::RAYTRACING_STRUCTURE_WRITE);
		base.add_resource_usage(build_desc.source_acceleration_structure_data.resource,
		                ResourceStates::RAYTRACING_STRUCTURE_WRITE);
		base.add_resource_usage(build_desc.scratch_acceleration_structure_data.resource, {
			                BarrierSync::COMPUTE_SHADING, BarrierAccess::UNORDERED_ACCESS, TextureLayout::UNDEFINED
		                });

		base.add_resource_usage(top.instances.resource, {
			                BarrierSync::COMPUTE_SHADING, BarrierAccess::SHADER_RESOURCE, TextureLayout::UNDEFINED
		                });

		list->build_ras(build_desc, top);

		base.post_command<false, false>(*this, BarrierSync::BUILD_RAYTRACING_ACCELERATION_STRUCTURE);
	}

	void ComputeContext::set_const_buffer(uint i, uint offset, uint v)
	{
		list->compute_set_constant(i, offset, v);
	}

	void Transitions::begin()
	{
		operations.clear();
		op_step = 0;
		op_first_step = 0;
		force_new_op = false;
		tracked_resources.reserve(512);
		used_resources.reserve(256);
	}

	void Transitions::on_execute()
	{
		operations.clear();
		op_step = 0;
		op_first_step = 0;
		force_new_op = false;
		used_resources.clear();
	}

	void SignatureDataSetter::commit_tables(BarrierSync operation, UsedSlots* slots, const UsedSlots* check_scope)
	{
		PROFILE(L"commit_tables");

		// `dirty` and "does this command use it" are DIFFERENT QUESTIONS, and
		// answering the second with the first is a tracking hole.
		//
		// dirty means "set() was called since the last commit" -- exactly the
		// right gate for skipping a redundant set_cb to D3D12. It says nothing
		// about whether the CURRENT command reads the table: a binding set once
		// and used by twenty later dispatches is dirty for the first of them and
		// clean for the rest, while the shader reads it in all twenty.
		//
		// Recording usages off dirty therefore left operations using resources
		// they had no usage for. The barrier pass then believes the last user was
		// whichever earlier operation happened to commit the table, and rests the
		// resource there -- correct-looking barriers, emitted too early. Measured
		// at ~33k skipped usages in a 45s run across FrameInfo, SceneData,
		// PickerBuffer, VSMLighting, Raytracing and more. Invisible only because
		// those rest in SHADER_RESOURCE and are read as SHADER_RESOURCE, so the
		// early rest is a no-op; a resource whose rest differs from its next use
		// breaks loudly instead.
		//
		// It also disabled UAV hazard detection on those paths: record_usage's
		// split check only runs from add_resource_usage, which never fired for a
		// clean table, so two dispatches writing one UAV through an unchanged
		// binding were never even considered for a split.
		//
		// So: usages come from the PIPELINE's reflected slot usage, which is
		// precisely "what this command reads"; set_cb stays on dirty.
		{
			PROFILE(L"transitions");

			auto pipeline = get_base().current_pipeline;
			if (pipeline)
			{
				// Collect what this command binds, before recording any of it.
				auto for_each_bound = [&](auto&& fn)
				{
					for (auto& slot : pipeline->slots.slots_usage)
					{
						auto& table = tables[get_table_index(slot)];

						// Only what is actually bound here -- an unbound or
						// mismatched slot is the null-slot case the check below
						// reports, and has no resources to record.
						if (!table.bound && !table.dirty) continue;
						if (table.slot_id != slot) continue;

						for (auto& bound : table.resources) fn(bound);
					}
				};

				// SPLIT FIRST, then record -- never the other way round.
				//
				// record_usage splits on a UAV hazard as it goes, one resource at
				// a time. Recording first means a hazard found on the fifth
				// resource splits an operation the first four are already in, so a
				// single command's binds straddle two operations: the stragglers
				// get bracketed by the OLD operation's barriers -- transitioned
				// for it, then rested at its end -- while the command itself runs
				// in the new one. That is GBV #1358 on the FrameGraph debugger's
				// thumbnails, and it only ever showed there because a UAV rested
				// to SHADER_RESOURCE is loud; the same stranding happens to any
				// resource bound before a hazardous one.
				//
				// Asking first costs one extra walk of the bound resources and
				// leaves nothing to repair: at the moment the decision is made,
				// this command has recorded nothing, so nothing can be left
				// behind. Repairing afterwards was tried (moving the current
				// step's usages into the new operation) and cost 264 x #1334,
				// because moving a resource's first appearance between operations
				// changes what the group derives as its entry state.
				bool hazard = false;
				for_each_bound([&](const HAL::BoundResource& bound)
				{
					if (hazard || !bound.info || !bound.info->is_valid()) return;

					const bool is_uav =
						std::holds_alternative<HAL::Views::UnorderedAccess>(bound.info->view);

					if (get_base().would_split(bound.info->get_resource(), is_uav))
						hazard = true;
				});

				if (hazard) get_base().split_op();

				for_each_bound([&](const HAL::BoundResource& bound)
				{
					get_base().add_resource_usage(*bound.info, operation, bound.whole_resource);
				});
			}
		}

		uint id = 0;
		for (auto& table : tables)
		{
			if (table.dirty)
			{
				{
					PROFILE(L"set_cb");
					set_cb(id, table.const_buffer, operation);
				}

				table.dirty = false;
				table.bound = true;   // root argument is live from here
			}
			id++;
		}

		if constexpr (Debug::check_errors)
		{
			auto pipeline = get_base().current_pipeline;
			const UsedSlots& checked = check_scope ? *check_scope : pipeline->slots;
			for (auto& slot : checked.slots_usage)
			{
				auto id = get_table_index(slot);

				// `!bound` catches the case a slot_id comparison alone cannot: the
				// right table IS recorded against the slot, but a root signature
				// change threw the actual root argument away and nothing re-sent
				// it. Without this the check passes while the GPU reads
				// descriptor 0.
				if (!tables[id].bound || tables[id].slot_id != slot)
				{
					bool found = false;
					if (slots)
					{
						found = slots->uses(slot);
					}
					// Another slot this pipeline reads sits at the same root index
					// and is bound there. SPIR-V reflection only knows root indices,
					// so it reports every included slot sharing one; the bound one
					// is the one read.
					if (!found && tables[id].bound && checked.uses(tables[id].slot_id))
						found = true;

					if (!found)
					{
						// The list name is the pass name for FrameGraph lists --
						// the only way to attribute this for a DXR state object,
						// whose pipeline name is empty.
						const wchar_t* list_name = static_cast<CommandListBase&>(get_base()).get_name().ptr;
						Log::get() << "Possible null slot " << get_slot_name(slot) << " for pipeline " << pipeline->name
							<< " in list " << std::wstring_view(list_name ? list_name : L"<unnamed>") << Log::endl;
					}
				}
			}
		}
	}

	void SignatureDataSetter::set_pipeline(std::shared_ptr<PipelineStateBase> pipeline)
	{
		{
			std::set<SlotID> diff;

			std::set_difference(used_slots.slots_usage.begin(), used_slots.slots_usage.end(),
			                    pipeline->slots.slots_usage.begin(), pipeline->slots.slots_usage.end(),
			                    std::inserter(diff, diff.begin()));


			for (auto& s : diff)
			{
				auto i = get_table_index(s);
			}
		}

		if (pipeline->root_signature)
			set_signature(pipeline->root_signature);

		base.set_pipeline_internal(pipeline.get());


		used_slots = pipeline->slots;

		// Shaders that also run under indirect draws read IndirectDraw to tell the
		// two apart (draw_data.hlsl). Default it to "direct" here: an indirect
		// draw rebinds it afterwards (Vulkan) or its command signature writes it
		// per draw (D3D12), and a stale value from an earlier indirect draw would
		// send a direct draw to the wrong mesh.
		// Vulkan does not reflect slot usage yet (its slot list is empty), so any
		// DefaultLayout pipeline there may read it. The root signature check keeps
		// the write off other layouts, where this index is a different parameter.
		const bool default_layout = root_sig == base.get_device().get_engine_root_layout_holder().get_signature(Layouts::DefaultLayout);
		const bool reads_draw_id  = pipeline->slots.slots_usage.contains(SlotID::IndirectDraw)
		                         || pipeline->slots.slots_usage.empty();
		if (default_layout && reads_draw_id)
		{
			const auto i = get_table_index(SlotID::IndirectDraw);
			set_const_buffer(i, 0, draw_id_none);
			auto& row = tables[i];
			row.slot_id = SlotID::IndirectDraw;
			row.dirty   = false;
			row.bound   = true;
			row.resources.clear();
		}
	}


	std::vector<HAL::Format> CompiledRT::get_formats() const
	{
		std::vector<HAL::Format> result;

		if (table_rtv)
		{
			for (uint i = 0; i < table_rtv.get_count(); i++)
			{
				auto& view = std::get<HAL::Views::RenderTarget>(table_rtv[i].get_resource_info().view);
				result.emplace_back(view.format);
			}
		}
		return result;
	}

	HAL::Format CompiledRT::get_depth_format() const
	{
		if (!table_dsv) return HAL::Format::UNKNOWN;
		auto& view = std::get<HAL::Views::DepthStencil>((table_dsv).get_resource_info().view);

		return view.format;
	}


	void TransitionCommandList::create_transition_list(FrameResources& frame, const HAL::Barriers& transitions)
	{
			   /*
		ASSERT(false);
		device.context_generator.generate(this);

		set_proxy(frame.get_storage());


		compiler.reset();
		Eventer::begin(L"Transitions");
		compiler.func([&](auto list)
		{
			list.transitions(transitions);
		});

		Eventer::end();

		proxy->resolve_timers([&, this](const QueryType& type, uint64 from, uint64 to, QueryHeap::ptr heap)
		{
			ASSERT(from == 0);
			resolve_times(heap.get(), static_cast<uint>(to), [heap](std::span<uint64> data)
			{
				std::copy(data.begin(), data.end(), heap->read_back_data.begin());
			});

			
		});
		
		frame.free_storage(proxy);


		auto ca = frame.get_ca(type);
		compiler.compile(*ca);
		end();

		frame.free_ca(ca);*/

	}


	TransitionCommandList::TransitionCommandList(CommandListType type, Device& device) : Eventer(device)
	{
		this->type = type;
		compiler.create(type, device);
	}


	// Implementations moved from HAL.CommandList.ixx

	void CommandListBase::free_tracked_objects()
	{
		tracked_resources.clear();
		dstorage_fence = FenceWaiter();
	}

	CommandListType CommandListBase::get_type()
	{
		return type;
	}

	GPUBlock::GPUBlock(LiteralWStr name, TimedBlock* parent, Device& device)
		: TimedBlock(name, parent), device(device)
	{
	}


	Eventer::Eventer(Device& device) : device(device)
	{
	}

	SignatureDataSetter::SignatureDataSetter(CommandList& base) : base(base)
	{
		tables.resize(32); // !!!!!!!!!!!
	}

	void SignatureDataSetter::reset_tables()
	{
		root_sig = nullptr;
		for (auto& table : tables)
		{
			table.const_buffer = Handles::CBV();
			table.resources.clear();
			table.dirty = false;
		}
	}

	void SignatureDataSetter::reset()
	{
		used_slots.clear();
		tables.clear();
		tables.resize(32);
	}

	CommandList& SignatureDataSetter::get_base()
	{
		return base;
	}

	void SignatureDataSetter::set_signature(const RootSignature::ptr& signature)
	{
		if (root_sig == signature) return;

		root_sig = signature;

		// D3D12 discards EVERY root argument when the root signature changes, so
		// nothing bound before this point is live any more. Model that here or
		// the CPU-side view silently disagrees with the GPU: commit_tables only
		// re-sends `dirty` tables, so a slot bound before the change is never
		// restored and the shader reads descriptor 0 (GBV #939).
		//
		// `dirty` is deliberately NOT cleared: a set() that has not been
		// committed yet is still pending, and it will be applied to the new
		// signature, which is what the caller wants.
		for (auto& table : tables)
			table.bound = false;

		on_set_signature(signature);
	}

	void SignatureDataSetter::set_signature(Layouts layout)
	{
		set_signature(base.get_device().get_engine_root_layout_holder().get_signature(layout));
	}

	void SignatureDataSetter::set_cb(uint index, const Handles::CBV& cb, BarrierSync operation)
	{
		get_base().add_resource_usage(cb.get_resource_info(), operation);
		set_const_buffer(index, 0, cb.get_offset());
	}

	GraphicsContext::GraphicsContext(CommandList& base)
		: SignatureDataSetter(base), list(base.get_native_list())
	{
	}

	std::vector<HAL::Format> GraphicsContext::get_formats() const
	{
		return compiled_rt.get_formats();
	}

	CommandList& GraphicsContext::get_base()
	{
		return base;
	}

	void GraphicsContext::set_topology(HAL::PrimitiveTopologyType topology, HAL::PrimitiveTopologyFeed feed_type, bool adjusted, uint controlpoints)
	{
		list->set_topology(topology, feed_type, adjusted, controlpoints);
	}

	void GraphicsContext::set_stencil_ref(uint ref)
	{
		list->set_stencil_ref(ref);
	}

	std::vector<Viewport> GraphicsContext::get_viewports()
	{
		return viewports;
	}

	void GraphicsContext::set_index_buffer(HAL::Views::IndexBuffer view)
	{
		index = view;
	}

	ComputeContext::ComputeContext(CommandList& base)
		: SignatureDataSetter(base), list(base.get_native_list())
	{
	}

	CommandList& ComputeContext::get_base()
	{
		return base;
	}

	CommandListType TransitionCommandList::get_type()
	{
		return type;
	}

	void TransitionCommandList::end()
	{
	}

	void TransitionCommandList::on_execute()
	{
		for (auto&& t : on_execute_funcs)
			t();

		on_execute_funcs.clear();

		Eventer::reset();

		device.context_generator.free(this);
	}

	void CommandList::update_tilings(HAL::UpdateTilingInfo&& info)
	{
		// Every virtual buffer hands one in each frame, changed or not.
		if (info.tiles.empty() && info.pending_free.empty() && !info.source)
			return;

		Resource* resource = info.resource;
		tile_updates.emplace_back(std::move(info));
		track_object(*resource);
	}

	void CommandList::clear_uav(const Handles::UAV& h, std::optional<vec4> clear_color, bool whole_resource)
	{
		begin_op(BarrierSync::CLEAR_UNORDERED_ACCESS_VIEW);
		add_resource_usage(h.get_resource_info(), BarrierSync::CLEAR_UNORDERED_ACCESS_VIEW, whole_resource);
		compiler.clear_uav(h, clear_color ? *clear_color : resource_clear_value<Views::UnorderedAccess>(h));
	}

	void CommandList::clear_uav_uint(const Handles::UAV& h, uint4 clear_color, bool whole_resource)
	{
		begin_op(BarrierSync::CLEAR_UNORDERED_ACCESS_VIEW);
		add_resource_usage(h.get_resource_info(), BarrierSync::CLEAR_UNORDERED_ACCESS_VIEW, whole_resource);
		compiler.clear_uav_uint(h, clear_color);
	}

	void CommandList::clear_dsv(const Handles::DSV& h, bool clear_depth, bool clear_stencil,
	                            std::optional<float> depth, std::optional<uint8> stencil,
	                            bool whole_resource)
	{
		// begin_op (not a bracketing barrier-point pair) so consecutive
		// clear_dsv calls against different subresources of the same
		// resource -- e.g. one per dirty VSM page slice -- automatically
		// merge into a single open batch instead of one barrier pair each.
		// The batch is closed lazily by the next differing-class op or at
		// list end, same as every draw/dispatch already does via
		// pre_command/post_command.
		begin_op(BarrierSync::DEPTH_STENCIL);
		add_resource_usage(h.get_resource_info(), BarrierSync::DEPTH_STENCIL, whole_resource);
		const vec4 baked = resource_clear_value<Views::DepthStencil>(h);
		compiler.clear_depth_stencil(h, clear_depth, clear_stencil,
		                             depth ? *depth : baked.x, stencil ? *stencil : (uint8)baked.y);
	}

	void CommandList::add_heaviest_barrier()
	{
		// One break is enough. It closes the operation holding the work so far
		// and opens an empty one; the barrier is then pushed into the stream
		// after that operation's (still empty) barriers_before point, and the
		// commands that follow merge into the same operation. So the ordering
		// is [prev.after][next.before] GLOBAL [next's work] -- the global
		// barrier separates the two runs, which is the point.
		//
		// A second break here would be a no-op anyway: break_op declines to
		// split an operation nothing has recorded into yet.
		break_op();
		compiler.global_barrier();
	}

	const std::vector<CommandRecord>& CommandList::get_debug_records() const
	{
		return compiler.get_debug_records();
	}

	std::vector<CommandRecord> CommandList::take_debug_records()
	{
		return compiler.take_debug_records();
	}

	DelayedCommandList* CommandListBase::get_native_list()
	{
		return &compiler;
	}

	CopyContext::CopyContext(CommandList& base) : base(base), list(base.get_native_list()) {}

	const API::CommandList& TransitionCommandList::get_compiled() const { return compiler.get_list(); }

	// --- CommandListGroup ---

	// One linear pass per resource across the whole group. Cost is proportional
	// to real activity, not to a resource's declared subresource count: a
	// resource used whole stays a single all_subresources entry from start to
	// finish and never pays per-mip anything.
	void CommandListGroup::plan_resources()
	{
		PROFILE(L"plan_resources");

		planned.clear();
		planned_built = true;

		for (auto& list : lists)
		{
			for (auto* resource : list->get_used_resources())
			{
				// Dedup by linear scan rather than a hash set: a list names a
				// resource at most once (TrackedResourceState::listed), so this
				// only has to catch resources shared BETWEEN the group's lists,
				// and `planned` is a short contiguous array of pointers. A set
				// would trade that scan for an allocation per resource.
				bool seen = false;
				for (auto& p : planned)
					if (p.resource == resource) { seen = true; break; }
				if (seen) continue;

				PlannedResource p;
				p.resource       = resource;
				p.from_undefined = resource->virgin;

				// Does this group write the resource anywhere? Only a write can
				// establish contents, so only a write can own the discard.
				bool writes = false;
				if (!resource->initialized)
				{
					for (auto& l : lists)
					{
						auto& tracked = resource->get_state(l.get());
						for (auto& [op_index, usages] : tracked.operations)
						{
							for (auto& usage : usages)
								if (usage.state.has_write_bits()) { writes = true; break; }
							if (writes) break;
						}
						if (writes) break;
					}
				}

				if (writes)
				{
					p.owns_discard = true;
					resource->initialized = true;
				}

				resource->virgin = false;
				planned.push_back(p);
			}
		}
	}

	void CommandListGroup::compile_transitions()
	{
		PROFILE(L"compile_transitions");

		// `planned` is built by plan_resources() on the submitting thread and
		// is read-only here, which is what lets groups compile in parallel. It
		// already holds every resource the group touches, deduplicated and in
		// first-seen order, so there is no list to rebuild.
		//
		// Skipping plan_resources() would silently disable every first-use
		// discard and enter every resource from the wrong state, so catch it.
		ASSERT(planned_built);

		for (auto& res_plan : planned)
		{
			Resource* resource = res_plan.resource;

			// Both first-use facts are consumed ONCE within the group, so they
			// are tracked group-locally rather than read back off the resource.
			// The discard goes to the first write; SyncBefore=NONE goes to the
			// genuinely first barrier and nothing after it, since D3D12 rejects
			// NONE once the resource has been accessed (#1417).
			bool discard_pending    = res_plan.owns_discard;
			bool undefined_pending  = res_plan.from_undefined;

			// Where the group has left each subresource so far -- carried
			// ACROSS lists, which is the whole point: list N+1 diffs against
			// where list N actually left the resource, not against the resting
			// layout. The all_subresources key is the uniform value standing in
			// for every subresource with no entry of its own, so a
			// whole-resource lifetime costs exactly one entry.
			// Per-subresource state for this group, kept as RANGES.
			//
			// A view is a rectangle in (mip x slice x plane) space and so is a
			// D3D12 barrier. Keying this per flat subresource forced both ends to
			// be shredded and rebuilt -- one map entry and one barrier per
			// subresource, thousands of them for an atlas or a Hi-Z pyramid.
			// SubresRangeMap keeps the rectangle intact from the view all the way
			// to D3D12_BARRIER_SUBRESOURCE_RANGE.
			uint dim_mips = 1, dim_slices = 1, dim_planes = 1;
			if (resource->get_desc().is_texture())
			{
				const auto& tex = resource->get_desc().as_texture();
				dim_mips   = std::max(1u, (uint)tex.mip_levels);
				dim_slices = std::max(1u, (uint)tex.array_size);
				dim_planes = std::max(1u, resource->get_device().subresources(resource->get_desc())
					/ (dim_mips * dim_slices));
			}

			// A bare subresource index (a use with no descriptor -- copies name
			// one directly) as the rectangle it stands for.
			auto index_to_range = [&](uint subres) -> SubresRange
			{
				if (subres == all_subresources || !resource->get_desc().is_texture())
					return SubresRange::all();

				const auto& tex = resource->get_desc().as_texture();
				return SubresRange::single(tex.get_mip(subres), tex.get_array(subres), tex.get_plane(subres));
			};

			SubresRangeMap current;
			current.reset(dim_mips, dim_slices, dim_planes);

			// The last operation in the group that used this resource -- its
			// barriers_after is where the return to rest goes.
			CmdListOperation* last_use = nullptr;

			for (auto& list : lists)
			{
				auto& tracked = resource->get_state(list.get());
				if (tracked.operations.empty()) continue;

				// Whoever schedules this resource may know where the previous
				// group left it -- something this group cannot see for itself.
				// Only meaningful before the group has touched it; once it has,
				// its own tracking is authoritative.
				if (current.empty() && tracked.has_entry_state)
					current.assign(SubresRange::all(), tracked.entry_state);

				// tracked.operations is an ordered map, so this walks the
				// operations in the order they were recorded.
				for (auto& [op_index, usages] : tracked.operations)
				{
					// 1. Collapse everything this operation does to the resource
					//    into one wanted state per REGION. A resource bound
					//    several ways in one operation (sampled and written
					//    through different views) merges where the states allow.
					SubresRangeMap wanted;
					wanted.reset(dim_mips, dim_slices, dim_planes);

					// Trailing states (transition_to) collected separately: they
					// are not something this operation runs in, they are where it
					// leaves the resource. They go to barriers_after below.
					SubresRangeMap wanted_after;
					wanted_after.reset(dim_mips, dim_slices, dim_planes);

					SubresRangeMap* want_target = &wanted;

					std::vector<std::pair<SubresRange, ResourceState>> pending;

					auto want = [&](SubresRange range, ResourceState state)
					{
						SubresRangeMap& wanted = *want_target;
						// Read-only states combine; anything else cannot be
						// satisfied by one barrier, so the later use wins and the
						// operation runs in that state.
						//
						// Collected before assigning: assign() rewrites the very
						// entries visit() is walking.
						pending.clear();
						wanted.visit(range, [&](SubresRange piece, const ResourceState* cur)
						{
							ResourceState result = cur
								? merge_state(*cur, state).value_or(state)
								: state;
							pending.emplace_back(piece, result);
						});

						for (auto& pr : pending) wanted.assign(pr.first, pr.second);
					};

					for (auto& usage : usages)
					{
						want_target = usage.after_op ? &wanted_after : &wanted;

						if (usage.info)
						{
							// The view reports the rectangle it covers and it goes
							// straight in -- no expansion into subresources at any
							// point. visit_subres also reports side resources (a UAV
							// counter buffer), so this still has to filter.
							visit_subres(*usage.info, [&](const HAL::Resource::ptr& r, SubresRange range)
							{
								if (r.get() == resource) want(range, usage.state);
							});
						}
						else
						{
							want(index_to_range(usage.subres), usage.state);
						}
					}

					if (wanted.empty() && wanted_after.empty()) continue;

					auto& operation = list->operations[op_index];

					// Retargeted between the two passes below: the same emit logic
					// serves both, only the group it writes into differs.
					Barriers* barriers_target = &operation.barriers_before;

					// Entering from the creation (undefined) layout. SyncBefore
					// may only be NONE while D3D12 has genuinely never seen the
					// resource -- once anything has touched it, NONE is rejected
					// outright (#1417), so widen to ALL. AccessBefore stays
					// NO_ACCESS either way: that is the only access D3D12 permits
					// alongside LAYOUT_UNDEFINED.
					auto from_undefined = [&]() -> ResourceState
					{
						if (undefined_pending)
						{
							undefined_pending = false;
							return ResourceStates::UNKNOWN;   // never seen: NONE is correct, and required
						}
						return ResourceState{ BarrierSync::ALL, BarrierAccess::NO_ACCESS, TextureLayout::UNDEFINED };
					};

					auto emit = [&](SubresRange want_range, ResourceState after)
					{
						// The first WRITE establishes the resource's contents. Its
						// memory is fresh (or freshly aliased), so discard rather
						// than preserve -- and cover the WHOLE resource in one
						// barrier, because D3D12 tracks initialization per
						// subresource while this is a per-resource fact. A cubemap
						// otherwise reports 42 uninitialized subresources (6 faces
						// x 7 mips) after only the first one was discarded.
						//
						// Keyed on `initialized`, not `virgin`: a resource whose
						// first-ever touch is a READ gets a defined layout from
						// that point on but still holds nothing, so the discard has
						// to wait for the write that actually fills it (#1422).
						//
						// Do NOT relax this to "discard on the first barrier" so
						// that a read arriving before the first write gets one.
						// Tried 2026-08-19 twice: unconditionally it costs 54 x
						// #1422 (D3D12 counts a placed RT/DS resource as initialized
						// only when the DISCARD rides a barrier INTO an RT/DS
						// layout); restricted to non-RT/DS resources it "works", but
						// only by making a read of never-written memory look
						// legitimate. A read before the first write is a bug in the
						// pass, and the debugger flagging it is the point.
						if (discard_pending && after.has_write_bits())
						{
							// Declare where the resource ACTUALLY is, not UNDEFINED
							// unconditionally: a barrier must never disagree with
							// the state we believe it starts from. Only a uniform
							// whole-resource state can be used, since this barrier
							// covers everything; if regions have diverged there is
							// no single before-state to name and UNDEFINED (don't
							// care) is the honest answer.
							const ResourceState before = current.is_uniform()
								? current.uniform_state()
								: from_undefined();

							barriers_target->transition(resource, before, after,
								SubresRange::all(), BarrierFlags::Single | BarrierFlags::Discard);

							discard_pending = false;

							current.clear();
							current.assign(SubresRange::all(), after);
							return;
						}

						// True when nothing in this GROUP has touched the resource
						// yet -- not merely this region. That is the exact condition
						// the D3D12 spec attaches to SyncBefore = NONE: "there MUST
						// have been no preceding barriers or accesses made to that
						// resource in the same ExecuteCommandLists scope", and a
						// group is submitted as exactly one such scope.
						const bool group_first_touch = current.empty();

						// Whether we actually KNOW where the resource is on entry,
						// as opposed to guessing the resting layout.
						//
						// The rest block below deliberately does NOT rest
						// frame_graph_managed resources -- the FrameGraph links
						// those across passes itself and rests them once, at the
						// last pass that uses them. So for those the resting layout
						// is not where they are; the only trustworthy entry state is
						// the one the FrameGraph declares via set_entry_state, and
						// that has already been consumed into `current` above.
						const bool entry_known = !resource->frame_graph_managed;

						// One pass over the region: `current` reports each part of
						// it with the state that part is in, splitting wherever they
						// differ. What used to need a per-subresource walk plus a
						// "have they diverged?" special case is just this.
						std::vector<std::pair<SubresRange, ResourceState>> updates;

						current.visit(want_range, [&](SubresRange piece, const ResourceState* tracked_before)
						{
							ResourceState before;
							const bool was_tracked = tracked_before != nullptr;

							if (was_tracked)
							{
								before = *tracked_before;
							}
							else
							{
								// Untouched by this group so far. A resource no
								// barrier has ever moved is still in its creation
								// (undefined) layout; anything else was handed back
								// at rest by whoever used it last.
								//
								// state_at_rest, NOT {SYNC_NONE, NO_ACCESS, rest}.
								// The spec does license SyncBefore = NONE for the
								// first touch in an ExecuteCommandLists scope, but
								// NO_ACCESS paired with a REAL layout is the same
								// combination D3D12 rejects on the after side
								// (#1331). Such a barrier does not take effect, so
								// the layout never moves and the NEXT barrier fails
								// validation instead (#1334). It also bought
								// nothing: the skip below keys on layout equality,
								// which is identical under either form.
								before = res_plan.from_undefined
									? from_undefined()
									: state_at_rest(resting_layout(resource));
							}

							updates.emplace_back(piece, after);

							// Entering the scope in the layout we already want.
							// Nothing to transition and nothing to synchronize
							// against -- the scope boundary already guarantees prior
							// work retired and caches flushed.
							//
							// Gated on entry_known. Skipping both emits no barrier
							// AND records `after` as the group's belief; on a
							// GUESSED entry that belief is unfounded and every later
							// barrier is computed from a wrong base. Emitting keeps
							// a wrong guess to one self-correcting transition.
							if (entry_known && !was_tracked && group_first_touch
								&& before.layout == after.layout && !res_plan.from_undefined)
								return;

							// Read-after-read, differing only in which shader stages
							// read it. Neither side writes, so there is no hazard to
							// order and nothing to make visible. Access must match
							// exactly -- a different access needs the data made
							// visible to it even when both are reads. No entry_known
							// gate: this only fires on a state the group actually
							// tracked, never on a guess.
							if (was_tracked && before.layout == after.layout
								&& before.access == after.access
								&& !before.has_write_bits() && !after.has_write_bits())
								return;

							// Same state is not the same as no hazard. Two dispatches
							// writing the same UAV need ordering even though nothing
							// about the state changes -- the layouts match, so this
							// is purely an execution/memory barrier, which is what a
							// legacy UAV barrier was. Only unordered access needs it:
							// render-target and depth writes are pipeline-ordered,
							// and read-after-read needs nothing.
							const bool uav_ordering = (before == after)
								&& check(after.access & BarrierAccess::UNORDERED_ACCESS)
								&& was_tracked;

							if (before == after && !uav_ordering)
								return;

							barriers_target->transition(resource, before, after, piece, BarrierFlags::Single);
						});

						for (auto& up : updates) current.assign(up.first, up.second);
					};

					// 2. Apply. Each region of the resource this operation wants a
					//    state for, with that state -- regions it does not touch
					//    report none and are skipped.
					wanted.visit(SubresRange::all(), [&](SubresRange piece, const ResourceState* st)
					{
						if (st) emit(piece, *st);
					});

					// 3. Trailing states, into barriers_after. Runs second so it
					//    transitions from where the operation LEFT the resource
					//    (emit above has already advanced `current`) to where the
					//    caller asked for it to end up -- which is exactly the
					//    ordering a separate trailing operation used to buy.
					if (!wanted_after.empty())
					{
						barriers_target = &operation.barriers_after;

						wanted_after.visit(SubresRange::all(), [&](SubresRange piece, const ResourceState* st)
						{
							if (st) emit(piece, *st);
						});

						barriers_target = &operation.barriers_before;
					}

					last_use = &operation;
				}
			}

			// Hand the resource back at rest, right after the group's last use
			// of it -- not at end of group, so it is released as early as it is
			// actually free. A group therefore both finds and leaves such a
			// resource in the same well-defined state, which is what makes
			// groups independent of the order they are submitted in.
			//
			// FrameGraph-managed resources opt out: the FrameGraph knows the
			// whole pass graph, so it links their usage across passes itself and
			// rests them once, at the last pass that uses them -- rather than
			// converging every group boundary.
			if (!last_use) continue;

			if (resource->frame_graph_managed) continue;

			const TextureLayout rest_layout = resting_layout(resource);
			const ResourceState rest = state_at_rest(rest_layout);
			auto& after_barriers = last_use->barriers_after;

			// Regions the group never touched report no state and are already at
			// rest by the same contract, so only tracked ones can need a barrier.
			// No subresource count anywhere in here.
			current.visit(SubresRange::all(), [&](SubresRange piece, const ResourceState* st)
			{
				if (!st) return;
				if (st->layout == rest_layout) return;
				after_barriers.transition(resource, *st, rest, piece);
			});

			current.clear();
			current.assign(SubresRange::all(), rest);

			// The contract this whole design rests on: a non-FrameGraph resource
			// enters a group at its resting layout and leaves at its resting
			// layout, so groups are independent of the order they are submitted
			// in and the next group can assume where it is without being told.
			if constexpr (BuildOptions::dev)
			{
				ASSERT(current.check_disjoint());
				current.visit(SubresRange::all(), [&](SubresRange, const ResourceState* st)
				{
					ASSERT(!st || st->layout == rest_layout);
				});
			}
		}
	}

	// Replay every list into its API command list. Runs after
	// compile_transitions -- compile() is what consumes the barrier groups, so
	// doing it first would emit them empty.
	//
	// Lists compile independently of each other, so this fans out and joins
	// before returning: whoever called us is about to submit, and every list has
	// to be closed by then.
	void CommandListGroup::compile()
	{
		PROFILE(L"group_compile");

		if (lists.size() == 1)
		{
			// The common case (a standalone list, or a batch of one) -- not
			// worth a task dispatch.
			auto& list = lists.front();
			auto ca = list->frame_resources->get_ca(list->get_type());
			list->compiler.compile(*ca);
			list->frame_resources->free_ca(ca);
			return;
		}

		std::vector<std::future<void>> tasks;
		tasks.reserve(lists.size());

		for (auto& list : lists)
			tasks.emplace_back(thread_pool::get().enqueue(enqueue_options{ task_priority::High }, [list]()
			{
					PROFILE(static_cast<CommandListBase*>(list.get())->get_name());
				auto ca = list->frame_resources->get_ca(list->get_type());

				list->compiler.compile(*ca);
				list->frame_resources->free_ca(ca);
			}));

		for (auto& t : tasks)
			t.wait();
	}
}
