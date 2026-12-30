export module Test.GUI;

#define TEST_MODULE_ID GUI

export import Test.Framework;
export import Test.HAL.TextureUtils;

import Core;
import HAL;
import RenderSystem;
import GUI;
import FrameGraph;
import TextEngine;
import windows;

#include "Test.GUI.Helpers.h"

// -----------------------------------------------------------------------
// Clipping/culling helpers shared by the NinePatch clip tests.
//
// Source: 32x32 with 8px corners (RED corners, GREEN h-edges,
//         BLUE v-edges, WHITE center). Padding 8px on all sides.
// Patch:  160x80 placed at (48,24) inside a 256x128 RT.
//   Corner X boundaries in screen space: 48, 56, 200, 208
//   Corner Y boundaries in screen space: 24, 32,  96, 104
// -----------------------------------------------------------------------
namespace
{
	// Records what the touch layer sends it, and whether any mouse handler ran (it must not).
	struct touch_probe : GUI::Base
	{
		std::string actions;       // "DOWN UP", "DOWN CANCEL", ...
		int  moves = 0;
		int  long_presses = 0;
		int  mouse_calls = 0;
		bool accept = true;        // what on_touch_action returns for DOWN

		bool on_touch_action(MouseAction action, GUI::Touch& t) override
		{
			actions += (actions.empty() ? "" : " ");
			actions += action == MouseAction::Down ? "DOWN" : action == MouseAction::Up ? "UP" : "CANCEL";
			return accept;
		}

		void on_touch_move(std::vector<GUI::Touch*>& e) override
		{
			++moves;
			e[0]->catched = false;
		}

		bool on_long_pressed(const GUI::Touch&) override
		{
			++long_presses;
			return true;
		}

		bool on_mouse_action(MouseAction, MouseButton, vec2) override { ++mouse_calls; return true; }
		bool on_mouse_move(vec2) override { ++mouse_calls; return true; }
	};

	// Takes focus on a press, like the viewport, and tracks which keys it believes are held.
	struct key_probe : GUI::Base
	{
		std::set<KeyCode> held;

		key_probe() { clickable = true; }

		bool on_mouse_action(MouseAction action, MouseButton, vec2) override
		{
			if (action == MouseAction::Down)
				focus();
			return true;
		}

		void on_key_action(KeyAction action, KeyCode key, KeyMods) override
		{
			if (action == KeyAction::Down)
				held.insert(key);
			else
				held.erase(key);
		}
	};

	std::shared_ptr<HAL::TextureResource> make_ninepatch_src(HAL::Device& device)
	{
		constexpr uint TEX_W = 32, TEX_H = 32, CORNER = 8;
		auto src = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, {TEX_W, TEX_H}, 1, 1),
			HAL::HeapType::DEFAULT);

		std::vector<uint8_t> px(TEX_W * TEX_H * 4);
		for (uint y = 0; y < TEX_H; ++y)
			for (uint x = 0; x < TEX_W; ++x)
			{
				bool cx = (x < CORNER || x >= TEX_W - CORNER);
				bool cy = (y < CORNER || y >= TEX_H - CORNER);
				uint8_t r, g, b;
				if      ( cx &&  cy) { r=255; g=0;   b=0;   }
				else if (!cx &&  cy) { r=0;   g=255; b=0;   }
				else if ( cx && !cy) { r=0;   g=0;   b=255; }
				else                 { r=255; g=255; b=255; }
				size_t i = ((size_t)y * TEX_W + x) * 4;
				px[i]=r; px[i+1]=g; px[i+2]=b; px[i+3]=255;
			}

		auto upload = device.get_upload_list();
		upload->get_copy().update_texture(src.get(), ivec3(0,0,0), ivec3(TEX_W,TEX_H,1), 0,
			reinterpret_cast<const char*>(px.data()), TEX_W * 4);
		upload->execute_and_wait();
		return src;
	}

	std::shared_ptr<HAL::TextureResource> run_clip_test(
		HAL::Device& device, sizer_long clip, LiteralWStr label)
	{
		constexpr uint RT_W = 256, RT_H = 128;
		auto src = make_ninepatch_src(device);

		auto rt = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(UI_RT_FORMAT, {RT_W, RT_H}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
		list->begin(label);

		HAL::Texture2DView src_view(src, *list);
		HAL::Texture2DView rt_view(rt, *list);

		set_ui_target(list, rt_view, vec4(0.05f, 0.05f, 0.1f, 1.0f));

		sizer_long full_vp{ 0, 0, (long)RT_W, (long)RT_H };
		list->get_graphics().set_scissors(full_vp);

		GUIInfo c;
		c.renderer     = nullptr;
		c.command_list = list;
		c.window_size  = vec2((float)RT_W, (float)RT_H);
		c.offset       = vec2(0.0f, 0.0f);
		c.ui_clipping  = clip;
		c.scissors     = full_vp;
		c.scale        = 1.0f;
		c.delta_time   = 0.0f;

		GUI::Texture item;
		item         = src_view;
		item.padding = sizer(8.0f, 8.0f, 8.0f, 8.0f);

		GUI::NinePatch nine_patch;
		nine_patch.draw(c, item, rect{ vec2(48.0f, 24.0f), vec2(160.0f, 80.0f) });
		nine_patch.flush(c);

		list->execute_and_wait();
		return rt;
	}
}

export namespace Test
{
	// Verifies that process_ui() propagates render_bounds to a fill-docked child.
	// Pure layout check — no GPU work required.
	TEST(Core.HAL, GUILayout_Fill)
	{
			THREAD_SCOPE(GUI);
		GUI::UserInterface ui;
		ui.size = vec2(256.0f, 256.0f);

		auto cr = std::make_shared<GUI::Elements::ColoredRect>();
		cr->color = float4(1.0f, 0.0f, 0.0f, 1.0f);
		cr->docking = GUI::Dock::Fill;
		ui.add_child(cr);
		ui.process_ui(0.0f);

		rect b = cr->get_render_bounds();
		ASSERT_TRUE(b.x == 0.0f);
		ASSERT_TRUE(b.y == 0.0f);
		ASSERT_TRUE(b.w == 256.0f);
		ASSERT_TRUE(b.h == 256.0f);
	}

	// Touch is its own input path: a finger pressed and lifted inside an element gives it DOWN then UP,
	// and no mouse handler runs. Pure CPU, like the layout tests.
	TEST(Core.HAL, GUITouch_TapInside)
	{
		THREAD_SCOPE(GUI);
		// Owned by a shared_ptr, as in the app: the touch path walks up to parents via shared_from_this.
		auto ui_owner = std::make_shared<GUI::UserInterface>();
		GUI::UserInterface& ui = *ui_owner;
		ui.size = vec2(256.0f, 256.0f);

		auto probe = std::make_shared<touch_probe>();
		probe->docking = GUI::Dock::Fill;
		ui.add_child(probe);
		ui.process_ui(0.0f);

		ASSERT_TRUE(ui.on_touch_event(make_touch(GUI::TouchEvent::down, 7, 100.0f, 100.0f)));
		ASSERT_TRUE(ui.on_touch_event(make_touch(GUI::TouchEvent::up, 7, 100.0f, 100.0f)));

		ASSERT_TRUE(probe->actions == "DOWN UP");
		ASSERT_TRUE(probe->mouse_calls == 0);
	}

