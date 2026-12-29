#include "GraphRender.h"
#include "SavedFiles.h"

import GUI;
import NativeWindow;
import Graphics;
import HAL;
import Core;

import <windows/windows_includes.h>;
import windows;

using namespace HAL;

class RenderApplication : public Application
{
	friend class singleton<Application>;

	std::shared_ptr<GraphRender> main_window;
#ifdef OCULUS_SUPPORT
	std::shared_ptr<OVRRender> ovr;
#endif
	// TODO:: shared_objects
	std::atomic<bool> need_reload_resource;
	std::atomic<bool> need_print_screen;

protected:
	RenderApplication()
	{
		THREAD_SCOPE(GUI);
		FileSystem::get().register_provider(std::make_shared<NativeFileProvider>());
		RenderSystem::background_startup = true;
		GraphicsSystem::create();

		main_window = std::make_shared<GraphRender>();
		main_window->start();
	}

	~RenderApplication() override
	{
		shutdown();
		main_window->stop();
		// The window owns the swapchain; its images and semaphores must be idle
		// before it is destroyed.
		RenderSystem::get().get_device().wait_idle();
		main_window = nullptr;
		// Resetting the scheduler ends the thread pool, which first runs everything still queued. The startup goes before
		// the PSOs: its assets may be using them.
		GraphicsSystem::get().cancel_startup();
		RenderSystem::get().get_device().get_engine_pso_holder().cancel();
		scheduler::reset();
		GraphicsSystem::reset();
	}

	void on_tick() override
	{
		GUI::NativeWindow::process_messages();
	}

	std::vector<std::string> file_open(const std::string& name, const std::string& start_path,
		const std::string& extension) override
	{
		return GUI::NativeWindow::file_open(name, start_path, extension);
	}
};

void setup_debug()
{
	Log::create<ErrorDialogLog>();
	FileTXTLogger::create();
	VSOutputLogger::create();
	Log::get().set_logging_level(Log::level_all);
	// Here we can disable some of notification types
	ClassLogger<ResourceSystem>::get().set_logging_level(Log::level_info);
	ClassLogger<Resource>::get().set_logging_level(Log::level_info);
	ClassLogger<HAL::Resource>::get().set_logging_level(Log::level_info);
	Log::get() << Log::level_info << "info text" << Log::endl;
	Log::get() << Log::level_warning << "warning text" << Log::endl;
	Log::get() << Log::level_debug << "debug text" << Log::endl;
	Log::get() << Log::level_error << "error text" << Log::endl;
}

struct Test
{
	std::string str = "wtf";
	vec4 data = { 1, 2, 3, 4 };

	std::vector<vec2> vec;

	Test()
	{
		vec.emplace_back(1, 2);
		vec.emplace_back(3, 4);
		vec.emplace_back(5, 6);
	}

	template <class T = void>
	void foo() requires(false)
	{}

	SERIALIZE()
	{
		ar&  NVP(str)& NVP(data)& NVP(vec);
	}
} v;

#include <shellscalingapi.h>

int APIENTRY WinMain(HINSTANCE hinst,
	HINSTANCE,
	LPTSTR,
	int)
{
	CoInitialize(NULL);
	SetProcessDpiAwareness(PROCESS_PER_MONITOR_DPI_AWARE);

	// Scratch output from debugging sessions (*.temp, gitignored) is per-run: clear the working directory's leftovers.
	{
		std::error_code ec;
		for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::current_path(ec), ec))
			if (entry.is_regular_file(ec) && entry.path().extension() == ".temp")
				std::filesystem::remove(entry.path(), ec);
	}

	FlowGraph::FlowSystem::get().register_node("file", load_flow_graph);

	MaterialXLibrary::get().register_nodes(to_path("materialx"), to_path("shaders/materialx/mx_stdlib.hlsl"));

	auto result_code = 0;
	setup_debug();

	log_event("start");
	Log::get() << thread_pool::get().describe() << Log::endl;
	Application::create<RenderApplication>();
	log_event("create");

	// There can be error while creating, so test
	if (Application::is_good())
	{
		log_event("run");
		Application::get().run(); // TODO: Create task and run engine (scheduling tasks)
		Application::reset();
	}

	else
		result_code = 1;

	CounterManager::get().print();
	log_event("end");
	CoUninitialize();

	return result_code;
}
