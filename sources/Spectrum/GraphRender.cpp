#include "GraphRender.h"
#include "AssetPreview.h"


using namespace FrameGraph;

using namespace HAL;

// Declared rather than pulled in via autogen/context_deps.h: that header
// includes <bitset>, and textually including a standard header in a TU that
// also imports HAL/Graphics reintroduces the std double-definition this
// codebase keeps running into. The function has global module attachment (it
// is declared in a global module fragment and defined in
// autogen/context_snapshot.cpp), so a plain declaration here matches it.
namespace FrameGraph { void update_context_dirty_mask(void* graph); }

static uint64 frame_counter = 0;

std::shared_ptr<HAL::TextureResource> GraphRender::frame_target()
{
	auto frame = swap_chain->get_current_frame();
	const auto& desc = frame->get_desc().as_texture();
	if (desc.format == HAL::Format::R16G16B16A16_FLOAT)
	{
		ui_target.reset();
		return frame;
	}

	if (!ui_target || ui_target->get_desc().as_texture().dimensions.x != desc.dimensions.x
	               || ui_target->get_desc().as_texture().dimensions.y != desc.dimensions.y)
	{
		ui_target = std::make_shared<HAL::TextureResource>(RenderSystem::get().get_device(),
			HAL::ResourceDesc::tex2d(HAL::Format::R16G16B16A16_FLOAT, { (uint)desc.dimensions.x, (uint)desc.dimensions.y }, 1, 1,
				HAL::ResFlags::RenderTarget | HAL::ResFlags::ShaderResource),
			HAL::HeapType::DEFAULT);
	}
	return ui_target;
}

void GraphRender::copy_ui_target_to_swapchain()
{
	if (!ui_target)
		return;

	auto& device = RenderSystem::get().get_device();
	auto target = swap_chain->get_current_frame();

	auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
	list->begin(L"ui_target_to_swapchain");
	auto& gfx = list->get_graphics();

	HAL::Texture2DView src_view(ui_target, *list);
	HAL::Texture2DView sc_view(target, *list);
	HAL::Format sc_format = target->get_desc().as_texture().format;

	gfx.set_pipeline<PSOS::Utility::CopyTexture>(PSOS::Utility::CopyTexture::Format(sc_format));
	gfx.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);
	gfx.set_viewport(sc_view.get_viewport());
	gfx.set_scissor(sc_view.get_scissor());

	Slots::Utility::CopyTexture copy;
	copy.GetSrcTex() = src_view.texture_2d;
	gfx.set(copy);

	RT::Frame::SingleColor rt;
	rt.GetColor() = sc_view.render_target;
	gfx.set_rtv(rt);
	gfx.draw(4);

	list->execute();
}

void GraphRender::on_destroy()
{

	Application::get().shutdown();
}

