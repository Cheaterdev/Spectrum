export module FrameGraphDebug;

export import "defines.h";
import Core;
import HAL;


import GUI;
import FrameGraph;
import Graphics;
			import windows;

using namespace HAL;

// ---------------------------------------------------------------------------
//  ResourcePreview — universal GPU resource preview widget.
//
//  Given any HAL::ResourceView (texture 2D / 2D-array / 3D / cube, or a
//  buffer) via set_source(), it renders a pannable / zoomable preview into an
//  image (3D volumes get an orbitable camera; buffers show a value tree).
//  Call render(context) from inside a pass while the source is readable — the
//  FrameGraph timeline does this from process_debug_resource; an asset window
//  can drive it from its own pass.
// ---------------------------------------------------------------------------
// Emoji marking the kind of a resource, UTF-8 spelled out as bytes so the source encoding doesn't matter.
// Each is a single code point (palette, ice cube, game die, package, tree).
export namespace ResourceIcons
{
	inline constexpr const char* texture_2d = "\xF0\x9F\x8E\xA8"; // U+1F3A8
	inline constexpr const char* texture_3d = "\xF0\x9F\xA7\x8A"; // U+1F9CA
	inline constexpr const char* cube       = "\xF0\x9F\x8E\xB2"; // U+1F3B2
	inline constexpr const char* buffer     = "\xF0\x9F\x93\xA6"; // U+1F4E6
	inline constexpr const char* bvh         = "\xF0\x9F\x8C\xB3"; // U+1F333
}

// Small panel that follows the cursor over a preview: a swatch of the picked colour (opaque half / alpha-blended half)
// with text rows added as children by the owner.
export class PreviewHUD : public GUI::Base
{
public:
	using ptr = std::shared_ptr<PreviewHUD>;

	float4 color = { 0.0f, 0.0f, 0.0f, 1.0f }; // as displayed in the preview (display gamma already applied)
	float  alpha = 1.0f;

	virtual void draw(Context& c) override;
};

// Log-scaled histogram of the previewed texture, one set of bars per enabled channel. Fed from the GPU histogram
// pass (bins in stats.hlsli order: 4 channels x 256), drawn in the preview's Stats tab.
export class HistogramView : public GUI::Base
{
public:
	using ptr = std::shared_ptr<HistogramView>;

	std::vector<uint> bins = std::vector<uint>(4 * 256, 0u);
	uint total        = 0;     // samples that went into the bins
	uint channel_mask = 0xF;   // bit 0..3 = R,G,B,A, same as the preview's channel tick boxes

	virtual void draw(Context& c) override;
};

export class ResourcePreview : public GUI::Base
{
	GUI::Elements::Image::ptr                                       img;
	// concrete type is GUI::Elements::TreeView<member_item, ObjectTreeCreator>;
	// held as base here to avoid template resolution issues in the module interface.
	GUI::Base::ptr                                                  buffer_tree;
	GUI::Elements::Label::ptr                                       type_lbl;
	GUI::Elements::Label::ptr                                       dim_lbl;
	GUI::Elements::Label::ptr                                       name_lbl;

	// What we are previewing. get_desc()/get_resource() come off the view.
	std::shared_ptr<HAL::ResourceView> source;
	std::string                        title;   // kept for refresh_source's full-reset path

	// Texture produced on the render thread; handed to img via run_on_ui.
	std::shared_ptr<HAL::Texture> current_tex;

	// Render-thread-only flags (reset by set_source).
	bool fit_done      = false;
	bool buffer_inited = false;

	// Cached image widget size: UI thread writes, render thread reads.
	volatile int view_w = 64;
	volatile int view_h = 64;

	// Selected mip / array slice: UI thread writes, render thread reads.
	volatile int sel_mip   = 0;
	volatile int sel_array = 0;

	GUI::Elements::ComboBox::ptr mip_combo;
	GUI::Elements::ComboBox::ptr array_combo;

	// Selector extents (UI thread); the prev/next buttons clamp against them.
	int mip_count   = 1;
	int array_count = 1;

	// Visible channels, bit 0..3 = R,G,B,A: UI thread writes, render thread reads.
	volatile int channel_mask = 0xF;
	GUI::Elements::Button::ptr prev_mip, next_mip, prev_array, next_array;

	volatile int refit = 0; // set by the Reset button, consumed by render()

	// Pixel under the cursor, in preview-image pixels (-1 = cursor is elsewhere): UI thread writes, render thread reads.
	volatile int cursor_x = -1;
	volatile int cursor_y = -1;

	// Which toolbar tools apply depends on the resource: R/G/B/A need a shader that honours the channel mask
	// (2D, 2D-array, cube); Reset, the pixel readout and the stats need the flat pan/zoom view (2D, 2D-array).
	// Buffers and 3D volumes have neither. The tools that don't apply are hidden.
	volatile bool pixel_tools = true;
	bool          pick_valid  = false;   // UI thread: the texel under the cursor is inside the texture, not the margin around it
	GUI::Elements::CheckBox::ptr channel_check[4];
	GUI::Elements::Label::ptr     channel_label[4];
	GUI::Elements::Button::ptr    reset_btn;

