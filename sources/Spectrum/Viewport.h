#pragma once
import Graphics;
import GUI;
import HAL;
import ppl;
import Core;
import FrameGraph;
import FrameGraphDebug;
import TextEngine;

using namespace FrameGraph;
using namespace HAL;

class tick_timer
{
	std::chrono::time_point<std::chrono::system_clock> last_tick;

public:
	tick_timer() : last_tick(std::chrono::system_clock::now())
	{
	}

	double tick()
	{
		std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
		std::chrono::duration<double> elapsed_seconds = now - last_tick;
		last_tick = now;
		return elapsed_seconds.count();
	}
};

class triangle_drawer : public GUI::Elements::image, public GraphGenerator, VariableContext
{
	stencil_renderer::ptr stenciler;

	GUI::Elements::label::ptr info;

	size_t time = 0;

	struct EyeData : public Events::prop_handler
	{
		using ptr = std::shared_ptr<EyeData>;
		first_person_camera cam;


		explicit EyeData(HAL::RootSignature::ptr sig)
		{}
	};

public:
	first_person_camera cam;
	debug_view::ptr debug_window;

	using ptr = std::shared_ptr<triangle_drawer>;
	//	PostProcessGraph::ptr render_graph;

	Variable<bool> downsampled = { true, "downsampled", this };

	GUI::Elements::circle_selector::ptr sun_direction_circle;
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

	~triangle_drawer();
	triangle_drawer();

	float scale_speed = 0;
	vec2 wheel_pos;

	bool on_wheel(mouse_wheel type, float value, vec2 pos) override;

	void think(float dt) override;

	Graph* last_graph = nullptr;
	tick_timer my_timer;
	ResourceAllocInfo* debug_tex_handle = nullptr;

	void generate(Graph& graph) override;

	void draw(base::Context& t) override;


	void on_bounds_changed(const rect& r) override;
};

// Floating debug-view selector over the viewport: each button sets the graph's
// DebugContext::mode, which repoints what UI_Render composites.
GUI::base::ptr create_viewport_toolbar(Graph& graph);