void GraphRender::render()
{
	PROFILE(L"render");
	// One snapshot per frame: the swapchain size and the UI layout size must agree.
	ivec2 frame_size;
	uint64_t frame_gen;
	{
		std::lock_guard<std::mutex> lock(resize_mutex);
		frame_size = new_size;
		frame_gen = resize_requested;
	}
	if (swap_chain) { swap_chain->resize(frame_size); swap_chain->trim_if_idle(); }

	{
		std::lock_guard<std::mutex> g(m);

//			if (GetAsyncKeyState('R'))
//			{
//				RenderSystem::get().get_device().get_queue(HAL::CommandListType::DIRECT)->signal_and_wait();
//				//	RenderSystem::get().get_device().get_queue(HAL::CommandListType::COMPUTE)->signal_and_wait();
//				//	RenderSystem::get().get_device().get_queue(HAL::CommandListType::COPY)->signal_and_wait();
//
//				//   AssetManager::get().reload_resources();
//				HAL::PixelShader::reload_all();
//				HAL::VertexShader::reload_all();
//				HAL::GeometryShader::reload_all();
//				HAL::HullShader::reload_all();
//				HAL::DomainShader::reload_all();
//				HAL::ComputeShader::reload_all();
//				HAL::LibraryShader::reload_all();
//				HAL::MeshShader::reload_all();
//				HAL::AmplificationShader::reload_all();
//
////				HAL::Texture::reload_all();
//			}

		auto f_gc = thread_pool::get().enqueue(enqueue_options{ task_priority::High }, []()
		{
			PROFILE(L"GarbageCollect");
			RenderSystem::get().get_device().get_heap_factory().garbage_collect();
		});

		Profiler::get().on_frame(frame_counter++);
		

		GUI::UserInterface::size = frame_size;
		if (fps.tick())
		{
			size_t total = 0;
			//for (auto& h : HAL::DescriptorHeapManager::get().heaps)
			//{
			//	if (h)
			//	{
			//		total += h->used_size();
			//	}
			//}


			size_t total_gpu = 0;


			label_fps->text = std::to_string(fps.get()) + " " + std::to_string(RenderSystem::get().get_device().get_vram()) + " "
				+ std::to_string(total) + " " + std::to_string(total_gpu) + " " + std::to_string(graph_usage);
		}

		float frame_dt = (float)main_timer.tick();

		// fire independent work onto thread pool
		auto f_asset = thread_pool::get().enqueue(enqueue_options{ task_priority::High }, []()
		{
			PROFILE(L"AssetManager");
			AssetManager::get().tact();
		});

		auto f_rtx = thread_pool::get().enqueue(enqueue_options{ task_priority::High }, []()
		{
			PROFILE(L"RTX update");
			// RTX::get() lazily constructs the singleton, which builds the DXR state object.
			if (RenderSystem::get().get_device().is_rtx_supported())
				RTX::get().update();
		});

		auto f_times = thread_pool::get().enqueue(enqueue_options{ task_priority::High }, [this, frame_dt]()
		{
			PROFILE(L"push_times");
			stats_panels.push(frame_dt);
		});

		
		// wait for all three before setup_graph
		{ PROFILE(L"async_wait"); f_asset.wait(); f_rtx.wait(); f_times.wait();  f_gc.wait(); }
	   	process_ui(frame_dt);

		swap_chain->wait_for_free();

		{	// ends before present, so CPU FRAME doesn't time it

		{
			static float display_poll = 0.0f;
			display_poll += frame_dt;
			if (display_poll >= 0.5f)
			{
				display_poll = 0.0f;
				swap_chain->refresh_display_info();
			}
			const auto& info = swap_chain->get_display_info();
			auto& display = graph.get_context<Table::UI::DisplayState>();
			display.hdr            = info.hdr;
			display.max_nits       = info.max_nits;
			display.sdr_white_nits = info.sdr_white_nits;
		}

		PROFILE(L"CPU FRAME");
		setup_graph();

		{
			PROFILE(L"add_passes");

			// Hand this frame's asset previews (collected in create_graph)
			// to AssetPreview's instance slots. Every slot is rewritten,
			// including the empty tail: add_passes registers only the
			// filled ones, and a slot left from last frame would capture a
			// widget that may since have been destroyed. More live
			// previews than MaxCount silently drops the excess.
			{
				auto& previews = graph.get_context<AssetPreviewContext>().renders;
				for (uint32_t i = 0; i < Passes::Editor::AssetPreview::MaxCount; ++i)
					pipeline.assetPreview.render_funcs[i] =
						i < previews.size() ? previews[i] : Passes::Editor::AssetPreview::render_func_type{};
			}

			graph.get_context<GUI::UIContext>().target_size = swap_chain->get_size();
			pipeline.add_passes(graph);

		}

		// Register the swapchain as a passed resource only after all passes
		// exist: max_passes (used to pre-size per-state append storage) is
		// captured from passes.size() at resource-creation time.
		{
			auto frame = swap_chain->get_current_frame();
			auto render_target = frame_target();
			graph.builder.pass_texture(FrameGraph::ResourceID::swapchain, render_target,
				render_target == frame ? swap_chain->get_fence() : HAL::FenceWaiter{}, ResourceFlags::Required);
		}

		// This pipeline's [PreSetup] passes' real side effects (PreScene's
		// raytrace_scene->new_frame(), NRD_REBLUR_Execute's ensure_pools(),
		// CubeSky's sun-direction diff) run here, unconditionally, before
		// any pass's own setup() -- see pass_defaults.h's own comment on
		// the option.
		pipeline.run_pre_setups(graph);

		// Snapshots every context field and diffs it against last frame, so
		// a pass whose condition inputs are unchanged can reuse its previous
		// SetupResult (autogen/context_deps.h). Must run after
		// run_pre_setups() -- [PreSetup] hooks write context fields -- and
		// before setup() reads the mask.
		FrameGraph::update_context_dirty_mask(&graph);

		// Contexts are frozen from here: every setup_func is generated and
		// only reads Table:: contexts, and run_pre_setups() above was the
		// last thing that could write one. So the graph this frame will
		// build is fully determined now, which is what makes the key
		// computable before setup() rather than partway through it.
		const uint64_t graph_key = graph.compute_graph_key();

		// Replay a stored plan when one matches, otherwise derive the graph
		// and record it. load_graph is what removes the serial per-pass
		// declare loop; it is gated until validation says the key is sound.
		const bool replayed = graph.use_graph_plan && graph.load_graph(graph_key);
		label_graph_cache->text = replayed ? "Graph: cached" : "Graph: live";
		if (!replayed)
		{
			graph.setup();
			graph.dump_graph(graph_key);
		}
		else if (graph.validate_graph_plan)
		{
			// Round-trip check: re-dumping the state load_graph just restored
			// must reproduce the very plan it came from. dump_graph compares
			// against the stored entry and counts any difference, so a replay
			// that restored something wrong shows up as a mismatch instead of
			// as a corrupted barrier several hundred frames later.
			graph.dump_graph(graph_key);
		}

		graph.compile(swap_chain->frame_index);
			  if (!replayed)	   	graph.dump_graph(graph_key);
		graph.render();

		auto fence = graph.commit_command_lists();
		copy_ui_target_to_swapchain();

		{
			PROFILE(L"reset");
			graph.reset();
		}

		}

		if (frame_counter <= 5)
			Log::get() << "[Render] calling present frame " << frame_counter << Log::endl;
		swap_chain->present_immediate = true;
		swap_chain->present();
		if (frame_counter <= 5)
			Log::get() << "[Render] present returned frame " << frame_counter << Log::endl;

		{
			std::lock_guard<std::mutex> lock(resize_mutex);
			resize_presented = frame_gen;
		}
		resize_cv.notify_all();
	}


	if (alive)
	{

		task_future = thread_pool::get().enqueue(enqueue_options{ task_priority::High }, [this]()
			{
				render();
			});
	}
	else
	{

		promise_end.set_value();
	}
}