	// A finger that slides off the element before lifting cancels the press instead of activating it,
	// and the element still sees the move.
	TEST(Core.HAL, GUITouch_SlideOffCancels)
	{
		THREAD_SCOPE(GUI);
		auto ui_owner = std::make_shared<GUI::UserInterface>();
		GUI::UserInterface& ui = *ui_owner;
		ui.size = vec2(256.0f, 256.0f);

		auto probe = std::make_shared<touch_probe>();
		probe->docking = GUI::Dock::Fill;
		ui.add_child(probe);
		ui.process_ui(0.0f);

		ui.on_touch_event(make_touch(GUI::TouchEvent::down, 3, 100.0f, 100.0f));
		ui.on_touch_event(make_touch(GUI::TouchEvent::move, 3, 300.0f, 300.0f));
		ui.on_touch_event(make_touch(GUI::TouchEvent::up, 3, 300.0f, 300.0f));

		ASSERT_TRUE(probe->actions == "DOWN CANCEL");
		ASSERT_TRUE(probe->moves == 1);
		ASSERT_TRUE(probe->mouse_calls == 0);
	}

	// A finger held for the long-press delay offers a long press once, from process_ui.
	TEST(Core.HAL, GUITouch_LongPress)
	{
		THREAD_SCOPE(GUI);
		auto ui_owner = std::make_shared<GUI::UserInterface>();
		GUI::UserInterface& ui = *ui_owner;
		ui.size = vec2(256.0f, 256.0f);

		auto probe = std::make_shared<touch_probe>();
		probe->docking = GUI::Dock::Fill;
		ui.add_child(probe);
		ui.process_ui(0.0f);

		ui.on_touch_event(make_touch(GUI::TouchEvent::down, 1, 50.0f, 50.0f));
		ui.process_ui(0.0f);
		ASSERT_TRUE(probe->long_presses == 0);   // not held long enough yet

		std::this_thread::sleep_for(std::chrono::milliseconds(600));
		ui.process_ui(0.0f);
		ui.process_ui(0.0f);
		ASSERT_TRUE(probe->long_presses == 1);   // once, not on every update

		ui.on_touch_event(make_touch(GUI::TouchEvent::up, 1, 50.0f, 50.0f));
	}

	// Front-most element is offered the touch first; one that takes it ends the search, one that
	// declines passes it on to the element behind.
	TEST(Core.HAL, GUITouch_FrontMostFirst)
	{
		THREAD_SCOPE(GUI);
		auto ui_owner = std::make_shared<GUI::UserInterface>();
		GUI::UserInterface& ui = *ui_owner;
		ui.size = vec2(256.0f, 256.0f);

		auto back = std::make_shared<touch_probe>();
		auto front = std::make_shared<touch_probe>();
		back->docking = front->docking = GUI::Dock::Fill;
		ui.add_child(back);
		ui.add_child(front);
		ui.process_ui(0.0f);

		ui.on_touch_event(make_touch(GUI::TouchEvent::down, 1, 10.0f, 10.0f));
		ASSERT_TRUE(front->actions == "DOWN");
		ASSERT_TRUE(back->actions.empty());
		ui.on_touch_event(make_touch(GUI::TouchEvent::up, 1, 10.0f, 10.0f));

		front->actions.clear();
		front->accept = false;   // declines: the element behind gets its chance
		ui.on_touch_event(make_touch(GUI::TouchEvent::down, 2, 10.0f, 10.0f));
		ASSERT_TRUE(front->actions == "DOWN");
		ASSERT_TRUE(back->actions == "DOWN");
	}

	// An element that stops getting keys (another one is pressed, or the window loses the keyboard)
	// is told that the keys it holds are up.
	TEST(Core.HAL, GUIKeys_ReleasedOnFocusLoss)
	{
		THREAD_SCOPE(GUI);
		auto ui_owner = std::make_shared<GUI::UserInterface>();
		GUI::UserInterface& ui = *ui_owner;
		ui.size = vec2(256.0f, 256.0f);
		ui.set_capture = [](bool) {};

		auto top  = std::make_shared<key_probe>();
		auto rest = std::make_shared<key_probe>();
		top->docking = GUI::Dock::Top;
		top->size    = vec2(256.0f, 64.0f);
		rest->docking = GUI::Dock::Fill;
		ui.add_child(top);
		ui.add_child(rest);
		ui.process_ui(0.0f);

		auto press = [&](vec2 pos)
		{
			ui.mouse_move_event(pos);
			ui.process_ui(0.0f);
			ui.mouse_action_event(MouseAction::Down, MouseButton::Left, pos);
			ui.mouse_action_event(MouseAction::Up, MouseButton::Left, pos);
			ui.process_ui(0.0f);
		};
		auto key = [&](KeyAction action)
		{
			ui.key_action_event(action, KeyCode('W'), KeyMods());
			ui.process_ui(0.0f);
		};

		press(vec2(128.0f, 160.0f));
		key(KeyAction::Down);
		ASSERT_TRUE(rest->held.size() == 1);

		press(vec2(128.0f, 32.0f));
		ASSERT_TRUE(top->is_focused());
		ASSERT_TRUE(rest->held.empty());

		key(KeyAction::Down);
		ASSERT_TRUE(top->held.size() == 1);
		ui.keyboard_lost_event();
		ui.process_ui(0.0f);
		ASSERT_TRUE(top->held.empty());
		ASSERT_TRUE(top->is_focused());   // still focused when the window comes back
	}

	// Verifies that Dock::Top elements consume space from the top and Dock::Fill
	// elements get the remaining area — non-overlapping horizontal bands.
	TEST(Core.HAL, GUILayout_DockedBands)
	{
			THREAD_SCOPE(GUI);
		GUI::UserInterface ui;
		ui.size = vec2(256.0f, 256.0f);

		auto top_rect = std::make_shared<GUI::Elements::ColoredRect>();
		top_rect->color      = float4(1.0f, 0.0f, 0.0f, 1.0f);
		top_rect->docking    = GUI::Dock::Top;
		top_rect->size       = vec2(256.0f, 80.0f);
		top_rect->width_size = GUI::SizeType::MatchParent;
		top_rect->height_size = GUI::SizeType::Fixed;

		auto fill_rect = std::make_shared<GUI::Elements::ColoredRect>();
		fill_rect->color   = float4(0.0f, 1.0f, 0.0f, 1.0f);
		fill_rect->docking = GUI::Dock::Fill;

		ui.add_child(top_rect);
		ui.add_child(fill_rect);
		ui.process_ui(0.0f);

		rect tb = top_rect->get_render_bounds();
		rect fb = fill_rect->get_render_bounds();

		ASSERT_TRUE(tb.y == 0.0f);
		ASSERT_TRUE(tb.h == 80.0f);
		ASSERT_TRUE(fb.y == 80.0f);
		ASSERT_TRUE(fb.h == 176.0f);
	}

