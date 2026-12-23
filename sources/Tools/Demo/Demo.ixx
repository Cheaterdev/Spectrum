// The demo screen both hosts run: the engine's UI tree over a lit scene (the real GBuffer, sun-light and sky
// passes through the FrameGraph), a camera driven by touch or mouse, and the final copy into the swapchain.
// Nothing here knows the window system: a host (the Android activity, the Windows `demo` command) owns the
// surface, creates the swapchain and the FP16 target, forwards input to ui(), and calls draw_frame().
export module Demo;

import Core;
import HAL;
import GUI;

export namespace demo
{
	// Layout unit: 1 = 1 dp. A host passes the display's density (1 on a desktop at 96 dpi).
	void set_density(float density);

	// Before the first frame: VSM shadows on (default) or off, and the window/graphs drawn over the scene.
	void set_shadows(bool enabled);
	void set_ui_visible(bool visible);

	// Input for the widget tree, from any thread: it is applied at the start of the next frame, on the GUI thread.
	void post_input(std::function<void(GUI::user_interface&)> input);
	void set_start_tab(int tab);   // 0 Game, 1 Frame debugger, 2 Profiler, 3 Properties, 4 Log

	// The FP16 target the frame graph renders the screen into; a host recreates it whenever its swapchain does.
	// Sampled by the final copy, hence ShaderResource next to RenderTarget.
	std::shared_ptr<HAL::TextureResource> make_target(HAL::Device& device, ivec2 size);

	// One frame into `swap`'s current image. The first call builds the UI and the scene (loading the skin,
	// sky and mesh assets), which takes a moment.
	void draw_frame(HAL::Device& device, HAL::SwapChain& swap, const std::shared_ptr<HAL::TextureResource>& ui_target, int frame);

	// The UI tree: null until the first frame. Hosts forward input to it (touch_event, mouse_*_event_internal).
	std::shared_ptr<GUI::user_interface> ui();

	// Drops the per-surface state; the next frame lays the screen out again for the new size.
	void surface_changed();
}
