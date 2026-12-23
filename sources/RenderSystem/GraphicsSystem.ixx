export module Graphics:System;

import Core;
import HAL;

// Manages the lifecycle of all graphics singletons in the correct order.
// Calls RenderSystem::create() internally to create the device.
// Returns nullptr from create() if no suitable GPU is found.
export class GraphicsSystem : public Singleton<GraphicsSystem>
{
    friend class Singleton<GraphicsSystem>;

public:
    static std::shared_ptr<GraphicsSystem> create_singleton();

    GraphicsSystem() = default;
    ~GraphicsSystem() override;

    static HAL::Device& device();
};