	// Tests GUI::Renderer::draw_color: renders a centered rect in pixel space and
	// verifies the result via golden image comparison.  Pixel (64,64)→(192,192) in
	// a 256×256 window maps to clip ±0.5 — the inner half of the screen.
	TEST(Core.HAL, GUIRenderer_DrawColor)
	{
			THREAD_SCOPE(GUI);
		auto& device = RenderSystem::get().get_device();
		constexpr uint WIDTH = 256, HEIGHT = 256;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(UI_RT_FORMAT, {WIDTH, HEIGHT}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"GUIRenderer_DrawColor");

		HAL::Texture2DView view(tex, *list);
		set_ui_target(list, view, vec4(0.1f, 0.1f, 0.2f, 1.0f));

		sizer_long full_vp;
		full_vp.left   = 0;
		full_vp.top    = 0;
		full_vp.right  = (long)WIDTH;
		full_vp.bottom = (long)HEIGHT;

		GUI::Renderer renderer;
		GUIInfo c;
		c.renderer     = &renderer;
		c.command_list = list;
		c.window_size  = vec2((float)WIDTH, (float)HEIGHT);
		c.offset       = vec2(0.0f, 0.0f);
		c.ui_clipping  = full_vp;
		c.scissors     = full_vp;
		c.scale        = 1.0f;
		c.delta_time   = 0.0f;

		renderer.draw_color(c, float4(0.8f, 0.3f, 0.1f, 1.0f),
			rect{ vec2(64.0f, 64.0f), vec2(128.0f, 128.0f) });
		renderer.flush(c);

		list->execute_and_wait();
		ASSERT_TEXTURE(tex.get(), "gui_renderer_draw_color");
	}

	// Tests ColoredRect::draw through the full element dispatch path:
	// UserInterface layout → ColoredRect::draw → Renderer::draw_color → the NinePatch batch.
	TEST(Core.HAL, GUIElement_ColoredRect)
	{
			THREAD_SCOPE(GUI);
		auto& device = RenderSystem::get().get_device();
		constexpr uint WIDTH = 256, HEIGHT = 256;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(UI_RT_FORMAT, {WIDTH, HEIGHT}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		GUI::UserInterface ui;
		ui.size = vec2((float)WIDTH, (float)HEIGHT);

		auto cr = std::make_shared<GUI::Elements::ColoredRect>();
		cr->color   = float4(0.2f, 0.7f, 0.4f, 1.0f);
		cr->docking = GUI::Dock::Fill;
		ui.add_child(cr);
		ui.process_ui(0.0f);

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"GUIElement_ColoredRect");

		HAL::Texture2DView view(tex, *list);
		set_ui_target(list, view, vec4(0.1f, 0.1f, 0.2f, 1.0f));

		sizer_long full_vp;
		full_vp.left   = 0;
		full_vp.top    = 0;
		full_vp.right  = (long)WIDTH;
		full_vp.bottom = (long)HEIGHT;

		GUI::Renderer renderer;
		GUIInfo c;
		c.renderer     = &renderer;
		c.command_list = list;
		c.window_size  = vec2((float)WIDTH, (float)HEIGHT);
		c.offset       = vec2(0.0f, 0.0f);
		c.ui_clipping  = full_vp;
		c.scissors     = full_vp;
		c.scale        = 1.0f;
		c.delta_time   = 0.0f;

		cr->draw(c);
		renderer.flush(c);

		list->execute_and_wait();
		ASSERT_TEXTURE(tex.get(), "gui_element_colored_rect");
	}

	// Tests that three docked bands render as distinct horizontal stripes with
	// correct pixel boundaries, verifying both layout and rendering together.
	TEST(Core.HAL, GUIElement_ThreeBands)
	{
			THREAD_SCOPE(GUI);
		auto& device = RenderSystem::get().get_device();
		constexpr uint WIDTH = 256, HEIGHT = 240;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(UI_RT_FORMAT, {WIDTH, HEIGHT}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		GUI::UserInterface ui;
		ui.size = vec2((float)WIDTH, (float)HEIGHT);

		struct Band { float4 color; float height; };
		constexpr Band bands[] = {
			{ float4(0.85f, 0.15f, 0.15f, 1.0f), 80.0f },
			{ float4(0.15f, 0.80f, 0.15f, 1.0f), 80.0f },
			{ float4(0.15f, 0.15f, 0.85f, 1.0f), 80.0f },
		};

		std::vector<std::shared_ptr<GUI::Elements::ColoredRect>> rects;
		for (auto& b : bands)
		{
			auto r = std::make_shared<GUI::Elements::ColoredRect>();
			r->color       = b.color;
			r->docking     = GUI::Dock::Top;
			r->size        = vec2((float)WIDTH, b.height);
			r->width_size  = GUI::SizeType::MatchParent;
			r->height_size = GUI::SizeType::Fixed;
			ui.add_child(r);
			rects.push_back(r);
		}
		ui.process_ui(0.0f);

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"GUIElement_ThreeBands");

		HAL::Texture2DView view(tex, *list);
		set_ui_target(list, view, vec4(0.05f, 0.05f, 0.1f, 1.0f));

		sizer_long full_vp;
		full_vp.left   = 0;
		full_vp.top    = 0;
		full_vp.right  = (long)WIDTH;
		full_vp.bottom = (long)HEIGHT;

		GUI::Renderer renderer;
		GUIInfo c;
		c.renderer     = &renderer;
		c.command_list = list;
		c.window_size  = vec2((float)WIDTH, (float)HEIGHT);
		c.offset       = vec2(0.0f, 0.0f);
		c.ui_clipping  = full_vp;
		c.scissors     = full_vp;
		c.scale        = 1.0f;
		c.delta_time   = 0.0f;

		for (auto& r : rects)
			r->draw(c);
		renderer.flush(c);

		list->execute_and_wait();
		ASSERT_TEXTURE(tex.get(), "gui_element_three_bands");
	}