	// A tick box with its letters: how a tool of the second toolbar row is held so it can be hidden.
	struct TickTool
	{
		GUI::Elements::CheckBox::ptr box;
		GUI::Elements::Label::ptr     text;
		void show(bool v) const { if (box) box->visible = v; if (text) text->visible = v; }
	};

	// Second toolbar row. Exposure and the linear view work for 2D, 2D-array and cube; the alpha checkerboard and
	// the normal-map view only for 2D / 2D-array. UI thread writes, render thread reads.
	GUI::Base::ptr                 bar;
	GUI::Elements::Label::ptr      ev_label;
	GUI::Elements::FloatSlider::ptr ev_slider;
	TickTool                      linear_tool, checker_tool, normal_tool;
	volatile float exposure = 0.0f;   // stops (EV)
	volatile int   linear   = 0;      // 1 = show linear values, no display gamma
	volatile int   checker  = 0;      // 1 = composite over a checkerboard by alpha
	volatile int   normal   = 0;      // 1 = normal-map view

	// Info tab (type, size, format, ...) and Stats tab (min / max / average, from the histogram pass).
	GUI::Elements::Label::ptr format_lbl, mips_lbl, memory_lbl, flags_lbl;
	GUI::Elements::Label::ptr min_lbl, max_lbl, avg_lbl;
	HistogramView::ptr       histogram;

	void set_tools(bool channels, bool flat_view);

	// The Reset button: re-fit the view and put every display setting back (exposure, linear, checker, normal view, channels).
	void reset_view();

	// Floating readout next to the cursor: texel position, values, hex and a colour swatch.
	PreviewHUD::ptr          hud;
	GUI::Elements::Label::ptr pixel_lbl, value_lbl, hex_lbl;

	// Once the user pans or zooms, a resize no longer re-fits the image. fit_size is the view size of the last fit.
	bool  user_view = false;
	uint2 fit_size  = { 0, 0 };

	// Picked texel + histogram bins written by the preview shaders (layout in stats.hlsli). Render thread only.
	std::shared_ptr<HAL::StructuredBufferView<uint>> stats;

	// UI thread. Mip and array selectors are shown only when they have more than one entry.
	void set_selectors_visible(bool mips, bool arrays);
	void select_mip(int mip);
	void select_array(int index);

	// Pan / zoom / camera state — guarded by state_mutex.
	mutable thread::lockable::mutex state_mutex;
	float2              pan   = { 0.0f, 0.0f };
	float               view_scale = 1.0f;
	ThirdPersonCamera cam_3d;

	bool dragging = false;
	vec2 drag_start;
	vec2 prev;

public:
	using ptr = std::shared_ptr<ResourcePreview>;

	ResourcePreview();

	// Point the preview at a new resource. Resets fit/zoom and re-populates the
	// mip / array selectors on the next render. title labels the info panel.
	void set_source(std::shared_ptr<HAL::ResourceView> source, const std::string& title = "");

	// Re-point at the current frame's incarnation of the same logical resource.
	// FrameGraph placement reassigns ResourceAllocInfo::view every frame
	// (aliasing can move it; resize recreates it) — call this before render()
	// each capture. Same view: no-op. Same desc, new view (moved by aliasing):
	// swaps the source, keeps pan/zoom/UI. Different desc (resize): full
	// set_source reset.
	void refresh_source(std::shared_ptr<HAL::ResourceView> source);

	// Render the current source into the preview image. Must run inside a pass
	// while source is in a shader-readable state.
	void render(FrameGraph::FrameContext* context);

	virtual bool   on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;
	virtual bool   on_mouse_move(vec2 pos) override;
	virtual void   on_mouse_leave(vec2 pos) override;
	virtual bool   on_wheel(MouseWheel type, float value, vec2 wpos) override;
	virtual ::sizer update_layout(::sizer r, float scale) override;
};

export class FrameGraphDebug
{
public:
	// Phone layout: the details dock is hidden until something is selected, then covers the timeline
	// (with a back button), and one finger pans it. Set before create_debug_layout.
	static inline bool compact = false;
	static inline float ui_scale = 1.0f;   // multiplies the timeline's fixed sizes; host it in a layout-scale-1 parent

	static GUI::Base::ptr  create_debug_layout(FrameGraph::Graph& graph);
	static GUI::Base::ptr  create_timeline_layout(FrameGraph::Graph& graph);
};

// The passes of one frame and the resources between them, as a node graph.
export class FrameFlowGraph : public ::FlowGraph::Graph
{
public:
	void fill(FrameGraph::Graph& graph);
};