void GraphRender::setup_graph()
{
	PROFILE(L"setup_graph");
	graph.start_new_frame();

	// Rebuilt from scratch every frame by the widget tree below: a context
	// outlives the frame, so a preview window closed since the last one
	// would otherwise leave behind a callback capturing its destroyed
	// `this` for add_passes to register.
	graph.get_context<AssetPreviewContext>().renders.clear();

	{
		PROFILE(L"create_graph");
		create_graph(graph);
	}

	static bool gen = false;

	if (!gen && is_key_down(KeyCode('N')))
	{
		{
			//	GUI::Elements::Debug::TimerWatcher::ptr t(new GUI::Elements::Debug::TimerWatcher());
			//	t->init(&Profiler::get());
			//	dock->get_tabs()->add_page("Profiler", t);

			//	GUI::Elements::Debug::TimeGraph::ptr t2(new GUI::Elements::Debug::TimeGraph());



			//docker->get_tabs()->add_button(GUI::Elements::FlowGraph::Manager::get().add_graph(frame_flow_graph));
		}


		gen = true;
		frame_flow_graph->clear();

		frame_flow_graph->fill(graph);
	}
}

void GraphRender::stop()
{

	alive = false;
	task_end.wait();

	// What is left in the queue are UI tasks (a FlowGraph canvas adding its nodes, say) that process_ui would
	// have run under the GUI scope. The UI thread has stopped, so this thread owns the UI now; without the
	// scope add_child's thread check asserts.
	THREAD_SCOPE(GUI);
	while (events::runner::has_tasks())
	{
		PROFILE(L"process_tasks");
		events::runner::process_tasks();
	}
}

void GraphRender::start()
{
	promise_end = {};
	task_end = promise_end.get_future();
	alive = true;
	//task_future = thread_pool::get().enqueue([this]()
	//	{
	render();
	//	});

}

void GraphRender::on_resize(vec2 size)
{
	Log::get() << "[Resize] window resize requested " << size.x << "x" << size.y
		<< " (clamped from previous new_size " << new_size.x << "x" << new_size.y << ")" << Log::endl;
	std::unique_lock<std::mutex> lock(resize_mutex);
	new_size = vec2::max(size, vec2{ 64, 64 });
	const uint64_t target = ++resize_requested;

	// Wait for a frame made at this size (not before the render loop runs; the timeout keeps a
	// stalled renderer from freezing the window).
	if (alive)
		resize_cv.wait_for(lock, std::chrono::milliseconds(100), [&] { return resize_presented >= target; });

	/*bool was_alive = alive;
if (was_alive) stop();

//Sleep(10);
if (was_alive)
{

	start();
	RenderSystem::get().get_device().get_queue(CommandListType::DIRECT)->signal_and_wait();
	RenderSystem::get().get_device().get_queue(CommandListType::COMPUTE)->signal_and_wait();
	RenderSystem::get().get_device().get_queue(CommandListType::COPY)->signal_and_wait();
}*/

}

void GraphRender::on_size_changed(const vec2& r)
{
	UserInterface::on_size_changed(r);
}