	// Single label "Hello Label" docked FILL in a 256x64 render target.
	// Exercises the full label path: recalculate → pre_draw (glyph raster) →
	// draw via UIContext.draw_infos loop.
	TEST(Core.HAL, GUIElement_Label)
	{
		THREAD_SCOPE(GUI);

		constexpr uint W = 256, H = 64;
		auto& device = RenderSystem::get().get_device();

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(UI_RT_FORMAT, {W, H}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		GUI::UserInterface ui;
		ui.size = vec2((float)W, (float)H);

		auto lbl = std::make_shared<GUI::Elements::Label>();
		lbl->text    = "Hello Label";
		lbl->docking = GUI::Dock::Fill;
		ui.add_child(lbl);

		ui.process_ui(0.0f);

		FrameGraph::Graph graph;
		ui.create_graph(graph);
		device.get_queue(HAL::CommandListType::DIRECT)->signal_and_wait();

		// pre_draw (glyph raster) now happens in the UI_PreDraw FrameGraph pass's
		// render(), which this test never invokes — run it directly instead.
		auto& ui_ctx_predraw = graph.get_context<GUI::UIContext>();
		if (!ui_ctx_predraw.pre_draw_infos.empty())
		{
			auto& pre_draw_queue = device.get_queue(HAL::CommandListType::DIRECT);
			auto pre_draw_list = pre_draw_queue->get_free_list();
			pre_draw_list->begin(L"pre_draw");
			GUI::UserInterface::run_pre_draw(ui_ctx_predraw.pre_draw_infos, pre_draw_list);
			pre_draw_list->end();
			pre_draw_list->execute_and_wait();
		}

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto  list  = queue->get_free_list();
		list->begin(L"GUIElement_Label");

		HAL::Texture2DView view(tex, *list);
		set_ui_target(list, view, vec4(0.05f, 0.05f, 0.1f, 1.0f));

		sizer_long full_vp{ 0, 0, (long)W, (long)H };
		list->get_graphics().set_scissors(full_vp);

		GUI::Renderer renderer;
		GUIInfo c;
		c.renderer     = &renderer;
		c.command_list = list;
		c.window_size  = vec2((float)W, (float)H);
		c.offset       = vec2(0.0f, 0.0f);
		c.ui_clipping  = full_vp;
		c.scissors     = full_vp;
		c.scale        = 1.0f;
		c.delta_time   = 0.0f;

		auto& ui_ctx = graph.get_context<GUI::UIContext>();
		for (auto& e : ui_ctx.draw_infos)
		{
			if (c.scissors != e.scissors)
			{
				renderer.flush(c);
				list->get_graphics().set_scissors(e.scissors);
			}
			c.scale       = e.scale;
			c.ui_clipping = e.clip;
			c.offset      = e.offset;
			c.scissors    = e.scissors;
			c.window_size = ui_ctx.scaled_size;
			c.layer         = e.layer;
			c.layer_slot    = e.layer_slot;
			c.layer_opacity = e.layer_opacity;

			GUI::DrawBoundsScope bounds_scope(e.elem, e.bounds);

			if (e.before)
				e.elem->draw_before(c);
			else
				e.elem->draw_end(c);
		}
		renderer.flush(c);

		list->execute_and_wait();

		ASSERT_TEXTURE_EX(tex.get(), "gui_element_label", .tolerance = 24);   // glyph anti-aliasing differs a little per GPU
	}

	// Renders a realistic multi-widget UI into a reference-size texture.
	// Exercises: ColoredRect background, label, button row, CheckBoxText
	// panel, status_bar.  Uses create_graph to pre-render label glyphs via
	// the production path, then iterates UIContext.draw_infos exactly as
	// PassDefault<UI_Render>::render does.
	TEST(Core.HAL, GUIFullScreen)
	{
		THREAD_SCOPE(GUI);

		constexpr uint W = kReferenceWidth, H = kReferenceHeight;
		auto& device = RenderSystem::get().get_device();

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(UI_RT_FORMAT, {W, H}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		GUI::UserInterface ui;
		ui.size = vec2((float)W, (float)H);

		// Full-screen background (Dock::None + MATCH_PARENT — layer 0)
		{
			auto bg = std::make_shared<GUI::Elements::ColoredRect>();
			bg->color       = float4(0.11f, 0.13f, 0.19f, 1.0f);
			bg->width_size  = GUI::SizeType::MatchParent;
			bg->height_size = GUI::SizeType::MatchParent;
			ui.add_child(bg);
		}

		// Title bar (dock TOP, 36px)
		{
			auto panel = std::make_shared<GUI::Base>();
			panel->docking     = GUI::Dock::Top;
			panel->height_size = GUI::SizeType::Fixed;
			panel->size        = vec2(0.0f, 36.0f);

			auto lbl = std::make_shared<GUI::Elements::Label>();
			lbl->text    = "Spectrum UI Test";
			lbl->docking = GUI::Dock::Fill;
			panel->add_child(lbl);
			ui.add_child(panel);
		}

		// Button row (dock TOP, 40px)
		{
			auto row = std::make_shared<GUI::Base>();
			row->docking     = GUI::Dock::Top;
			row->height_size = GUI::SizeType::Fixed;
			row->size        = vec2(0.0f, 40.0f);

			for (const char* name : {"File", "Edit", "View"})
			{
				auto btn = std::make_shared<GUI::Elements::Button>();
				btn->get_label()->text = name;
				btn->docking           = GUI::Dock::Left;
				btn->width_size        = GUI::SizeType::Fixed;
				btn->size              = vec2(80.0f, 0.0f);
				row->add_child(btn);
			}
			ui.add_child(row);
		}

		// Status bar (dock BOTTOM)
		{
			auto bar = std::make_shared<GUI::Elements::StatusBar>();
			auto lbl = std::make_shared<GUI::Elements::Label>();
			lbl->text = "Ready";
			bar->add_child(lbl);
			ui.add_child(bar);
		}

		// Left options panel (dock LEFT, 180px)
		{
			auto panel = std::make_shared<GUI::Base>();
			panel->docking    = GUI::Dock::Left;
			panel->width_size = GUI::SizeType::Fixed;
			panel->size       = vec2(180.0f, 0.0f);

			auto hdr = std::make_shared<GUI::Elements::Label>();
			hdr->text        = "Options";
			hdr->docking     = GUI::Dock::Top;
			hdr->height_size = GUI::SizeType::Fixed;
			hdr->size        = vec2(0.0f, 28.0f);
			panel->add_child(hdr);

			for (const char* opt : {"Shadows", "Reflections", "Voxel GI"})
			{
				auto cbt = std::make_shared<GUI::Elements::CheckBoxText>();
				cbt->get_label()->text = opt;
				cbt->docking           = GUI::Dock::Top;
				cbt->height_size       = GUI::SizeType::Fixed;
				cbt->size              = vec2(0.0f, 28.0f);
				panel->add_child(cbt);
			}
			ui.add_child(panel);
		}

		// Fill area (dock FILL) — blue-tinted content area
		{
			auto fill = std::make_shared<GUI::Elements::ColoredRect>();
			fill->color   = float4(0.12f, 0.20f, 0.36f, 1.0f);
			fill->docking = GUI::Dock::Fill;
			ui.add_child(fill);
		}

		// Layout pass
		ui.process_ui(0.0f);

		// Populate UIContext.draw_infos. Pre-draw (label glyph cache updates
		// etc.) now happens in the UI_PreDraw FrameGraph pass's render(), which
		// this test never invokes (it drives the GPU render manually instead of
		// via Graph::setup()/render()) — so run it directly here, matching what
		// PassDefault<Passes::UI::UI_PreDraw>::render() does.
		FrameGraph::Graph graph;
		ui.create_graph(graph);
		device.get_queue(HAL::CommandListType::DIRECT)->signal_and_wait();

		auto& ui_ctx_predraw = graph.get_context<GUI::UIContext>();
		if (!ui_ctx_predraw.pre_draw_infos.empty())
		{
			auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
			auto pre_draw_list = queue->get_free_list();
			pre_draw_list->begin(L"pre_draw");
			GUI::UserInterface::run_pre_draw(ui_ctx_predraw.pre_draw_infos, pre_draw_list);
			pre_draw_list->end();
			pre_draw_list->execute_and_wait();
		}

		// GPU render pass
		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"GUIFullScreen");

		HAL::Texture2DView view(tex, *list);
		set_ui_target(list, view, vec4(0.05f, 0.05f, 0.1f, 1.0f));

		sizer_long full_vp;
		full_vp.left   = 0;
		full_vp.top    = 0;
		full_vp.right  = (long)W;
		full_vp.bottom = (long)H;
		list->get_graphics().set_scissors(full_vp);

		GUI::Renderer renderer;
		GUIInfo c;
		c.renderer     = &renderer;
		c.command_list = list;
		c.window_size  = vec2((float)W, (float)H);
		c.offset       = vec2(0.0f, 0.0f);
		c.ui_clipping  = full_vp;
		c.scissors     = full_vp;
		c.scale        = 1.0f;
		c.delta_time   = 0.0f;

		auto& ui_ctx = graph.get_context<GUI::UIContext>();
		for (auto& e : ui_ctx.draw_infos)
		{
			if (c.scissors != e.scissors)
			{
				renderer.flush(c);
				list->get_graphics().set_scissors(e.scissors);
			}
			c.scale       = e.scale;
			c.ui_clipping = e.clip;
			c.offset      = e.offset;
			c.scissors    = e.scissors;
			c.window_size = ui_ctx.scaled_size;
			c.layer         = e.layer;
			c.layer_slot    = e.layer_slot;
			c.layer_opacity = e.layer_opacity;

			GUI::DrawBoundsScope bounds_scope(e.elem, e.bounds);

			if (e.before)
				e.elem->draw_before(c);
			else
				e.elem->draw_end(c);
		}
		renderer.flush(c);

		list->execute_and_wait();
		ASSERT_TEXTURE_EX(tex.get(), "gui_full_screen", .tolerance = 24);   // glyph edges and 1px tab border rows differ a little per GPU
	}

	// Renders a 32x32 nine-patch source texture into a 256x128 target at three
	// different rect sizes to verify that corners stay fixed (8px) while the
	// edges and center stretch correctly.
	// Source color layout: RED 8x8 corners, GREEN top/bottom edges,
	// BLUE left/right edges, WHITE center (R8G8B8A8_UNORM).
	TEST(Core.HAL, GUINinePatch_Stretch)
	{
		THREAD_SCOPE(GUI);
		auto& device = RenderSystem::get().get_device();
		constexpr uint RT_W = 256, RT_H = 128;
		constexpr uint TEX_W = 32, TEX_H = 32;
		constexpr uint CORNER = 8;

		// Build 32x32 source texture: RED corners, GREEN top/bottom edges,
		// BLUE left/right edges, WHITE center.
		auto src_tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::R8G8B8A8_UNORM, {TEX_W, TEX_H}, 1, 1),
			HAL::HeapType::DEFAULT);

