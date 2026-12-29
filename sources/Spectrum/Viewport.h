#pragma once
import Graphics;
import GUI;
import HAL;
import Core;
import FrameGraph;
import FrameGraphDebug;
import TextEngine;

using namespace FrameGraph;
using namespace HAL;

class SceneViewport : public GUI::Elements::Image, public GraphGenerator, VariableContext
{
	StencilRenderer::ptr stenciler;

	GUI::Elements::Label::ptr info;

	size_t time = 0;

	struct EyeData : public events::prop_handler
	{
		using ptr = std::shared_ptr<EyeData>;
		FirstPersonCamera cam;

		explicit EyeData(HAL::RootSignature::ptr sig)
		{}
	};

public:
	FirstPersonCamera cam;
	DebugView::ptr debug_window;

	using ptr = std::shared_ptr<SceneViewport>;

	Variable<bool> downsampled = { true, "downsampled", this };

	GUI::Elements::CircleSelector::ptr sun_direction_circle;
	Variable<bool> auto_rotate_sun = { false, "Auto rotate sun", this };

	float sun_rotation_angle = 0;
	static constexpr float sun_rotation_speed = 0.2f; // radians/sec

	int visible_count;

	Scene::ptr scene;
	float draw_time;
	MeshAssetInstance::ptr instance;

	// The scene frame itself (pipeline, VSM, sky, GI, scene renderers); this
	// widget adds the editor around it: camera input, gizmos, debug view.
	std::unique_ptr<SceneFrameRenderer> renderer;

	~SceneViewport();
	SceneViewport();

	float scale_speed = 0;
	vec2 wheel_pos;

	bool on_wheel(MouseWheel type, float value, vec2 pos) override;

	void think(float dt) override;

	Graph* last_graph = nullptr;
	tick_timer my_timer;
	ResourceAllocInfo* debug_tex_handle = nullptr;

	void generate(Graph& graph) override;

	void draw(Base::Context& t) override;

	void on_bounds_changed(const rect& r) override;
};

// Floating debug-view selector over the viewport: each button sets the graph's
// DebugContext::mode, which repoints what UI_Render composites.
struct ViewportToolbar
{
	GUI::Base::ptr panel;
	GUI::Elements::ComboBox::ptr upscaler;
};
ViewportToolbar create_viewport_toolbar(Graph& graph);

// The DLSS upscalers and their settings, those that work on this machine. Call once dlss_started is set.
void add_dlss_controls(const ViewportToolbar& target);
