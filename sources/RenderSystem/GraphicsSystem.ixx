export module Graphics:System;

import Core;
import HAL;

// Manages the lifecycle of all graphics singletons in the correct order.
// Calls RenderSystem::create() internally to create the device.
// Returns nullptr from create() if no suitable GPU is found.
export class GraphicsSystem : public singleton<GraphicsSystem>
{
    friend class singleton<GraphicsSystem>;

public:
    static std::shared_ptr<GraphicsSystem> create_singleton();

    GraphicsSystem() = default;
    ~GraphicsSystem() override;

    static HAL::Device& get_device();
};
