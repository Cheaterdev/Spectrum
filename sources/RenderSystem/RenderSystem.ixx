export module RenderSystem;

import HAL;
import Core;

export class RenderSystem : public singleton<RenderSystem>
{
	friend class singleton<RenderSystem>;

	std::shared_ptr<HAL::Device> device;

	static std::shared_ptr<HAL::Device> select_adapter();

public:
	explicit RenderSystem(std::shared_ptr<HAL::Device> device)
		: device(std::move(device)) {}

	~RenderSystem() override = default;

	static std::shared_ptr<RenderSystem> create_singleton();

	// Set before create(): it then builds only the PSO sets the UI draws with. GraphicsSystem::start_background_startup()
	// does the rest, except the sets only the tests draw with, which are left out. Off for the tests and tools, which
	// expect everything after create().
	static inline bool background_startup = false;

	// The other PSO sets, on the thread pool; EnginePSOHolder::progress() tells how far they are.
	void build_background_psos();

	HAL::Device& get_device() const { return *device; }
};
