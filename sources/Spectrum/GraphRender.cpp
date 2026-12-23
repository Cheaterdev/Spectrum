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

static UINT64 frame_counter = 0;

std::shared_ptr<HAL::TextureResource> GraphRender::frame_target()
{
	auto frame = swap_chain->get_current_frame();
	const auto& desc = frame->get_desc().as_texture();
	if (desc.Format == HAL::Format::R16G16B16A16_FLOAT)
	{
		ui_target.reset();
		return frame;
	}

	if (!ui_target || ui_target->get_desc().as_texture().Dimensions.x != desc.Dimensions.x
	               || ui_target->get_desc().as_texture().Dimensions.y != desc.Dimensions.y)
	{
		ui_target = std::make_shared<HAL::TextureResource>(RenderSystem::get().device(),
			HAL::ResourceDesc::Tex2D(HAL::Format::R16G16B16A16_FLOAT, { (uint)desc.Dimensions.x, (uint)desc.Dimensions.y }, 1, 1,
				HAL::ResFlags::RenderTarget | HAL::ResFlags::ShaderResource),
			HAL::HeapType::DEFAULT);
	}
	return ui_target;
}

void GraphRender::copy_ui_target_to_swapchain()
{
	if (!ui_target)
		return;

	auto& device = RenderSystem::get().device();
	auto target = swap_chain->get_current_frame();

	auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
	list->begin(L"ui_target_to_swapchain");
	auto& gfx = list->get_graphics();

	HAL::Texture2DView src_view(ui_target, *list);
	HAL::Texture2DView sc_view(target, *list);
	HAL::Format sc_format = target->get_desc().as_texture().Format;

	gfx.set_pipeline<PSOS::Utility::CopyTexture>(PSOS::Utility::CopyTexture::Format(sc_format));
	gfx.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);
	gfx.set_viewport(sc_view.get_viewport());
	gfx.set_scissor(sc_view.get_scissor());

	Slots::Utility::CopyTexture copy;
	copy.GetSrcTex() = src_view.texture2D;
	gfx.set(copy);

	RT::Frame::SingleColor rt;
	rt.GetColor() = sc_view.renderTarget;
	gfx.set_rtv(rt);
	gfx.draw(4);

	list->execute();
}

void GraphRender::on_destroy()
{

	Application::get().shutdown();
}

