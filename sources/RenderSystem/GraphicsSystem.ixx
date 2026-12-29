export module Graphics:System;

import Core;
import HAL;

// Manages the lifecycle of all graphics singletons in the correct order.
// Calls RenderSystem::create() internally to create the device.
// Returns nullptr from create() if no suitable GPU is found.
export class GraphicsSystem : public singleton<GraphicsSystem>
{
	friend class singleton<GraphicsSystem>;

	async::task<> startup_task;
	std::future<void> streamline_task;
	std::atomic<bool> streamline_finished = false;
	std::atomic<uint> startup_finished = 0;
	uint startup_total = 0;
	std::atomic<bool> startup_cancelled = false;

	void run_startup_step(const std::function<void()>& step);
	void start_streamline();
	void load_engine_assets();
	void create_rtx();
	async::task<> load_engine_assets_async(bool meshes);
	void wait_for_startup();

public:
	static std::shared_ptr<GraphicsSystem> create_singleton();

	GraphicsSystem() = default;
	~GraphicsSystem() override;

	// With RenderSystem::background_startup, create() returns once the GUI can draw text, and until finish_startup() only
	// the GUI may be used. start_background_startup() loads the rest: the other PSOs, ray tracing, the engine assets and
	// Streamline. Call it once a frame is on screen: started earlier, that work slows down everything the window needs.
	// The engine assets are loaded after before_assets, which counts as a step of startup_progress().
	void start_background_startup(async::task<> before_assets);

	// Without Streamline, which takes seconds longer and which nothing has to wait for.
	struct Progress { uint finished, total; };
	Progress startup_progress() const { return { startup_finished, startup_total }; }

	// Waits for what startup_progress() covers and creates what depends on it.
	void finish_startup();

	// From then on the app can attach its swapchain and set dlss_started. Also true when Streamline could not start.
	bool is_streamline_finished() const { return streamline_finished; }

	// Before the thread pool goes away: skips the assets not started yet and waits for the rest, Streamline included.
	void cancel_startup();

	static HAL::Device& get_device();
};
