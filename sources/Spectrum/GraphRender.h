#pragma once
#include "Platform/Window.h"
#include "Viewport.h"
#include "FrameFlowGraph.h"
#include "StatsPanels.h"

import Core;
import HAL;
import Graphics;
import GUI;
import FrameGraph;

class count_meter
{
	double time = 0;
	tick_timer t;
	unsigned int ticks = 0;

	double average = 0;

public:
	bool tick()
	{
		time += t.tick();
		ticks++;

		if (time > 1)
		{
			average = ticks / time;
			ticks = 0;
			time = 0;
			return true;
		}

		return false;
	}

	float get()
	{
		return (float)average;
	}
};

// The application window: the UI tree, the frame graph and the loop that renders them.
// The frame is in GraphRender.cpp, the UI built by the constructor in GraphRender.UI.cpp.
class GraphRender : public Window, public GUI::user_interface
{
	HAL::SwapChain::ptr swap_chain;

	// The UI pipelines are built for an FP16 scRGB target. When the surface is 8-bit (Vulkan on a display that
	// offers no FP16 surface format) the frame renders into this FP16 target instead, and present_target()
	// copies it into the swapchain through the CopyTexture pipeline, whose shader gamma-encodes for UNORM targets
	// (so the swapchain must not be an _SRGB format, which would encode a second time).
	std::shared_ptr<HAL::TextureResource> ui_target;

	std::shared_ptr<HAL::TextureResource> frame_target();
	void copy_ui_target_to_swapchain();

	// The application's actions, defined once (the File commands so far); the ribbon shows
	// them and their shortcuts work through its key hook.
	GUI::command_registry commands;

	tick_timer main_timer;
	ivec2 new_size;

	// Lock-step resize: on_resize() (WM_SIZE, message thread) publishes the size and waits
	// until render() (thread pool) has presented a frame made at it, so the window and the
	// picture change together instead of the picture lagging a few frames behind.
	std::mutex resize_mutex;
	std::condition_variable resize_cv;
	uint64_t resize_requested = 0;
	uint64_t resize_presented = 0;

	std::future<void> task_future;
	std::future<void> task_end;
	std::promise<void> promise_end;

	FrameGraph::Graph graph;
	bool alive = false;
	count_meter fps;

	GUI::Elements::label::ptr label_fps;
	GUI::Elements::label::ptr label_tiles;
	GUI::Elements::label::ptr label_graph_cache;
	GUI::Elements::label::ptr instance_info;

	StatsPanels stats_panels;

	std::shared_ptr<triangle_drawer> drawer;
	std::shared_ptr<triangle_drawer> drawer2;
	std::shared_ptr<FrameFlowGraph> frameFlowGraph;
	GUI::base::ptr area;


	size_t graph_usage = 0;
		Pipelines::UI::UIPipeline pipeline;
public:
	void on_destroy() override;

	// TEMP-DEBUG: bypass the frame graph and look at what the oversized swapchain
	// presents. The whole backbuffer is cleared magenta, then a green quad is drawn
	// with viewport/scissor = the visible size. If SetSourceSize is honoured the
	// window is all green; if the whole texture is shown stretched, the green is
	// only the top-left (visible/capacity) part of the window.
	// (A clear can't be restricted by scissor/viewport in D3D12, only by pRects,
	// hence the draw.)
	static constexpr bool kBackbufferTest = false;
	std::shared_ptr<HAL::TextureResource> bb_test_src, bb_test_src2;
	void backbuffer_test();
	virtual void render();
	void setup_graph();

	GUI::Elements::dock_base::ptr docker;

	// Doesn't make GraphRender itself derive VariableContext (it already
	// inherits GUI::base's add_child(GUI::base::ptr) via GUI::user_interface;
	// adding a second, unrelated add_child from VariableContext would make
	// every existing unqualified add_child(...) call elsewhere in this class
	// ambiguous) -- a plain owned context, same as AssetRenderer::preview_context.
	std::unique_ptr<VariableContext> graph_context = VariableContext::create(L"GraphRender");

	GraphRender();
	~GraphRender() override;

	void stop();
	void start();
	void on_resize(vec2 size) override;
	void on_size_changed(const vec2& r) override;
};