void GraphRender::backbuffer_test()
{
	auto& device = RenderSystem::get().device();
	auto target = swap_chain->get_current_frame();
	const ivec2 vis = swap_chain->get_size();

	if (!bb_test_src)
		bb_test_src = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::Tex2D(HAL::Format::R8G8B8A8_UNORM, { 4, 4 }, 1, 1, HAL::ResFlags::RenderTarget | HAL::ResFlags::ShaderResource),
			HAL::HeapType::DEFAULT);

	auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
	list->begin(L"backbuffer_test");
	auto& gfx = list->get_graphics();

	HAL::Texture2DView src_view(bb_test_src, *list);
	HAL::Texture2DView sc_view(target, *list);

	{	// whole backbuffer -> magenta
		RT::Frame::SingleColor rt;
		rt.GetColor() = sc_view.renderTarget;
		gfx.set_rtv(rt, HAL::RTOptions::Default | HAL::RTOptions::ClearColor, std::nullopt, std::nullopt, vec4(1, 0, 1, 1));
	}
	{	// 4x4 source -> green
		RT::Frame::SingleColor rt;
		rt.GetColor() = src_view.renderTarget;
		gfx.set_rtv(rt, HAL::RTOptions::Default | HAL::RTOptions::ClearColor, std::nullopt, std::nullopt, vec4(0, 1, 0, 1));
	}
	if (!bb_test_src2)
		bb_test_src2 = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::Tex2D(HAL::Format::R8G8B8A8_UNORM, { 4, 4 }, 1, 1, HAL::ResFlags::RenderTarget | HAL::ResFlags::ShaderResource),
			HAL::HeapType::DEFAULT);
	HAL::Texture2DView src2_view(bb_test_src2, *list);
	{	// 4x4 source #2 -> magenta (for the border)
		RT::Frame::SingleColor rt;
		rt.GetColor() = src2_view.renderTarget;
		gfx.set_rtv(rt, HAL::RTOptions::Default | HAL::RTOptions::ClearColor, std::nullopt, std::nullopt, vec4(1, 0, 1, 1));
	}
	{	// green quad over the visible rect only
		RT::Frame::SingleColor rt;
		rt.GetColor() = sc_view.renderTarget;
		gfx.set_rtv(rt);	// sets viewport+scissor to the whole texture: override below

		HAL::Format sc_format = target->get_desc().as_texture().Format;
		gfx.set_pipeline<PSOS::Utility::CopyTexture>(PSOS::Utility::CopyTexture::Format(sc_format));
		gfx.set_topology(HAL::PrimitiveTopologyType::TRIANGLE, HAL::PrimitiveTopologyFeed::STRIP);

		std::vector<HAL::Viewport> vps(1);
		vps[0].size   = uint2(vis.x, vis.y);
		vps[0].pos    = { 0, 0 };
		vps[0].depths = { 0, 1 };
		gfx.set_viewports(vps);
		gfx.set_scissors(sizer_long{ 0, 0, vis.x, vis.y });

		Slots::Utility::CopyTexture copy;
		copy.GetSrcTex() = src_view.texture2D;
		gfx.set(copy);
		gfx.draw(4);

		// 8 px magenta border on the four edges of the visible rect: visible at the
		// window edges only if the swapchain shows the buffer 1:1 from the top-left.
		copy.GetSrcTex() = src2_view.texture2D;
		gfx.set(copy);
		const int b = 8;
		const sizer_long edges[4] = {
			{ 0, 0, vis.x, b }, { 0, vis.y - b, vis.x, vis.y },
			{ 0, 0, b, vis.y }, { vis.x - b, 0, vis.x, vis.y } };
		for (const auto& e : edges)
		{
			gfx.set_scissors(e);
			gfx.draw(4);
		}
	}

	list->execute_and_wait();
	swap_chain->present();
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
	using tclk = std::chrono::steady_clock;	// TEMP-DEBUG timers (see resize_debug.temp below)
	const auto tp0 = tclk::now();
	auto tp_resize = tp0, tp_async = tp0, tp_ui = tp0, tp_wait = tp0, tp_graph = tp0;
	auto tp_g_setup = tp0, tp_g_compile = tp0, tp_g_render = tp0;
	bool g_replayed = false;
	if (swap_chain) { swap_chain->resize(frame_size); swap_chain->trim_if_idle(); }
	tp_resize = tclk::now();

	{
		std::lock_guard<std::mutex> g(m);

//			if (GetAsyncKeyState('R'))
//			{
//				RenderSystem::get().device().get_queue(HAL::CommandListType::DIRECT)->signal_and_wait();
//				//	RenderSystem::get().device().get_queue(HAL::CommandListType::COMPUTE)->signal_and_wait();
//				//	RenderSystem::get().device().get_queue(HAL::CommandListType::COPY)->signal_and_wait();
//
//				//   AssetManager::get().reload_resources();
//				HAL::pixel_shader::reload_all();
//				HAL::vertex_shader::reload_all();
//				HAL::geometry_shader::reload_all();
//				HAL::hull_shader::reload_all();
//				HAL::domain_shader::reload_all();
//				HAL::compute_shader::reload_all();
//				HAL::library_shader::reload_all();
//				HAL::mesh_shader::reload_all();
//				HAL::amplification_shader::reload_all();
//
////				HAL::Texture::reload_all();
//			}

		auto f_gc = thread_pool::get().enqueue(TaskOptions{ TaskPriority::HIGH }, []()
		{
			PROFILE(L"GarbageCollect");
			RenderSystem::get().device().get_heap_factory().GarbageCollect();
		});

		Profiler::get().on_frame(frame_counter++);
		

		GUI::user_interface::size = frame_size;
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


			label_fps->text = std::to_string(fps.get()) + " " + std::to_string(RenderSystem::get().device().get_vram()) + " "
				+ std::to_string(total) + " " + std::to_string(total_gpu) + " " + std::to_string(graph_usage);
		}

		float frame_dt = (float)main_timer.tick();

		// fire independent work onto thread pool
		auto f_asset = thread_pool::get().enqueue(TaskOptions{ TaskPriority::HIGH }, []()
		{
			PROFILE(L"AssetManager");
			AssetManager::get().tact();
		});

		auto f_rtx = thread_pool::get().enqueue(TaskOptions{ TaskPriority::HIGH }, []()
		{
			PROFILE(L"RTX update");
			// RTX::get() lazily constructs the singleton, which builds the DXR state object.
			if (RenderSystem::get().device().is_rtx_supported())
				RTX::get().update();
		});

		auto f_times = thread_pool::get().enqueue(TaskOptions{ TaskPriority::HIGH }, [this, frame_dt]()
		{
			PROFILE(L"push_times");
			stats_panels.push(frame_dt);
		});

		
		// wait for all three before setup_graph
		{ PROFILE(L"async_wait"); f_asset.wait(); f_rtx.wait(); f_times.wait();  f_gc.wait(); }
		tp_async = tclk::now();
	   	process_ui(frame_dt);

		tp_ui = tclk::now();
		swap_chain->wait_for_free();
		tp_wait = tclk::now();

		if constexpr (kBackbufferTest)
			backbuffer_test();	// TEMP-DEBUG
		if (!kBackbufferTest) {	// TEMP-DEBUG: closed right before the present below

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
		// and record it. LoadGraph is what removes the serial per-pass
		// declare loop; it is gated until validation says the key is sound.
		const bool replayed = graph.use_graph_plan && graph.LoadGraph(graph_key);
		label_graph_cache->text = replayed ? "Graph: cached" : "Graph: live";
		if (!replayed)
		{
			graph.setup();
			graph.DumpGraph(graph_key);
		}
		else if (graph.validate_graph_plan)
		{
			// Round-trip check: re-dumping the state LoadGraph just restored
			// must reproduce the very plan it came from. DumpGraph compares
			// against the stored entry and counts any difference, so a replay
			// that restored something wrong shows up as a mismatch instead of
			// as a corrupted barrier several hundred frames later.
			graph.DumpGraph(graph_key);
		}

		tp_g_setup = tclk::now();
		graph.compile(swap_chain->m_frameIndex);
			  if (!replayed)	   	graph.DumpGraph(graph_key);
		tp_g_compile = tclk::now();
		graph.render();
		tp_g_render = tclk::now();

		auto fence = graph.commit_command_lists();
		copy_ui_target_to_swapchain();
		tp_graph = tclk::now();
		g_replayed = replayed;

		{
			PROFILE(L"reset");
			graph.reset();
		}

		} // TEMP-DEBUG: end of `if (!kBackbufferTest)`

		if (frame_counter <= 5)
			Log::get() << "[Render] calling present frame " << frame_counter << Log::endl;
		static uint64_t prev_present_gen = 0;
		swap_chain->present_immediate = true;	// TEMP-DEBUG: no-vsync test (was: frame_gen != prev_present_gen)
		prev_present_gen = frame_gen;
		if (!kBackbufferTest)	// TEMP-DEBUG: backbuffer_test() presents itself
		swap_chain->present();
		if (frame_counter <= 5)
			Log::get() << "[Render] present returned frame " << frame_counter << Log::endl;

		{
			std::lock_guard<std::mutex> lock(resize_mutex);
			resize_presented = frame_gen;
		}
		resize_cv.notify_all();

		{	// TEMP-DEBUG: where a frame made for a new window size spends its time
			static uint64_t logged_gen = 0;
			if (frame_gen != logged_gen)
			{
				logged_gen = frame_gen;
				const auto tp_end = tclk::now();
				auto ms = [](tclk::time_point a, tclk::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
				FILE* f = nullptr;
				if (fopen_s(&f, "resize_debug.temp", "a") == 0 && f)
				{
					fprintf(f, "frame for gen %llu (%dx%d): swapchain_resize %.1f, async_wait %.1f, process_ui %.1f, wait_for_free %.1f, [add_passes+setup %.1f (%s), compile %.1f, render %.1f, commit %.1f], reset+present %.1f, total %.1f ms\n",
						(unsigned long long)frame_gen, frame_size.x, frame_size.y,
						ms(tp0, tp_resize), ms(tp_resize, tp_async), ms(tp_async, tp_ui), ms(tp_ui, tp_wait),
						ms(tp_wait, tp_g_setup), g_replayed ? "cached" : "live", ms(tp_g_setup, tp_g_compile), ms(tp_g_compile, tp_g_render), ms(tp_g_render, tp_graph),
						ms(tp_graph, tp_end), ms(tp0, tp_end));
					RECT rc_now = {};
					GetClientRect(get_hwnd(), &rc_now);
					const int cw = rc_now.right - rc_now.left, ch = rc_now.bottom - rc_now.top;
					fprintf(f, "   window client right after present: %dx%d  (frame was %dx%d, %s)\n", cw, ch, frame_size.x, frame_size.y,
						(cw == frame_size.x && ch == frame_size.y) ? "match" : "STALE: window already bigger/smaller");
					fclose(f);
				}
			}
		}
	}


	if (alive)
	{

		task_future = thread_pool::get().enqueue(TaskOptions{ TaskPriority::HIGH }, [this]()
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

	if (!gen && GetAsyncKeyState('N'))
	{
		{
			//	GUI::Elements::Debug::TimerWatcher::ptr t(new GUI::Elements::Debug::TimerWatcher());
			//	t->init(&Profiler::get());
			//	dock->get_tabs()->add_page("Profiler", t);

			//	GUI::Elements::Debug::TimeGraph::ptr t2(new GUI::Elements::Debug::TimeGraph());



			//docker->get_tabs()->add_button(GUI::Elements::FlowGraph::manager::get().add_graph(frameFlowGraph));
		}


		gen = true;
		frameFlowGraph->clear();

		frameFlowGraph->fill(graph);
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
	while (Events::Runner::has_tasks())
	{
		PROFILE(L"process_tasks");
		Events::Runner::process_tasks();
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
	{
		const auto w0 = std::chrono::steady_clock::now();
		const bool ok = resize_cv.wait_for(lock, std::chrono::milliseconds(100), [&] { return resize_presented >= target; });
		FILE* f = nullptr;	// TEMP-DEBUG
		if (fopen_s(&f, "resize_debug.temp", "a") == 0 && f)
		{
			fprintf(f, "on_resize gen %llu (%.0fx%.0f): waited %.1f ms%s\n", (unsigned long long)target, size.x, size.y,
				std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - w0).count(), ok ? "" : " (TIMEOUT)");
			fclose(f);
		}
	}

	/*bool was_alive = alive;
if (was_alive) stop();

//Sleep(10);
if (was_alive)
{

	start();
	RenderSystem::get().device().get_queue(CommandListType::DIRECT)->signal_and_wait();
	RenderSystem::get().device().get_queue(CommandListType::COMPUTE)->signal_and_wait();
	RenderSystem::get().device().get_queue(CommandListType::COPY)->signal_and_wait();
}*/

}

void GraphRender::on_size_changed(const vec2& r)
{
	user_interface::on_size_changed(r);
}