		constexpr uint ROW_STRIDE = TEX_W * 4;
		std::vector<uint8_t> pixels(TEX_W * TEX_H * 4);
		for (uint y = 0; y < TEX_H; ++y)
		{
			for (uint x = 0; x < TEX_W; ++x)
			{
				bool cx = (x < CORNER || x >= TEX_W - CORNER);
				bool cy = (y < CORNER || y >= TEX_H - CORNER);
				uint8_t r, g, b;
				if (cx && cy)       { r=255; g=0;   b=0;   } // RED corners
				else if (!cx && cy) { r=0;   g=255; b=0;   } // GREEN top/bottom edges
				else if (cx && !cy) { r=0;   g=0;   b=255; } // BLUE left/right edges
				else                { r=255; g=255; b=255; } // WHITE center
				size_t idx = ((size_t)y * TEX_W + x) * 4;
				pixels[idx+0]=r; pixels[idx+1]=g; pixels[idx+2]=b; pixels[idx+3]=255;
			}
		}
		{
			auto upload = device.get_upload_list();
			upload->get_copy().update_texture(src_tex.get(), ivec3(0,0,0), ivec3(TEX_W,TEX_H,1), 0,
				reinterpret_cast<const char*>(pixels.data()), ROW_STRIDE);
			upload->execute_and_wait();
		}

		auto rt = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(UI_RT_FORMAT, {RT_W, RT_H}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"GUINinePatch_Stretch");

		HAL::Texture2DView src_view(src_tex, *list);
		HAL::Texture2DView rt_view(rt, *list);

		set_ui_target(list, rt_view, vec4(0.05f, 0.05f, 0.1f, 1.0f));

		sizer_long full_vp;
		full_vp.left   = 0;
		full_vp.top    = 0;
		full_vp.right  = (long)RT_W;
		full_vp.bottom = (long)RT_H;
		list->get_graphics().set_scissors(full_vp);

		GUIInfo c;
		c.renderer     = nullptr;
		c.command_list = list;
		c.window_size  = vec2((float)RT_W, (float)RT_H);
		c.offset       = vec2(0.0f, 0.0f);
		c.ui_clipping  = full_vp;
		c.scissors     = full_vp;
		c.scale        = 1.0f;
		c.delta_time   = 0.0f;

		GUI::Texture item;
		item          = src_view;
		item.padding  = sizer(8.0f, 8.0f, 8.0f, 8.0f);

		GUI::NinePatch nine_patch;
		// Small (40x40): corners should occupy most of the patch
		nine_patch.draw(c, item, rect{ vec2(4.0f, 4.0f), vec2(40.0f, 40.0f) });
		// Medium (120x60): balanced stretch
		nine_patch.draw(c, item, rect{ vec2(52.0f, 4.0f), vec2(120.0f, 60.0f) });
		// Wide (240x48): heavy horizontal stretch
		nine_patch.draw(c, item, rect{ vec2(4.0f, 72.0f), vec2(240.0f, 48.0f) });
		nine_patch.flush(c);

