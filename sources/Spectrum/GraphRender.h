#pragma once
#include "Viewport.h"
#include "LoadingScreen.h"

import Core;
import HAL;
import Graphics;
import GUI;
import FrameGraph;
import FrameGraphDebug;
import Generated.UI.Pipelines;
import NativeWindow;

// The application window: the UI tree, the frame graph and the loop that renders them.
// The frame is in GraphRender.cpp, the constructor and the UI in GraphRender.UI.cpp.
class GraphRender : public GUI::NativeWindow, public GUI::UserInterface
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
	GUI::CommandRegistry commands;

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

	// Set until every PSO is built and GraphicsSystem has started. The editor UI, and with it every member below, does not exist before that.
	LoadingScreen::ptr loading;
	void create_editor();
	void finish_loading();

	// Streamline takes longer to start than the editor, so this runs between two frames of either screen.
	void finish_streamline();
	ViewportToolbar viewport_toolbar;

	GUI::Elements::Label::ptr label_fps;
	GUI::Elements::Label::ptr label_tiles;
	GUI::Elements::Label::ptr label_graph_cache;
	GUI::Elements::Label::ptr instance_info;

	StatsPanels stats_panels;

	std::shared_ptr<SceneViewport> drawer;
	std::shared_ptr<SceneViewport> drawer2;
	std::shared_ptr<FrameFlowGraph> frame_flow_graph;
	GUI::Base::ptr area;

	size_t graph_usage = 0;
		Pipelines::UI::UIPipeline pipeline;
public:
	void on_destroy() override;

	virtual void render();
	void setup_graph();

	GUI::Elements::DockBase::ptr docker;

	// Doesn't make GraphRender itself derive VariableContext (it already
	// inherits GUI::Base's add_child(GUI::Base::ptr) via GUI::UserInterface;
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
