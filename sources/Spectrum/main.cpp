#include "GraphRender.h"
#include "SavedFiles.h"

import GUI;
import Graphics;
import HAL;
import ppl;
import Core;

using namespace HAL;

class RenderApplication : public Application
{
	friend class Singleton<Application>;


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
		FileSystem::get().register_provider(std::make_shared<native_file_provider>());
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
		RenderSystem::get().device().wait_idle();
		main_window = nullptr;
		scheduler::reset();
		GraphicsSystem::reset();
	}


	void on_tick() override
	{
	//	if (GetAsyncKeyState(VK_ESCAPE))
	//		shutdown();

		Window::process_messages();
	}

	std::vector<std::string> file_open(const std::string& Name, const std::string& StartPath,
		const std::string& Extension) override
	{
		return Window::file_open(Name, StartPath, Extension);
	}
};

void SetupDebug()
{
	Log::create<WinErrorLogger>();
	FileTXTLogger::create();
	VSOutputLogger::create();
	//  ConsoleLogger::create();
	Log::get().set_logging_level(Log::LEVEL_ALL);
	// Here we can disable some of notification types
	ClassLogger<resource_system>::get().set_logging_level(Log::LEVEL_INFO);
	ClassLogger<Resource>::get().set_logging_level(Log::LEVEL_INFO);
	ClassLogger<HAL::Resource>::get().set_logging_level(Log::LEVEL_INFO);
	Log::get() << Log::LEVEL_INFO << "info text" << Log::endl;
	Log::get() << Log::LEVEL_WARNING << "warning text" << Log::endl;
	Log::get() << Log::LEVEL_DEBUG << "debug text" << Log::endl;
	Log::get() << Log::LEVEL_ERROR << "error text" << Log::endl;
}

struct test
{
	std::string str = "wtf";
	vec4 data = { 1, 2, 3, 4 };

	std::vector<vec2> vec;

	test()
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

int APIENTRY WinMain(_In_ HINSTANCE hinst,
	_In_opt_ HINSTANCE,
	_In_ LPTSTR,
	_In_ int)
{
//	setlocale(LC_ALL, "");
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
	SetupDebug();

	EVENT("start");
	Log::get() << thread_pool::get().describe() << Log::endl;
	Application::create<RenderApplication>();
	EVENT("create");


	// There can be error while creating, so test
	if (Application::is_good())
	{
		EVENT("run");
		Application::get().run(); // TODO: Create task and run engine (scheduling tasks)
		Application::reset();
	}

	else
		result_code = S_FALSE;

	CounterManager::get().print();
	EVENT("end");
	CoUninitialize();

	return result_code;
}