		list->execute_and_wait();
		ASSERT_TEXTURE(rt.get(), "gui_nine_patch_stretch");
	}

	// Each test clips the 160x80 patch at (48,24) from a different side,
	// landing inside the 8px corner region to exercise the corner clipping path.

	// Clip cuts 8px into the left corner (corner ends at x=56, clip starts at x=52).
	TEST(Core.HAL, GUINinePatch_ClipLeft)
	{
		THREAD_SCOPE(GUI);
		sizer_long clip{ 52, 0, 256, 128 };
		auto rt = run_clip_test(RenderSystem::get().get_device(), clip, L"GUINinePatch_ClipLeft"_cs);
		ASSERT_TEXTURE(rt.get(), "gui_nine_patch_clip_left");
	}

	// Clip cuts 8px into the right corner (corner starts at x=200, clip ends at x=204).
	TEST(Core.HAL, GUINinePatch_ClipRight)
	{
		THREAD_SCOPE(GUI);
		sizer_long clip{ 0, 0, 204, 128 };
		auto rt = run_clip_test(RenderSystem::get().get_device(), clip, L"GUINinePatch_ClipRight"_cs);
		ASSERT_TEXTURE(rt.get(), "gui_nine_patch_clip_right");
	}

	// Clip cuts 8px into the top corner (corner ends at y=32, clip starts at y=28).
	TEST(Core.HAL, GUINinePatch_ClipTop)
	{
		THREAD_SCOPE(GUI);
		sizer_long clip{ 0, 28, 256, 128 };
		auto rt = run_clip_test(RenderSystem::get().get_device(), clip, L"GUINinePatch_ClipTop"_cs);
		ASSERT_TEXTURE(rt.get(), "gui_nine_patch_clip_top");
	}

	// Clip cuts 8px into the bottom corner (corner starts at y=96, clip ends at y=100).
	TEST(Core.HAL, GUINinePatch_ClipBottom)
	{
		THREAD_SCOPE(GUI);
		sizer_long clip{ 0, 0, 256, 100 };
		auto rt = run_clip_test(RenderSystem::get().get_device(), clip, L"GUINinePatch_ClipBottom"_cs);
		ASSERT_TEXTURE(rt.get(), "gui_nine_patch_clip_bottom");
	}

	// All four sides clipped simultaneously — only the white center is visible.
	TEST(Core.HAL, GUINinePatch_ClipCenter)
	{
		THREAD_SCOPE(GUI);
		sizer_long clip{ 60, 36, 196, 92 };
		auto rt = run_clip_test(RenderSystem::get().get_device(), clip, L"GUINinePatch_ClipCenter"_cs);
		ASSERT_TEXTURE(rt.get(), "gui_nine_patch_clip_center");
	}

	// Text::Engine directly on a command list — no label element, no FrameGraph.
	// Exercises the text path in isolation: layout → glyph raster → atlas
	// upload → glyph quad draw, raw output into a plain UNORM target.
	TEST(Core.HAL, TextEngineDirect_Draw)
	{
		THREAD_SCOPE(GUI);

		constexpr uint W = 256, H = 64;
		auto& device = RenderSystem::get().get_device();

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(HAL::Format::B8G8R8A8_UNORM, {W, H}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto  list  = queue->get_free_list();
		list->begin(L"TextEngineDirect_Draw");

		Text::Layout text;
		Text::Engine::get().build("Hello Direct", { 20.0f, Text::Weight::Light }, text);
		Text::Engine::get().upload(list);

		HAL::Texture2DView view(tex, *list);
		HAL::CompiledRT compiled;
		compiled.table_rtv = view.render_target;
		list->get_graphics().set_rtv(compiled,
			HAL::RTOptions::Default | HAL::RTOptions::ClearColor, 0.0f, 0,
			vec4(0.05f, 0.05f, 0.1f, 1.0f));

		Text::Engine::get().draw(list, text, vec2(8.0f, 10.0f), float4(1.0f, 1.0f, 1.0f, 1.0f),
			sizer{ 0, 0, float(W), float(H) }, vec2(float(W), float(H)), true);

		list->execute_and_wait();
		ASSERT_TEXTURE_EX(tex.get(), "text_engine_direct_draw", .tolerance = 24);
	}

	// Backdrop blur: a hard red|blue seam is drawn first, then a blurred panel
	// over part of it. Inside the panel the seam must be smeared (blue leaks
	// into the red side); outside it the seam must stay sharp. Checked on read-
	// back pixel values, not a golden: the point is that the snapshot, the blur
	// chain and the composite really ran in order on one command list.
	TEST(Core.HAL, GUIRenderer_BackdropBlur)
	{
		THREAD_SCOPE(GUI);
		auto& device = RenderSystem::get().get_device();
		constexpr uint WIDTH = 256, HEIGHT = 128;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(UI_RT_FORMAT, {WIDTH, HEIGHT}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"GUIRenderer_BackdropBlur");

		HAL::Texture2DView view(tex, *list);
		set_ui_target(list, view, vec4(0.0f, 0.0f, 0.0f, 1.0f));

		sizer_long full_vp;
		full_vp.left   = 0;
		full_vp.top    = 0;
		full_vp.right  = (long)WIDTH;
		full_vp.bottom = (long)HEIGHT;

		GUI::Renderer renderer;
		GUIInfo c;
		c.renderer     = &renderer;
		c.command_list = list;
		c.target       = view;
		c.ui_scale     = 1.0f;
		c.window_size  = vec2((float)WIDTH, (float)HEIGHT);
		c.offset       = vec2(0.0f, 0.0f);
		c.ui_clipping  = full_vp;
		c.scissors     = full_vp;
		c.scale        = 1.0f;
		c.delta_time   = 0.0f;

		renderer.draw_color(c, float4(1.0f, 0.0f, 0.0f, 1.0f), rect{ vec2(0.0f, 0.0f),   vec2(128.0f, 128.0f) });
		renderer.draw_color(c, float4(0.0f, 0.0f, 1.0f, 1.0f), rect{ vec2(128.0f, 0.0f), vec2(128.0f, 128.0f) });

		GUI::BackdropBlurParams params;
		params.radius = 16.0f;
		params.tint = float4(0.0f, 0.0f, 0.0f, 0.0f);
		params.saturation = 1.0f;
		renderer.draw_backdrop_blur(c, 0, rect{ vec2(64.0f, 32.0f), vec2(128.0f, 64.0f) }, params);
		renderer.flush(c);

		list->execute_and_wait();

		auto data = readback_texture(tex.get());
		ASSERT_TRUE(data && !data->array.empty() && !data->array[0]->mips.empty());
		const auto& mip = *data->array[0]->mips[0];

		auto half_to_float = [](uint16_t h)
		{
			const uint32_t e = (h >> 10) & 0x1f, m = h & 0x3ff;
			float v = e == 0 ? std::ldexp(float(m), -24)
							 : std::ldexp(float(m | 0x400), int(e) - 25);
			return (h & 0x8000) ? -v : v;
		};

		auto channel = [&](uint x, uint y, uint ch)
		{
			const uint16_t* row = reinterpret_cast<const uint16_t*>(mip.data.data() + size_t(y) * mip.width_stride);
			return half_to_float(row[x * 4 + ch]);
		};

		const uint y = 64;

		// Outside the panel: the seam is untouched.
		ASSERT_TRUE(channel(40, y, 0) > 0.9f);
		ASSERT_TRUE(channel(40, y, 2) < 0.05f);
		ASSERT_TRUE(channel(220, y, 2) > 0.9f);
		ASSERT_TRUE(channel(220, y, 0) < 0.05f);

		// Inside the panel, 8 px left of the seam: blue has leaked across, red has dimmed.
		ASSERT_TRUE(channel(120, y, 2) > 0.08f);
		ASSERT_TRUE(channel(120, y, 0) < 0.92f);

		// Same distance on the other side, mirrored.
		ASSERT_TRUE(channel(136, y, 0) > 0.08f);
		ASSERT_TRUE(channel(136, y, 2) < 0.92f);

		// Far from the seam inside the panel the blur must not wash the colours out.
		ASSERT_TRUE(channel(70, y, 0) > 0.8f);
		ASSERT_TRUE(channel(186, y, 2) > 0.8f);
	}

	// Small radii take the direct path (the composite filters the snapshot itself,
	// no blur chain): at the default 3-4 px the seam is smeared over a few pixels
	// only, and nothing further away is touched.
	TEST(Core.HAL, GUIRenderer_BackdropBlurDirect)
	{
		THREAD_SCOPE(GUI);
		auto& device = RenderSystem::get().get_device();
		constexpr uint WIDTH = 256, HEIGHT = 128;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(UI_RT_FORMAT, {WIDTH, HEIGHT}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
		list->begin(L"GUIRenderer_BackdropBlurDirect");

		HAL::Texture2DView view(tex, *list);
		set_ui_target(list, view, vec4(0.0f, 0.0f, 0.0f, 1.0f));

		sizer_long full_vp;
		full_vp.left   = 0;
		full_vp.top    = 0;
		full_vp.right  = (long)WIDTH;
		full_vp.bottom = (long)HEIGHT;

		GUI::Renderer renderer;
		GUIInfo c;
		c.renderer     = &renderer;
		c.command_list = list;
		c.target       = view;
		c.ui_scale     = 1.0f;
		c.window_size  = vec2((float)WIDTH, (float)HEIGHT);
		c.offset       = vec2(0.0f, 0.0f);
		c.ui_clipping  = full_vp;
		c.scissors     = full_vp;
		c.scale        = 1.0f;
		c.delta_time   = 0.0f;

		renderer.draw_color(c, float4(1.0f, 0.0f, 0.0f, 1.0f), rect{ vec2(0.0f, 0.0f),   vec2(128.0f, 128.0f) });
		renderer.draw_color(c, float4(0.0f, 0.0f, 1.0f, 1.0f), rect{ vec2(128.0f, 0.0f), vec2(128.0f, 128.0f) });

		GUI::BackdropBlurParams params;
		params.radius = 4.0f;
		params.tint = float4(0.0f, 0.0f, 0.0f, 0.0f);
		params.saturation = 1.0f;
		renderer.draw_backdrop_blur(c, 0, rect{ vec2(64.0f, 32.0f), vec2(128.0f, 64.0f) }, params);
		renderer.flush(c);

		list->execute_and_wait();

		const auto img = fx_image{ readback_texture(tex.get()) };
		const uint y = 64;

		ASSERT_TRUE(img.at(127, y, 2) > 0.05f);     // blue has leaked 1 px across the seam
		ASSERT_TRUE(img.at(127, y, 2) < 0.5f);      // but it is a smear, not a swap
		ASSERT_TRUE(img.at(128, y, 0) > 0.05f);     // and the same the other way
		ASSERT_TRUE(img.at(112, y, 2) < 0.02f);     // 16 px from the seam: untouched
		ASSERT_TRUE(img.at(112, y, 0) > 0.95f);
		ASSERT_TRUE(img.at(144, y, 2) > 0.95f);
		ASSERT_TRUE(img.at(40, y, 0) > 0.95f);      // outside the panel: untouched
	}

	// The real menu element through the production draw path (create_graph →
	// draw_infos → draw, the loop UI_Render runs): a popup menu straddling a
	// hard red|blue seam must show it blurred. Its item rects are translucent
	// dark plates, so without the backdrop pass the blue channel just left of
	// the seam is exactly 0.
	TEST(Core.HAL, GUIMenuList_BackdropBlur)
	{
		THREAD_SCOPE(GUI);
		auto& device = RenderSystem::get().get_device();
		constexpr uint W = 512, H = 256;
		constexpr float seam = 256.0f;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(UI_RT_FORMAT, {W, H}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		GUI::UserInterface ui;
		ui.size = vec2((float)W, (float)H);
		ui.backdrop_radius = 18.0f;   // the assertions below look 8 px either side of the seam
		ui.shadows_enabled = false;   // the popup's shadow would darken the "outside stays hard" pixel

		{
			auto left = std::make_shared<GUI::Elements::ColoredRect>();
			left->color       = float4(1.0f, 0.0f, 0.0f, 1.0f);
			left->docking     = GUI::Dock::Left;
			left->width_size  = GUI::SizeType::Fixed;
			left->size        = vec2(seam, 0.0f);
			ui.add_child(left);

			auto right = std::make_shared<GUI::Elements::ColoredRect>();
			right->color   = float4(0.0f, 0.0f, 1.0f, 1.0f);
			right->docking = GUI::Dock::Fill;
			ui.add_child(right);
		}

		auto menu = std::make_shared<GUI::Elements::MenuList>();
		menu->add_item("Open");
		menu->add_item("Save");
		menu->add_item("Close");
		ui.add_child(menu);
		ui.process_ui(0.0f);

		// Centre the popup on the seam; its size is only known after a layout pass.
		const rect first = menu->get_render_bounds();
		menu->pos = vec2(seam - first.w / 2.0f, 60.0f);
		ui.process_ui(0.0f);
		const rect mb = menu->get_render_bounds();
		ASSERT_TRUE(mb.x < seam - 16.0f && mb.x + mb.w > seam + 16.0f);

		FrameGraph::Graph graph;
		ui.create_graph(graph);
		device.get_queue(HAL::CommandListType::DIRECT)->signal_and_wait();

		auto& predraw = graph.get_context<GUI::UIContext>();
		if (!predraw.pre_draw_infos.empty())
		{
			auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
			auto pre_draw_list = queue->get_free_list();
			pre_draw_list->begin(L"pre_draw");
			GUI::UserInterface::run_pre_draw(predraw.pre_draw_infos, pre_draw_list);
			pre_draw_list->end();
			pre_draw_list->execute_and_wait();
		}

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"GUIMenuList_BackdropBlur");

		HAL::Texture2DView view(tex, *list);
		set_ui_target(list, view, vec4(0.0f, 0.0f, 0.0f, 1.0f));

		sizer_long full_vp;
		full_vp.left   = 0;
		full_vp.top    = 0;
		full_vp.right  = (long)W;
		full_vp.bottom = (long)H;
		list->get_graphics().set_scissors(full_vp);

		GUI::Renderer renderer;
		GUIInfo c;
		c.renderer     = &renderer;
		c.command_list = list;
		c.target       = view;
		c.ui_scale     = 1.0f;
		c.window_size  = vec2((float)W, (float)H);
		c.offset       = vec2(0.0f, 0.0f);
		c.ui_clipping  = full_vp;
		c.scissors     = full_vp;
		c.scale        = 1.0f;
		c.delta_time   = 0.0f;

		auto& ui_ctx = graph.get_context<GUI::UIContext>();
		for (auto& e : ui_ctx.draw_infos)
		{
			if (c.scissors != e.scissors)
			{
				renderer.flush(c);
				list->get_graphics().set_scissors(e.scissors);
			}
			c.scale       = e.scale;
			c.ui_clipping = e.clip;
			c.offset      = e.offset;
			c.scissors    = e.scissors;
			c.window_size = ui_ctx.scaled_size;
			c.layer         = e.layer;
			c.layer_slot    = e.layer_slot;
			c.layer_opacity = e.layer_opacity;

			GUI::DrawBoundsScope bounds_scope(e.elem, e.bounds);

			if (e.before)
				e.elem->draw_before(c);
			else
				e.elem->draw_end(c);
		}
		renderer.flush(c);

		list->execute_and_wait();

		auto data = readback_texture(tex.get());
		ASSERT_TRUE(data && !data->array.empty() && !data->array[0]->mips.empty());
		const auto& mip = *data->array[0]->mips[0];

		auto half_to_float = [](uint16_t h)
		{
			const uint32_t e = (h >> 10) & 0x1f, m = h & 0x3ff;
			float v = e == 0 ? std::ldexp(float(m), -24)
							 : std::ldexp(float(m | 0x400), int(e) - 25);
			return (h & 0x8000) ? -v : v;
		};

		auto channel = [&](uint x, uint y, uint ch)
		{
			const uint16_t* row = reinterpret_cast<const uint16_t*>(mip.data.data() + size_t(y) * mip.width_stride);
			return half_to_float(row[x * 4 + ch]);
		};

		// A row inside the first item's top padding: dark plate over the backdrop, no glyphs.
		const uint y = (uint)(mb.y + 2.0f);

		// Outside the menu the seam is hard.
		const uint outside = (uint)(mb.x - 6.0f);
		ASSERT_TRUE(channel(outside, y, 0) > 0.9f);
		ASSERT_TRUE(channel(outside, y, 2) < 0.02f);

		// Inside, either side of the seam: the other colour has leaked across the
		// 0.41-transmittance plate (the plate is alpha 150/255 dark over the blur).
		ASSERT_TRUE(channel((uint)seam - 8, y, 2) > 0.03f);
		ASSERT_TRUE(channel((uint)seam + 8, y, 0) > 0.03f);

		// And it is a smooth transition, not a step: monotonic red falloff across the seam.
		float prev = channel((uint)seam - 16, y, 0);
		for (uint x = (uint)seam - 15; x <= (uint)seam + 16; x += 4)
		{
			const float cur = channel(x, y, 0);
			ASSERT_TRUE(cur <= prev + 0.01f);
			prev = cur;
		}
	}

	// A floating window goes through the same generic path (a BackdropBlur effect
	// + draw_before). Its skin body is 80% black, so only ~20% of the blurred
	// backdrop shows through: without the blur the blue channel just left of the
	// seam is exactly 0.
	TEST(Core.HAL, GUIWindow_BackdropBlur)
	{
		THREAD_SCOPE(GUI);
		auto& device = RenderSystem::get().get_device();
		constexpr uint W = 512, H = 256;
		constexpr float seam = 256.0f;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::tex2d(UI_RT_FORMAT, {W, H}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		GUI::UserInterface ui;
		ui.size = vec2((float)W, (float)H);
		ui.backdrop_radius = 12.0f;   // wide enough to show well above the skin's 20% transmittance
		ui.window_animations = false; // the window is measured fully opaque, not mid-fade

		{
			auto left = std::make_shared<GUI::Elements::ColoredRect>();
			left->color       = float4(1.0f, 0.0f, 0.0f, 1.0f);
			left->docking     = GUI::Dock::Left;
			left->width_size  = GUI::SizeType::Fixed;
			left->size        = vec2(seam, 0.0f);
			ui.add_child(left);

			auto right = std::make_shared<GUI::Elements::ColoredRect>();
			right->color   = float4(0.0f, 0.0f, 1.0f, 1.0f);
			right->docking = GUI::Dock::Fill;
			ui.add_child(right);
		}

		auto win = std::make_shared<GUI::Elements::Window>();
		win->width_size  = GUI::SizeType::Fixed;
		win->height_size = GUI::SizeType::Fixed;
		win->size        = vec2(240.0f, 140.0f);
		win->pos         = vec2(seam - 120.0f, 50.0f);
		ui.add_child(win);
		ui.process_ui(0.0f);

		const rect wb = win->get_render_bounds();
		ASSERT_TRUE(wb.x < seam - 40.0f && wb.x + wb.w > seam + 40.0f);

		FrameGraph::Graph graph;
		ui.create_graph(graph);
		device.get_queue(HAL::CommandListType::DIRECT)->signal_and_wait();

		auto& predraw = graph.get_context<GUI::UIContext>();
		if (!predraw.pre_draw_infos.empty())
		{
			auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
			auto pre_draw_list = queue->get_free_list();
			pre_draw_list->begin(L"pre_draw");
			GUI::UserInterface::run_pre_draw(predraw.pre_draw_infos, pre_draw_list);
			pre_draw_list->end();
			pre_draw_list->execute_and_wait();
		}

		auto& queue = device.get_queue(HAL::CommandListType::DIRECT);
		auto list = queue->get_free_list();
		list->begin(L"GUIWindow_BackdropBlur");

		HAL::Texture2DView view(tex, *list);
		set_ui_target(list, view, vec4(0.0f, 0.0f, 0.0f, 1.0f));

		sizer_long full_vp;
		full_vp.left   = 0;
		full_vp.top    = 0;
		full_vp.right  = (long)W;
		full_vp.bottom = (long)H;
		list->get_graphics().set_scissors(full_vp);

		GUI::Renderer renderer;
		GUIInfo c;
		c.renderer     = &renderer;
		c.command_list = list;
		c.target       = view;
		c.ui_scale     = 1.0f;
		c.window_size  = vec2((float)W, (float)H);
		c.offset       = vec2(0.0f, 0.0f);
		c.ui_clipping  = full_vp;
		c.scissors     = full_vp;
		c.scale        = 1.0f;
		c.delta_time   = 0.0f;

		auto& ui_ctx = graph.get_context<GUI::UIContext>();
		for (auto& e : ui_ctx.draw_infos)
		{
			if (c.scissors != e.scissors)
			{
				renderer.flush(c);
				list->get_graphics().set_scissors(e.scissors);
			}
			c.scale       = e.scale;
			c.ui_clipping = e.clip;
			c.offset      = e.offset;
			c.scissors    = e.scissors;
			c.window_size = ui_ctx.scaled_size;
			c.layer         = e.layer;
			c.layer_slot    = e.layer_slot;
			c.layer_opacity = e.layer_opacity;

			GUI::DrawBoundsScope bounds_scope(e.elem, e.bounds);

			if (e.before)
				e.elem->draw_before(c);
			else
				e.elem->draw_end(c);
		}
		renderer.flush(c);

		list->execute_and_wait();

		auto data = readback_texture(tex.get());
		ASSERT_TRUE(data && !data->array.empty() && !data->array[0]->mips.empty());
		const auto& mip = *data->array[0]->mips[0];

		auto half_to_float = [](uint16_t h)
		{
			const uint32_t e = (h >> 10) & 0x1f, m = h & 0x3ff;
			float v = e == 0 ? std::ldexp(float(m), -24)
							 : std::ldexp(float(m | 0x400), int(e) - 25);
			return (h & 0x8000) ? -v : v;
		};

		auto channel = [&](uint x, uint y, uint ch)
		{
			const uint16_t* row = reinterpret_cast<const uint16_t*>(mip.data.data() + size_t(y) * mip.width_stride);
			return half_to_float(row[x * 4 + ch]);
		};

		// A row in the window body, below the title bar.
		const uint y = (uint)(wb.y + 90.0f);

		// Far outside the window the seam is untouched.
		ASSERT_TRUE(channel(20, y, 0) > 0.9f);
		ASSERT_TRUE(channel(20, y, 2) < 0.02f);

		// Inside the body the other colour has leaked across (through the skin's ~20% transmittance).
		ASSERT_TRUE(channel((uint)seam - 6, y, 2) > 0.015f);
		ASSERT_TRUE(channel((uint)seam + 6, y, 0) > 0.015f);

		// A step would be exactly 0 either side of it; blur makes the transition monotonic.
		float prev = channel((uint)seam - 24, y, 0);
		for (uint x = (uint)seam - 20; x <= (uint)seam + 24; x += 4)
		{
			const float cur = channel(x, y, 0);
			ASSERT_TRUE(cur <= prev + 0.005f);
			prev = cur;
		}
	}
}
