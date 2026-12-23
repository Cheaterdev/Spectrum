export module Test.GUI.Effects;

#define TEST_MODULE_ID GUIEffects

export import Test.Framework;
export import Test.HAL.TextureUtils;

import Core;
import HAL;
import RenderSystem;
import GUI;
import FrameGraph;
import TextEngine;

#include "Test.GUI.Helpers.h"

export namespace Test
{
	// Reveal highlight: a soft spot at the cursor, nothing far from it or
	// outside the shape. (Base grey is ~0.033 linear.)
	TEST(Core.HAL, GUIFx_Reveal)
	{
		THREAD_SCOPE(GUI);

		GUI::FxParams p;
		p.cursor = float2(96.0f, 64.0f);
		p.reveal_strength = 0.6f;
		p.reveal_size = 14.0f;
		const auto img = render_fx(p);

		ASSERT_TRUE(img.at(96, 64) > 0.4f);
		ASSERT_TRUE(img.at(96, 64) > img.at(112, 64));
		ASSERT_TRUE(img.at(112, 64) > img.at(130, 64));
		ASSERT_TRUE(img.at(170, 64) < 0.06f);    // far from the cursor: just the base grey
		ASSERT_TRUE(img.at(20, 64) < 0.01f);     // outside the shape: untouched black
		ASSERT_TRUE(img.at(96, 20) < 0.01f);
	}

	// Edge light: the rim lights up near the cursor and stays dark far from it;
	// the inside of the shape is not lit.
	TEST(Core.HAL, GUIFx_EdgeLight)
	{
		THREAD_SCOPE(GUI);

		GUI::FxParams p;
		p.cursor = float2(64.0f, 64.0f);   // on the left edge
		p.border_strength = 1.0f;
		p.border_size = 40.0f;
		p.border_width = 2.0f;
		const auto img = render_fx(p);

		ASSERT_TRUE(img.at(64, 64) > 0.5f);      // rim at the cursor
		ASSERT_TRUE(img.at(128, 64) < 0.06f);    // centre: not lit
		ASSERT_TRUE(img.at(191, 64) < 0.08f);    // rim on the far side: out of the cursor's reach
		ASSERT_TRUE(img.at(64, 64) > img.at(64, 90));   // falls off along the rim
	}

	// A floating window's procedural shadow: it falls outside the window (a soft
	// darkening that fades with distance) and leaves the far background alone.
	TEST(Core.HAL, GUIWindow_Shadow)
	{
		THREAD_SCOPE(GUI);
		auto& device = RenderSystem::get().device();
		constexpr uint W = 512, H = 256;

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::Tex2D(UI_RT_FORMAT, {W, H}, 1, 1,
				HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		GUI::user_interface ui;
		ui.size = vec2((float)W, (float)H);
		ui.window_animations = false;

		auto background = std::make_shared<GUI::Elements::colored_rect>();
		background->color   = float4(0.5f, 0.5f, 0.5f, 1.0f);
		background->docking = GUI::dock::FILL;
		ui.add_child(background);

		auto win = std::make_shared<GUI::Elements::window>();
		win->width_size  = GUI::size_type::FIXED;
		win->height_size = GUI::size_type::FIXED;
		win->size        = vec2(200.0f, 110.0f);
		win->pos         = vec2(160.0f, 70.0f);
		ui.add_child(win);
		ui.process_ui(0.0f);

		const rect wb = win->get_render_bounds();

		FrameGraph::Graph graph;
		ui.create_graph(graph);
		device.get_queue(HAL::CommandListType::DIRECT)->signal_and_wait();

		auto& predraw = graph.get_context<GUI::UIContext>();
		if (!predraw.pre_draw_infos.empty())
		{
			auto pre_draw_list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
			pre_draw_list->begin(L"pre_draw");
			GUI::user_interface::run_pre_draw(predraw.pre_draw_infos, pre_draw_list);
			pre_draw_list->end();
			pre_draw_list->execute_and_wait();
		}

		auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
		list->begin(L"GUIWindow_Shadow");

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

			GUI::draw_bounds_scope bounds_scope(e.elem, e.bounds);

			if (e.before)
				e.elem->draw_before(c);
			else
				e.elem->draw_end(c);
		}
		renderer.flush(c);

		list->execute_and_wait();

		const auto img = fx_image{ readback_texture(tex.get()) };
		const uint mid_y = (uint)(wb.y + wb.h * 0.5f);

		const float far_value = img.at(20, 20);
		ASSERT_TRUE(far_value > 0.15f);                                    // grey background, ~0.21 linear

		const float near_value = img.at((uint)(wb.x - 8.0f), mid_y);      // 8 px outside the left edge
		ASSERT_TRUE(near_value < far_value * 0.96f);                       // shadowed
		ASSERT_TRUE(near_value > far_value * 0.6f);                        // but soft, not black

		const float nearer = img.at((uint)(wb.x - 2.0f), mid_y);
		ASSERT_TRUE(nearer < near_value);                                  // darker closer to the window

		const float below = img.at((uint)(wb.x + wb.w * 0.5f), (uint)(wb.y + wb.h + 6.0f));
		ASSERT_TRUE(below < far_value * 0.96f);                            // and below it (offset pushes it down)
	}

	// The hover state behind the effects: with the cursor over an element (or its
	// child) fx_hover eases to 1 within a few frames and fx_shine starts; moving
	// away eases it back to 0. No GPU needed.
	TEST(Core.HAL, GUIFx_HoverState)
	{
		THREAD_SCOPE(GUI);

		// Shared-owned: hit testing calls get_ptr() on the root, which a stack
		// user_interface (as the other tests use) cannot answer.
		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(400.0f, 200.0f);

		auto card = std::make_shared<GUI::Elements::colored_rect>();
		card->docking     = GUI::dock::NONE;
		card->width_size  = GUI::size_type::FIXED;
		card->height_size = GUI::size_type::FIXED;
		card->size        = vec2(200.0f, 100.0f);
		card->pos         = vec2(20.0f, 20.0f);
		auto& light = card->add_effect<GUI::LightOverlay>();
		light.reveal = true;
		light.border = true;
		light.shine  = true;

		auto child = std::make_shared<GUI::base>();   // what the cursor really hits
		child->docking = GUI::dock::FILL;
		card->add_child(child);
		ui.add_child(card);

		auto frame = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);
		};

		frame(0.03f);
		ASSERT_TRUE(light.hover == 0.0f);
		ASSERT_TRUE(light.shine_t < 0.0f);

		const rect b = card->get_render_bounds();
		ui.mouse_move_event_internal(vec2(b.x + b.w * 0.5f, b.y + b.h * 0.5f));

		frame(0.03f);
		ASSERT_TRUE(light.hover > 0.2f);      // started easing in
		ASSERT_TRUE(light.shine_t >= 0.0f);     // the sweep began

		for (int i = 0; i < 12; i++)
			frame(0.03f);
		ASSERT_TRUE(light.hover > 0.95f);     // settled

		ui.mouse_move_event_internal(vec2(390.0f, 190.0f));   // off the card
		for (int i = 0; i < 14; i++)
			frame(0.03f);
		ASSERT_TRUE(light.hover < 0.05f);
	}

	// Shine: a band at the sweep phase, moving across the shape; off at phase < 0.
	TEST(Core.HAL, GUIFx_Shine)
	{
		THREAD_SCOPE(GUI);

		GUI::FxParams p;
		p.shine_strength = 0.8f;
		p.shine_width = 0.18f;

		p.shine_phase = 0.5f;   // band centred
		const auto mid = render_fx(p);
		ASSERT_TRUE(mid.at(128, 64) > 0.5f);
		ASSERT_TRUE(mid.at(70, 64) < 0.06f);
		ASSERT_TRUE(mid.at(186, 64) < 0.06f);

		p.shine_phase = 0.1f;   // band near the start
		const auto early = render_fx(p);
		ASSERT_TRUE(early.at(70, 64) > 0.2f);
		ASSERT_TRUE(early.at(128, 64) < 0.06f);

		p.shine_phase = -1.0f;  // idle
		const auto off = render_fx(p);
		ASSERT_TRUE(off.at(128, 64) < 0.06f);
		ASSERT_TRUE(off.at(70, 64) < 0.06f);
	}

	// Press ripple: a ring expanding from the press point; the centre is only
	// lightly filled and the far side has not been reached yet.
	TEST(Core.HAL, GUIFx_Ripple)
	{
		THREAD_SCOPE(GUI);

		GUI::FxParams p;
		p.ripple_origin = float2(128.0f, 64.0f);
		p.ripple_strength = 0.8f;

		p.ripple_phase = 0.4f;   // front about 29 px out
		const auto img = render_fx(p);
		ASSERT_TRUE(img.at(156, 64) > 0.35f);               // on the front
		ASSERT_TRUE(img.at(156, 64) > img.at(128, 64));     // brighter than the centre
		ASSERT_TRUE(img.at(185, 64) < 0.12f);               // beyond it

		p.ripple_phase = -1.0f;
		const auto off = render_fx(p);
		ASSERT_TRUE(off.at(156, 64) < 0.06f);
	}

	// A tinted light (for light surfaces): the reveal spot takes the light's colour.
	TEST(Core.HAL, GUIFx_LightColor)
	{
		THREAD_SCOPE(GUI);

		GUI::FxParams p;
		p.cursor = float2(128.0f, 64.0f);
		p.reveal_strength = 0.6f;
		p.reveal_size = 20.0f;
		p.light_color = float3(0.0f, 0.0f, 1.0f);
		const auto img = render_fx(p);

		ASSERT_TRUE(img.at(128, 64, 2) > 0.35f);     // blue at the cursor
		ASSERT_TRUE(img.at(128, 64, 0) < 0.1f);      // and only blue: no white in it
		ASSERT_TRUE(img.at(128, 64, 1) < 0.1f);
	}

	// Focus ring: accent blue just inside the edge, nothing in the middle.
	TEST(Core.HAL, GUIFx_FocusRing)
	{
		THREAD_SCOPE(GUI);

		GUI::FxParams p;
		p.focus_strength = 1.0f;
		p.focus_width = 2.0f;
		const auto img = render_fx(p);

		ASSERT_TRUE(img.at(64, 64, 2) > 0.3f);                         // blue at the edge
		ASSERT_TRUE(img.at(64, 64, 2) > 3.0f * img.at(64, 64, 0));     // and it is blue, not white
		ASSERT_TRUE(img.at(128, 64, 2) < 0.06f);                       // centre untouched
	}

	// Inner shadow: darker at the edges than in the middle, and deeper along the top.
	TEST(Core.HAL, GUIFx_InnerShadow)
	{
		THREAD_SCOPE(GUI);

		GUI::FxParams p;
		p.inner_strength = 0.6f;
		p.inner_size = 10.0f;
		p.inner_offset = 2.0f;
		const auto img = render_fx(p);

		ASSERT_TRUE(img.at(128, 64) > 0.028f);                  // middle keeps the base grey (~0.033)
		ASSERT_TRUE(img.at(64, 64) < 0.02f);                    // left edge darkened
		ASSERT_TRUE(img.at(128, 34) < img.at(128, 93));         // top darker than bottom
	}

	// The state behind the press ripple and the focus ring: a press starts the
	// ripple at the cursor and it runs out on its own; focus eases the ring in
	// and out. No GPU needed.
	TEST(Core.HAL, GUIFx_PressAndFocusState)
	{
		THREAD_SCOPE(GUI);

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(400.0f, 200.0f);

		auto card = std::make_shared<GUI::Elements::colored_rect>();
		card->docking     = GUI::dock::NONE;
		card->width_size  = GUI::size_type::FIXED;
		card->height_size = GUI::size_type::FIXED;
		card->size        = vec2(200.0f, 100.0f);
		card->pos         = vec2(20.0f, 20.0f);
		auto& light = card->add_effect<GUI::LightOverlay>();
		light.ripple = true;
		light.focus  = true;
		ui.add_child(card);

		auto frame = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);
		};

		frame(0.03f);
		ASSERT_TRUE(light.ripple_t < 0.0f);
		ASSERT_TRUE(light.focus_t == 0.0f);

		const rect b = card->get_render_bounds();
		const vec2 press_at(b.x + b.w * 0.25f, b.y + b.h * 0.5f);
		ui.mouse_move_event_internal(press_at);
		ui.mouse_action_event_internal(mouse_action::DOWN, mouse_button::LEFT, press_at);

		frame(0.03f);
		ASSERT_TRUE(light.ripple_t >= 0.0f);                                   // started
		ASSERT_TRUE(std::abs(light.ripple_origin.x - press_at.x) < 1.0f);    // at the cursor
		ASSERT_TRUE(std::abs(light.ripple_origin.y - press_at.y) < 1.0f);

		for (int i = 0; i < 25; i++)
			frame(0.03f);
		ASSERT_TRUE(light.ripple_t < 0.0f);                                    // ran out (0.55 s)

		card->focus();
		for (int i = 0; i < 14; i++)
			frame(0.03f);
		ASSERT_TRUE(light.focus_t > 0.95f);

		card->unfocus();
		for (int i = 0; i < 14; i++)
			frame(0.03f);
		ASSERT_TRUE(light.focus_t < 0.05f);
	}

	// Group opacity: a group at 0.5 over a red background is exactly
	// 0.5 * group + 0.5 * background, and where its children overlap only the
	// top child counts. Per-element alpha would let the lower child (green)
	// show through the upper one (blue) there.
	TEST(Core.HAL, GUILayer_GroupFade)
	{
		THREAD_SCOPE(GUI);
		constexpr uint W = 256, H = 128;

		GUI::user_interface ui;
		ui.size = vec2((float)W, (float)H);

		auto background = std::make_shared<GUI::Elements::colored_rect>();
		background->color   = float4(1.0f, 0.0f, 0.0f, 1.0f);
		background->docking = GUI::dock::FILL;
		ui.add_child(background);

		auto group = std::make_shared<GUI::base>();   // draws nothing itself
		group->docking     = GUI::dock::NONE;
		group->width_size  = GUI::size_type::FIXED;
		group->height_size = GUI::size_type::FIXED;
		group->size        = vec2(160.0f, 80.0f);
		group->pos         = vec2(48.0f, 24.0f);
		group->layer_opacity = 0.5f;
		ui.add_child(group);

		auto add_blob = [&](float4 color, vec2 pos)
		{
			auto blob = std::make_shared<GUI::Elements::colored_rect>();
			blob->color       = color;
			blob->docking     = GUI::dock::NONE;
			blob->width_size  = GUI::size_type::FIXED;
			blob->height_size = GUI::size_type::FIXED;
			blob->size        = vec2(80.0f, 50.0f);
			blob->pos         = pos;
			group->add_child(blob);
		};
		add_blob(float4(0.0f, 1.0f, 0.0f, 1.0f), vec2(10.0f, 10.0f));    // green, lower
		add_blob(float4(0.0f, 0.0f, 1.0f, 1.0f), vec2(50.0f, 20.0f));    // blue, on top of it

		const auto img = render_ui(ui, W, H);

		const rect gb = group->get_render_bounds();
		auto px = [&](float x, float y, uint ch) { return img.at((uint)(gb.x + x), (uint)(gb.y + y), ch); };

		// Outside the group: untouched red.
		ASSERT_TRUE(img.at(10, 10, 0) > 0.98f);
		ASSERT_TRUE(img.at(10, 10, 1) < 0.02f);

		// Green only (x 10..50 is clear of the blue one): half green, half the red behind it.
		ASSERT_TRUE(std::abs(px(20, 20, 1) - 0.5f) < 0.03f);
		ASSERT_TRUE(std::abs(px(20, 20, 0) - 0.5f) < 0.03f);

		// Overlap (blue over green): half blue, half red -- and no green at all.
		ASSERT_TRUE(std::abs(px(70, 40, 2) - 0.5f) < 0.03f);
		ASSERT_TRUE(std::abs(px(70, 40, 0) - 0.5f) < 0.03f);
		ASSERT_TRUE(px(70, 40, 1) < 0.03f);

		// Fully opaque or fully hidden are the two ends of the same blend.
		group->layer_opacity = 1.0f;
		const auto opaque = render_ui(ui, W, H);
		ASSERT_TRUE(opaque.at((uint)(gb.x + 20), (uint)(gb.y + 20), 1) > 0.98f);

		group->layer_opacity = 0.0f;
		const auto hidden = render_ui(ui, W, H);
		ASSERT_TRUE(hidden.at((uint)(gb.x + 20), (uint)(gb.y + 20), 0) > 0.98f);
		ASSERT_TRUE(hidden.at((uint)(gb.x + 20), (uint)(gb.y + 20), 1) < 0.02f);
	}

	// A layer copies the target when it opens and draws it back when it closes, so
	// both must land in one command list: the chunk ranges handed to the UI_Render
	// instances never start or end inside a layer.
	TEST(Core.HAL, GUILayer_ChunksKeepLayersWhole)
	{
		THREAD_SCOPE(GUI);

		GUI::user_interface ui;
		ui.size = vec2(400.0f, 400.0f);

		auto add_rects = [&](GUI::base::ptr parent, int count)
		{
			for (int i = 0; i < count; i++)
			{
				auto r = std::make_shared<GUI::Elements::colored_rect>();
				r->docking = GUI::dock::TOP;
				r->height_size = GUI::size_type::FIXED;
				r->size = vec2(0.0f, 1.0f);
				parent->add_child(r);
			}
		};

		auto before = std::make_shared<GUI::base>();
		before->docking = GUI::dock::TOP;
		before->height_size = GUI::size_type::FIXED;
		before->size = vec2(0.0f, 100.0f);
		add_rects(before, 40);
		ui.add_child(before);

		// ~300 draw entries inside one layer, far past the 64-per-instance minimum.
		auto group = std::make_shared<GUI::base>();
		group->docking = GUI::dock::TOP;
		group->height_size = GUI::size_type::FIXED;
		group->size = vec2(0.0f, 100.0f);
		group->layer_opacity = 0.5f;
		add_rects(group, 150);
		ui.add_child(group);

		auto after = std::make_shared<GUI::base>();
		after->docking = GUI::dock::TOP;
		after->height_size = GUI::size_type::FIXED;
		after->size = vec2(0.0f, 100.0f);
		add_rects(after, 150);
		ui.add_child(after);

		ui.process_ui(0.0f);
		FrameGraph::Graph graph;
		ui.create_graph(graph);

		const auto& ctx = graph.get_context<GUI::UIContext>();
		ASSERT_TRUE(ctx.draw_infos.size() > 400);
		ASSERT_TRUE(ctx.chunks.size() >= 2);   // it does get split somewhere

		// The ranges tile the list, and at every boundary no layer is open.
		uint32_t expected_start = 0;
		bool layer_seen = false;
		for (const auto& [start, end] : ctx.chunks)
		{
			ASSERT_TRUE(start == expected_start);
			ASSERT_TRUE(end > start);

			int depth = 0;
			for (uint32_t i = start; i < end; i++)
				if (ctx.draw_infos[i].layer)
				{
					layer_seen = true;
					depth += ctx.draw_infos[i].before ? 1 : -1;
					ASSERT_TRUE(depth >= 0);
				}

			ASSERT_TRUE(depth == 0);   // opened and closed inside this chunk
			expected_start = end;
		}

		ASSERT_TRUE(expected_start == ctx.draw_infos.size());
		ASSERT_TRUE(layer_seen);
	}

	// The fade state behind group opacity: fade_to eases layer_opacity to its
	// target, the element is a layer only while it is below 1, and it stops
	// being one when the fade ends. No GPU needed.
	TEST(Core.HAL, GUILayer_FadeState)
	{
		THREAD_SCOPE(GUI);

		GUI::user_interface ui;
		ui.size = vec2(200.0f, 100.0f);

		auto card = std::make_shared<GUI::Elements::colored_rect>();
		card->docking = GUI::dock::FILL;
		ui.add_child(card);

		auto layered = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);

			for (const auto& e : graph.get_context<GUI::UIContext>().draw_infos)
				if (e.elem == card.get() && e.before)
					return e.layer;
			return false;
		};

		ASSERT_TRUE(!layered(0.1f));                 // opacity 1: no layer

		card->layer_opacity = 0.0f;
		card->fade_to(1.0f, 0.3f);
		ASSERT_TRUE(layered(0.1f));                  // fading: a layer
		ASSERT_TRUE(card->layer_opacity > 0.0f && card->layer_opacity < 1.0f);

		float last = card->layer_opacity;
		layered(0.1f);
		ASSERT_TRUE(card->layer_opacity > last);     // still rising
		for (int i = 0; i < 4; i++)
			layered(0.1f);
		ASSERT_TRUE(card->layer_opacity == 1.0f);    // arrived
		ASSERT_TRUE(!layered(0.1f));                 // and no longer a layer

		ui.fade_enabled = false;
		card->layer_opacity = 0.3f;
		ASSERT_TRUE(!layered(0.1f));                 // the setting turns layers off
	}

	// The effect stack: add_effect appends once and returns the existing one the second
	// time, find_effect finds by type, and an element without effects has none.
	TEST(Core.HAL, GUIEffects_StackAddFind)
	{
		THREAD_SCOPE(GUI);

		auto plain = std::make_shared<GUI::Elements::colored_rect>();
		ASSERT_TRUE(plain->effects.empty());
		ASSERT_TRUE(plain->find_effect<GUI::Shadow>() == nullptr);

		auto& blur = plain->add_effect<GUI::BackdropBlur>();
		auto& shadow = plain->add_effect<GUI::Shadow>();
		ASSERT_TRUE(&plain->add_effect<GUI::BackdropBlur>() == &blur);   // not added twice
		ASSERT_TRUE(plain->effects.size() == 2);
		ASSERT_TRUE(plain->effects[0].get() == &blur);                   // stack order is add order
		ASSERT_TRUE(plain->effects[1].get() == &shadow);
		ASSERT_TRUE(plain->find_effect<GUI::Shadow>() == &shadow);
		ASSERT_TRUE(plain->find_effect<GUI::Glow>() == nullptr);

		// The presets: a window is glass with a shadow and an inner shadow; a button has light only.
		GUI::Elements::window win;
		ASSERT_TRUE(win.find_effect<GUI::BackdropBlur>() && win.find_effect<GUI::Shadow>() && win.find_effect<GUI::LightOverlay>());
		auto button = std::make_shared<GUI::Elements::button>();
		ASSERT_TRUE(button->find_effect<GUI::LightOverlay>() != nullptr);
		ASSERT_TRUE(button->find_effect<GUI::BackdropBlur>() == nullptr);
	}

	// Single selection in a list: one bar slides to the newly selected row (eased, so
	// it is in between mid-way) and ends exactly on it; it appears in place the first time.
	TEST(Core.HAL, GUIListBox_SelectionBarSlides)
	{
		THREAD_SCOPE(GUI);

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(300.0f, 300.0f);

		auto list = std::make_shared<GUI::Elements::list_box>();
		list->docking = GUI::dock::NONE;
		list->width_size = GUI::size_type::FIXED;
		list->height_size = GUI::size_type::FIXED;
		list->size = vec2(200.0f, 200.0f);
		std::vector<GUI::Elements::list_element::ptr> items;
		for (const char* name : { "One", "Two", "Three", "Four" })
			items.push_back(list->add_item(name));
		ui.add_child(list);

		auto frame = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);
		};

		frame(0.016f);
		frame(0.016f);
		const float first_y = list->highlight().y;
		ASSERT_TRUE(list->highlight().alpha > 0.0f);                       // the first item starts selected
		ASSERT_TRUE(std::abs(first_y - (items[0]->get_render_bounds().y - list->contents->get_render_bounds().y)) < 1.0f);

		list->on_select(items[3].get());
		const float target = items[3]->get_render_bounds().y - list->contents->get_render_bounds().y;
		ASSERT_TRUE(target > first_y + 10.0f);

		frame(0.016f);
		ASSERT_TRUE(list->highlight().y > first_y + 0.5f && list->highlight().y < target - 0.5f);   // on its way
		for (int i = 0; i < 40; i++)
			frame(0.016f);
		ASSERT_TRUE(std::abs(list->highlight().y - target) < 0.5f);       // arrived

		ui.window_animations = false;
		list->on_select(items[1].get());
		frame(0.016f);
		const float second = items[1]->get_render_bounds().y - list->contents->get_render_bounds().y;
		ASSERT_TRUE(std::abs(list->highlight().y - second) < 0.5f);       // off: snaps
	}

	// The row under the cursor gets a fainter bar that slides between rows and fades
	// when the cursor leaves the list.
	TEST(Core.HAL, GUIListBox_HoverBarFollowsCursor)
	{
		THREAD_SCOPE(GUI);

		auto ui_owner = std::make_shared<GUI::user_interface>();   // hit testing needs a shared-owned root
		auto& ui = *ui_owner;
		ui.size = vec2(300.0f, 300.0f);

		auto list = std::make_shared<GUI::Elements::list_box>();
		list->docking = GUI::dock::NONE;
		list->width_size = GUI::size_type::FIXED;
		list->height_size = GUI::size_type::FIXED;
		list->size = vec2(200.0f, 200.0f);
		std::vector<GUI::Elements::list_element::ptr> items;
		for (const char* name : { "One", "Two", "Three", "Four" })
			items.push_back(list->add_item(name));
		ui.add_child(list);

		auto frame = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);
		};
		auto rel = [&](int i) { return items[i]->get_render_bounds().y - list->contents->get_render_bounds().y; };
		auto center = [&](int i) { const rect b = items[i]->get_render_bounds(); return vec2(b.x + b.w * 0.5f, b.y + b.h * 0.5f); };

		frame(0.016f);
		frame(0.016f);
		ASSERT_TRUE(list->hover_highlight().alpha == 0.0f);                // nothing under the cursor

		ui.mouse_move_event_internal(center(1));
		for (int i = 0; i < 40; i++)
			frame(0.016f);
		ASSERT_TRUE(list->hover_highlight().alpha > 0.99f);
		ASSERT_TRUE(std::abs(list->hover_highlight().y - rel(1)) < 0.5f);

		ui.mouse_move_event_internal(center(3));
		frame(0.016f);
		ASSERT_TRUE(list->hover_highlight().y > rel(1) + 0.5f && list->hover_highlight().y < rel(3) - 0.5f);   // sliding
		for (int i = 0; i < 40; i++)
			frame(0.016f);
		ASSERT_TRUE(std::abs(list->hover_highlight().y - rel(3)) < 0.5f);

		ui.mouse_move_event_internal(vec2(290.0f, 290.0f));                // off the list
		for (int i = 0; i < 60; i++)
			frame(0.016f);
		ASSERT_TRUE(list->hover_highlight().alpha == 0.0f);
	}

	// The tree's expand arrow turns between right and down instead of swapping.
	TEST(Core.HAL, GUITree_ChevronTurns)
	{
		THREAD_SCOPE(GUI);

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(100.0f, 100.0f);

		auto icon = std::make_shared<GUI::Elements::toogle_icon>();
		ui.add_child(icon);
		ui.process_ui(0.016f);
		ASSERT_TRUE(icon->turn_amount() == 0.0f);                          // collapsed: pointing right

		icon->set_expanded(true);
		ui.process_ui(0.05f);
		ASSERT_TRUE(icon->turn_amount() > 0.0f && icon->turn_amount() < 1.0f);   // turning
		for (int i = 0; i < 10; i++)
			ui.process_ui(0.05f);
		ASSERT_TRUE(icon->turn_amount() == 1.0f);                          // pointing down

		icon->toogle(true);                                                // the old inverted call: true = collapsed
		for (int i = 0; i < 10; i++)
			ui.process_ui(0.05f);
		ASSERT_TRUE(icon->turn_amount() == 0.0f);

		ui.window_animations = false;
		icon->set_expanded(true);
		ASSERT_TRUE(icon->turn_amount() == 1.0f);                          // off: jumps
	}

	// Every label gets a soft shadow by default (UI Effects > Text shadow): white text on a mid
	// grey background leaves darker-than-background pixels only when the shadow is on; a label
	// can opt out, and one with its own shadow colour keeps that.
	TEST(Core.HAL, GUILabel_DefaultTextShadow)
	{
		THREAD_SCOPE(GUI);
		constexpr uint W = 200, H = 80;

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2((float)W, (float)H);

		auto background = std::make_shared<GUI::Elements::colored_rect>();
		background->color   = float4(0.5f, 0.5f, 0.5f, 1.0f);
		background->docking = GUI::dock::FILL;
		ui.add_child(background);

		auto label = std::make_shared<GUI::Elements::label>();
		label->font_size = 32;
		label->text = "Shadow";
		label->docking = GUI::dock::NONE;
		label->pos = vec2(20.0f, 20.0f);
		ui.add_child(label);

		// Pixels clearly darker than the background, over the label's box and a margin below/right of it.
		// Relative to the background as it reads back (the target may not hold the colour as written).
		auto dark_pixels = [&]
		{
			const auto img = render_ui(ui, W, H);
			const float background_value = img.at(2, 2, 0);
			int count = 0;
			for (uint y = 15; y < 70; y++)
				for (uint x = 15; x < 190; x++)
					if (img.at(x, y, 0) < background_value * 0.85f)
						count++;
			return count;
		};

		ui.text_shadow_enabled = false;
		ASSERT_TRUE(dark_pixels() == 0);                                     // white text only

		ui.text_shadow_enabled = true;
		ASSERT_TRUE(dark_pixels() > 20);                                     // the shadow shows

		label->default_shadow = false;                                       // opted out
		ASSERT_TRUE(dark_pixels() == 0);

		label->default_shadow = true;
		const int soft_count = dark_pixels();
		ui.text_shadow_softness = 0.0f;                                      // crisp: more pixels at full strength, fewer spread
		ASSERT_TRUE(dark_pixels() > 20);
		ui.text_shadow_softness = 3.0f;                                      // very soft: reaches further out
		ASSERT_TRUE(dark_pixels() != soft_count);
		ui.text_shadow_softness = 1.0f;

		ui.text_shadow_strength = 0.0f;                                      // the setting can fade it away
		ASSERT_TRUE(dark_pixels() == 0);
	}

	class gui_test_node : public ::tree<gui_test_node, my_unique_vector<std::shared_ptr<gui_test_node>>>
	{
		std::wstring name;
	public:
		using ptr = std::shared_ptr<gui_test_node>;
		gui_test_node(std::wstring n) : name(std::move(n)) {}
		std::wstring get_name() const override { return name; }
	};

	// Collapsing a tree branch slides its children shut instead of cutting them: the
	// tree's content height is in between mid-way, ends at the collapsed height, and
	// expanding goes back to the full height.
	TEST(Core.HAL, GUITree_BranchSlidesOpenAndShut)
	{
		THREAD_SCOPE(GUI);

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(300.0f, 400.0f);

		auto root = std::make_shared<gui_test_node>(L"root");
		auto branch = std::make_shared<gui_test_node>(L"branch");
		root->add_child(branch);
		for (const wchar_t* n : { L"a", L"b", L"c" })
			branch->add_child(std::make_shared<gui_test_node>(n));

		using tree_type = GUI::Elements::tree<gui_test_node>;
		using element_type = GUI::Elements::tree_element<gui_test_node, GUI::Elements::tree_creator<gui_test_node>>;
		auto tree = std::make_shared<tree_type>();
		tree->docking = GUI::dock::NONE;
		tree->width_size = GUI::size_type::FIXED;
		tree->height_size = GUI::size_type::FIXED;
		tree->size = vec2(250.0f, 350.0f);
		ui.add_child(tree);
		tree->init(root.get());

		auto frame = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);
		};
		auto content_height = [&] { return tree->contents->get_render_bounds().h; };

		for (int i = 0; i < 5; i++)
			frame(0.016f);
		const float full = content_height();
		ASSERT_TRUE(full > 50.0f);

		element_type* branch_element = nullptr;
		{
			FrameGraph::Graph graph;
			ui.create_graph(graph);
			for (const auto& e : graph.get_context<GUI::UIContext>().draw_infos)
				if (auto* t = dynamic_cast<element_type*>(e.elem))
					if (t->node == branch.get())
						branch_element = t;
		}
		ASSERT_TRUE(branch_element != nullptr);

		branch_element->toogle();                      // collapse
		frame(0.05f);
		frame(0.05f);
		ASSERT_TRUE(content_height() < full - 1.0f);   // closing
		ASSERT_TRUE(content_height() > full - 3.0f * 20.0f + 1.0f);   // but not shut yet
		for (int i = 0; i < 20; i++)
			frame(0.05f);
		const float collapsed = content_height();
		ASSERT_TRUE(collapsed < full - 20.0f);

		branch_element->toogle();                      // expand again
		// While the children are being measured nothing below may move: the content
		// must not grow past the collapsed height until the slide actually starts.
		for (int i = 0; i < 2; i++)
		{
			frame(0.001f);
			ASSERT_TRUE(content_height() <= collapsed + 0.5f);
		}
		frame(0.016f);
		frame(0.05f);
		ASSERT_TRUE(content_height() > collapsed - 0.5f && content_height() < full - 0.5f);   // opening
		for (int i = 0; i < 20; i++)
			frame(0.05f);
		ASSERT_TRUE(std::abs(content_height() - full) < 1.0f);        // fully open again
	}

	// A window fades in when added, and closing it fades it out and removes it only
	// when the fade ends (it stays in the tree, drawn, until then). Closing twice is
	// harmless, and cancel_close() brings it back. No GPU needed.
	TEST(Core.HAL, GUIWindow_FadesInAndClosesDelayed)
	{
		THREAD_SCOPE(GUI);

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(400.0f, 300.0f);

		auto frame = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);
		};

		auto win = std::make_shared<GUI::Elements::window>();
		win->width_size  = GUI::size_type::FIXED;
		win->height_size = GUI::size_type::FIXED;
		win->size        = vec2(200.0f, 120.0f);
		ui.add_child(win);

		ASSERT_TRUE(win->layer_opacity == 0.0f);          // starts invisible
		frame(0.03f);
		ASSERT_TRUE(win->layer_opacity > 0.0f && win->layer_opacity < 1.0f);
		for (int i = 0; i < 8; i++)
			frame(0.03f);
		ASSERT_TRUE(win->layer_opacity == 1.0f);          // arrived

		win->close();
		win->close();                                     // second call: nothing new
		ASSERT_TRUE(win->is_closing());
		frame(0.03f);
		ASSERT_TRUE(win->get_parent() != nullptr);        // still there mid-fade
		ASSERT_TRUE(win->layer_opacity < 1.0f);

		// Changed mind mid-fade.
		win->cancel_close();
		for (int i = 0; i < 8; i++)
			frame(0.03f);
		ASSERT_TRUE(win->get_parent() != nullptr);
		ASSERT_TRUE(win->layer_opacity == 1.0f);

		win->close();
		for (int i = 0; i < 12; i++)
			frame(0.03f);
		ASSERT_TRUE(win->get_parent() == nullptr);        // gone once the fade ended
		ASSERT_TRUE(!win->is_closing());

		// Without the setting the window just goes.
		ui.window_animations = false;
		auto win2 = std::make_shared<GUI::Elements::window>();
		ui.add_child(win2);
		ASSERT_TRUE(win2->layer_opacity == 1.0f);
		win2->close();
		ASSERT_TRUE(win2->get_parent() == nullptr);
	}

	// Dragging a window's title bar lifts it (bigger shadow); letting go eases back.
	TEST(Core.HAL, GUIWindow_DragLiftsAndReleases)
	{
		THREAD_SCOPE(GUI);

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(400.0f, 300.0f);
		ui.window_animations = false;

		auto frame = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);
		};

		auto win = std::make_shared<GUI::Elements::window>();
		win->width_size  = GUI::size_type::FIXED;
		win->height_size = GUI::size_type::FIXED;
		win->size        = vec2(200.0f, 120.0f);
		win->pos         = vec2(50.0f, 50.0f);
		ui.add_child(win);
		auto* found = win->find_effect<GUI::Shadow>();
		ASSERT_TRUE(found != nullptr);
		auto& shadow = *found;
		frame(0.03f);
		ASSERT_TRUE(shadow.lift == 0.0f);

		shadow.lift_target = 1.0f;                           // what the dragger sets on mouse down
		frame(0.03f);
		ASSERT_TRUE(shadow.lift > 0.0f && shadow.lift < 1.0f); // eased, not a jump
		for (int i = 0; i < 6; i++)
			frame(0.03f);
		ASSERT_TRUE(shadow.lift == 1.0f);

		shadow.lift_target = 0.0f;
		for (int i = 0; i < 8; i++)
			frame(0.03f);
		ASSERT_TRUE(shadow.lift == 0.0f);
	}

	// The progress fill eases toward a new value instead of jumping; the first frame snaps.
	TEST(Core.HAL, GUIProgressBar_EasesToValue)
	{
		THREAD_SCOPE(GUI);

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(300.0f, 100.0f);

		auto bar = std::make_shared<GUI::Elements::progress_bar>();
		bar->value = 0.2f;
		ui.add_child(bar);

		auto frame = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);
		};

		frame(0.016f);
		ASSERT_TRUE(std::abs(bar->displayed() - 0.2f) < 0.001f);   // first frame snapped

		bar->value = 0.9f;
		frame(0.016f);
		ASSERT_TRUE(bar->displayed() > 0.2f && bar->displayed() < 0.5f);   // moving, not there yet
		for (int i = 0; i < 30; i++)
			frame(0.016f);
		ASSERT_TRUE(std::abs(bar->displayed() - 0.9f) < 0.001f);   // arrived

		bar->animated = false;
		bar->value = 0.3f;
		frame(0.016f);
		ASSERT_TRUE(std::abs(bar->displayed() - 0.3f) < 0.001f);   // off: snaps
	}

	// A popup that is closed fades out first and leaves the tree only when the
	// fade ends; reopening it mid-fade brings the same popup back instead of
	// adding it twice. No GPU needed.
	TEST(Core.HAL, GUILayer_PopupFadesOutOnClose)
	{
		THREAD_SCOPE(GUI);

		// Shared-owned: closing and hit testing call get_ptr() on the root.
		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(400.0f, 200.0f);

		auto strip = std::make_shared<GUI::Elements::menu_strip>();
		auto file = strip->add_item("File");
		auto popup = file->get_menu();
		popup->add_item("New");
		ui.add_child(strip);

		auto frame = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);
		};

		frame(0.03f);
		file->open_menu();
		for (int i = 0; i < 8; i++)
			frame(0.03f);
		ASSERT_TRUE(popup->get_parent() != nullptr);
		ASSERT_TRUE(popup->layer_opacity == 1.0f);          // faded in

		file->close_menu();
		frame(0.03f);
		ASSERT_TRUE(popup->get_parent() != nullptr);        // still there, fading
		ASSERT_TRUE(popup->layer_opacity < 1.0f && popup->layer_opacity > 0.0f);

		for (int i = 0; i < 8; i++)
			frame(0.03f);
		ASSERT_TRUE(popup->get_parent() == nullptr);        // gone once the fade ended
		ASSERT_TRUE(popup->layer_opacity == 1.0f);          // ready for the next open

		// Reopen while it is fading out: the same popup comes back, once.
		file->open_menu();
		for (int i = 0; i < 8; i++)
			frame(0.03f);
		file->close_menu();
		frame(0.03f);
		file->open_menu();
		for (int i = 0; i < 12; i++)
			frame(0.03f);
		ASSERT_TRUE(popup->get_parent() != nullptr);
		ASSERT_TRUE(popup->layer_opacity == 1.0f);

		// Drawn once, not twice: it was never added a second time.
		ui.process_ui(0.03f);
		FrameGraph::Graph graph;
		ui.create_graph(graph);
		int copies = 0;
		for (const auto& e : graph.get_context<GUI::UIContext>().draw_infos)
			if (e.elem == popup.get() && e.before)
				copies++;
		ASSERT_TRUE(copies == 1);

		// With fades off a close is immediate.
		ui.fade_enabled = false;
		file->close_menu();
		frame(0.03f);
		ASSERT_TRUE(popup->get_parent() == nullptr);
	}

	// A toast over a hard red|blue seam: its translucent background shows the
	// backdrop blurred (blue has crossed the seam under it, which a plain
	// translucent plate would not do), and its opacity fades the whole toast as one
	// group (blur, strip and text), 0 = nothing, 1 = fully there.
	TEST(Core.HAL, GUIToast_FrostedAndGroupFade)
	{
		THREAD_SCOPE(GUI);
		constexpr uint W = 512, H = 128;
		constexpr float seam = 256.0f;

		GUI::user_interface ui;
		ui.size = vec2((float)W, (float)H);

		auto add_half = [&](float4 color, float x, float width)
		{
			auto half = std::make_shared<GUI::Elements::colored_rect>();
			half->color       = color;
			half->docking     = GUI::dock::NONE;
			half->width_size  = GUI::size_type::FIXED;
			half->height_size = GUI::size_type::FIXED;
			half->size        = vec2(width, (float)H);
			half->pos         = vec2(x, 0.0f);
			ui.add_child(half);
		};
		add_half(float4(1.0f, 0.0f, 0.0f, 1.0f), 0.0f, seam);
		add_half(float4(0.0f, 0.0f, 1.0f, 1.0f), seam, W - seam);

		auto toast = std::make_shared<GUI::Elements::toast_widget>("Saved", GUI::Elements::toast_kind::info, 4.0f);
		ui.add_child(toast);

		toast->set_opacity(1.0f);
		const auto full = render_ui(ui, W, H);

		const rect tb = toast->get_render_bounds();
		ASSERT_TRUE(tb.x < seam - 40.0f && tb.x + tb.w > seam + 40.0f);        // it spans the seam
		const uint y = (uint)(tb.y + 3.0f);                                    // above the text

		ASSERT_TRUE(full.at((uint)seam - 1, y, 2) > 0.05f);                    // blue under it, blurred across the seam
		ASSERT_TRUE(full.at((uint)seam - 1, y, 2) < 0.4f);                     // as a smear, not a swap
		ASSERT_TRUE(full.at((uint)seam - 17, y, 2) < 0.01f);                   // 16 px away the blur is gone
		ASSERT_TRUE(full.at(100, y, 0) > 0.2f && full.at(100, y, 0) < 0.6f);   // red darkened by the plate

		toast->set_opacity(0.5f);
		const auto half = render_ui(ui, W, H);
		toast->set_opacity(0.0f);
		const auto none = render_ui(ui, W, H);

		const float r_full = full.at(100, y, 0), r_half = half.at(100, y, 0), r_none = none.at(100, y, 0);
		ASSERT_TRUE(r_none > 0.98f);                  // opacity 0: only the background is left
		ASSERT_TRUE(r_none > r_half && r_half > r_full);
		ASSERT_TRUE(std::abs(r_half - 0.5f * (r_full + r_none)) < 0.03f);   // exactly the midpoint
		ASSERT_TRUE(none.at((uint)seam - 1, y, 2) < 0.01f);                 // and no blur either
	}

	// While a toast slides, everything that makes it up has to move with it: the
	// blur (drawn from the toast's rectangle) and the plate, strip and text (its
	// children). With the children left behind, the plate stays at the resting
	// place while the blur moves off: left of the slid toast there is a darkened
	// plate where only the plain background belongs.
	TEST(Core.HAL, GUIToast_SlideMovesChildrenAndBlurTogether)
	{
		THREAD_SCOPE(GUI);
		constexpr uint W = 512, H = 128;

		GUI::user_interface ui;
		ui.size = vec2((float)W, (float)H);

		auto background = std::make_shared<GUI::Elements::colored_rect>();
		background->color       = float4(1.0f, 0.0f, 0.0f, 1.0f);
		background->docking     = GUI::dock::NONE;
		background->width_size  = GUI::size_type::FIXED;
		background->height_size = GUI::size_type::FIXED;
		background->size        = vec2((float)W, (float)H);
		ui.add_child(background);

		auto toast = std::make_shared<GUI::Elements::toast_widget>("Saved", GUI::Elements::toast_kind::info, 4.0f);
		ui.add_child(toast);
		toast->set_opacity(1.0f);

		// Rendered once at rest first, as a real toast is: the children have been placed.
		render_ui(ui, W, H);

		toast->set_offset(80.0f);
		const auto img = render_ui(ui, W, H);

		const rect tb = toast->get_render_bounds();
		ASSERT_TRUE(tb.x > 70.0f);                                   // it did move
		const uint y = (uint)(tb.y + 3.0f);

		ASSERT_TRUE(img.at((uint)(tb.x - 10.0f), y, 0) > 0.98f);     // left of it: plain background, no plate
		ASSERT_TRUE(img.at((uint)(tb.x + 10.0f), y, 0) < 0.6f);      // inside it: the dark plate
		ASSERT_TRUE(img.at(20, y, 0) > 0.98f);                       // and nothing left behind at the old place

		// The accent strip is a child: it must have moved with the toast, not stayed behind.
		ASSERT_TRUE(img.at((uint)(tb.x + 1.0f), y, 2) > 0.7f);       // strip blue at the toast's left edge
		ASSERT_TRUE(img.at((uint)(tb.x + 1.0f), y, 0) < 0.4f);
	}

	// The same through the real flow: toast_manager puts the toast in its stack and
	// slides it from think(). Mid-slide the blurred area must be exactly the
	// toast's plate: on every side, one pixel inside is plate-over-blur and one
	// pixel outside is the plain background.
	TEST(Core.HAL, GUIToast_ManagerSlideBlurMatchesPlate)
	{
		THREAD_SCOPE(GUI);
		constexpr uint W = 640, H = 200;
		constexpr float seam = 320.0f;

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2((float)W, (float)H);

		auto add_half = [&](float4 color, float x, float width)
		{
			auto half = std::make_shared<GUI::Elements::colored_rect>();
			half->color       = color;
			half->docking     = GUI::dock::NONE;
			half->width_size  = GUI::size_type::FIXED;
			half->height_size = GUI::size_type::FIXED;
			half->size        = vec2(width, (float)H);
			half->pos         = vec2(x, 0.0f);
			ui.add_child(half);
		};
		add_half(float4(1.0f, 0.0f, 0.0f, 1.0f), 0.0f, seam);
		add_half(float4(0.0f, 0.0f, 1.0f, 1.0f), seam, W - seam);

		ui.add_child(std::make_shared<GUI::Elements::toast_manager>());
		GUI::Elements::toast_manager::show("Mid-slide", GUI::Elements::toast_kind::info, 4.0f);

		ui.process_ui(0.05f);
		for (int i = 0; i < 2; i++)
			ui.process_ui(0.1f);        // ~0.25 s in: sliding and fading in

		// Find the toast, then draw the frame exactly as it is (render_ui runs one more
		// zero-length process_ui, so nothing moves under it).
		GUI::Elements::toast_widget* toast = nullptr;
		{
			FrameGraph::Graph graph;
			ui.create_graph(graph);
			for (const auto& e : graph.get_context<GUI::UIContext>().draw_infos)
				if (auto* t = dynamic_cast<GUI::Elements::toast_widget*>(e.elem))
					toast = t;
		}
		ASSERT_TRUE(toast != nullptr);
		ASSERT_TRUE(toast->margin->left > 1.0f);                  // really mid-slide
		toast->layer_opacity = 1.0f;                              // read the colours, not the fade

		const auto img = render_ui(ui, W, H);
		const rect tb = toast->get_render_bounds();

		const uint mid_y = (uint)(tb.y + 3.0f);                   // above the text
		const uint left = (uint)tb.x, right = (uint)(tb.x + tb.w) - 1;
		const uint top = (uint)tb.y, bottom = (uint)(tb.y + tb.h) - 1;
		const uint mid_x = (uint)(tb.x + 20.0f);

		// Red background (left of the seam): plain = 1.0, plate over it = darkened.
		ASSERT_TRUE(img.at(left + 1, mid_y, 0) < 0.8f);           // inside, left edge: plate
		ASSERT_TRUE(img.at(left - 2, mid_y, 0) > 0.98f);          // outside, left edge: plain
		ASSERT_TRUE(img.at(mid_x, top + 1, 0) < 0.8f);            // inside, top edge: plate
		ASSERT_TRUE(img.at(mid_x, top - 2, 0) > 0.98f);           // outside, top edge: plain
		ASSERT_TRUE(img.at(mid_x, bottom - 1, 0) < 0.8f);         // inside, bottom edge: plate
		ASSERT_TRUE(img.at(mid_x, bottom + 2, 0) > 0.98f);        // outside, bottom edge: plain
		ASSERT_TRUE(img.at(right - 1, mid_y, 2) > 0.1f);          // inside, right edge: plate over blue
		ASSERT_TRUE(img.at(std::min(right + 2, W - 1), mid_y, 2) > 0.98f);   // outside (or past the window): plain blue
	}

	// The app's frame overlap: while a frame is drawn, the GUI thread has already
	// laid the next one out. A sliding toast is then drawn at bounds one step ahead
	// of the clip rectangles captured with the draw list. Whatever that does, the
	// blurred area and the plate must still agree on where the toast is.
	TEST(Core.HAL, GUIToast_SlideWithTheNextFrameAlreadyLaidOut)
	{
		THREAD_SCOPE(GUI);
		constexpr uint W = 640, H = 200;

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2((float)W, (float)H);

		auto background = std::make_shared<GUI::Elements::colored_rect>();
		background->color       = float4(1.0f, 0.0f, 0.0f, 1.0f);
		background->docking     = GUI::dock::NONE;
		background->width_size  = GUI::size_type::FIXED;
		background->height_size = GUI::size_type::FIXED;
		background->size        = vec2((float)W, (float)H);
		ui.add_child(background);

		ui.add_child(std::make_shared<GUI::Elements::toast_manager>());
		GUI::Elements::toast_manager::show("Mid-slide", GUI::Elements::toast_kind::info, 4.0f);

		ui.process_ui(0.05f);
		for (int i = 0; i < 2; i++)
			ui.process_ui(0.1f);                       // sliding

		GUI::Elements::toast_widget* toast = nullptr;
		{
			FrameGraph::Graph graph;
			ui.create_graph(graph);
			for (const auto& e : graph.get_context<GUI::UIContext>().draw_infos)
				if (auto* t = dynamic_cast<GUI::Elements::toast_widget*>(e.elem))
					toast = t;
		}
		ASSERT_TRUE(toast != nullptr);

		// Draw it with the next step (0.1 s further along) already laid out.
		toast->layer_opacity = 1.0f;
		const rect collected = toast->get_render_bounds();   // what the draw list is built from
		const auto img = render_ui(ui, W, H, nullptr, nullptr, 0.1f);
		ASSERT_TRUE(std::abs(toast->get_render_bounds().x - collected.x) > 1.0f);   // really one step ahead

		const uint mid_y = (uint)(collected.y + 3.0f);
		const uint left = (uint)collected.x, right = (uint)(collected.x + collected.w) - 1;

		// Where the toast was collected, the plate darkens the blurred red everywhere;
		// blur drawn at the newer bounds would leave bright strips there or outside.
		for (uint x = left + 1; x < std::min(right, W - 1); x += 8)
			ASSERT_TRUE(img.at(x, mid_y, 0) < 0.8f);
		ASSERT_TRUE(img.at(left - 2, mid_y, 0) > 0.98f);
	}

	// The slide: an offset moves the toast sideways without changing its width.
	TEST(Core.HAL, GUIToast_SlideMovesWithoutResizing)
	{
		THREAD_SCOPE(GUI);

		GUI::user_interface ui;
		ui.size = vec2(400.0f, 100.0f);

		auto toast = std::make_shared<GUI::Elements::toast_widget>("Saved", GUI::Elements::toast_kind::info, 4.0f);
		ui.add_child(toast);

		ui.process_ui(0.0f);
		const rect rest = toast->get_render_bounds();

		toast->set_offset(36.0f);
		ui.process_ui(0.0f);
		const rect slid = toast->get_render_bounds();
		ASSERT_TRUE(std::abs((slid.x - rest.x) - 36.0f) < 1.0f);
		ASSERT_TRUE(std::abs(slid.w - rest.w) < 1.0f);

		toast->set_offset(0.0f);
		ui.process_ui(0.0f);
		ASSERT_TRUE(std::abs(toast->get_render_bounds().x - rest.x) < 1.0f);
	}

	// The manager's lifecycle: a toast arrives sliding and fading in, settles,
	// slides and fades out near the end of its life, then is gone.
	TEST(Core.HAL, GUIToast_ManagerAnimates)
	{
		THREAD_SCOPE(GUI);

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(600.0f, 300.0f);
		ui.add_child(std::make_shared<GUI::Elements::toast_manager>());

		auto find_toast = [&]() -> GUI::Elements::toast_widget*
		{
			FrameGraph::Graph graph;
			ui.create_graph(graph);
			for (const auto& e : graph.get_context<GUI::UIContext>().draw_infos)
				if (auto* t = dynamic_cast<GUI::Elements::toast_widget*>(e.elem))
					return t;
			return nullptr;
		};

		GUI::Elements::toast_manager::show("Hello", GUI::Elements::toast_kind::info, 1.0f);

		ui.process_ui(0.05f);
		auto* toast = find_toast();
		ASSERT_TRUE(toast != nullptr);
		ASSERT_TRUE(toast->layer_opacity < 0.5f);          // arriving: faint,
		ASSERT_TRUE(toast->margin->left > 20.0f);          // and still off to the right

		for (int i = 0; i < 4; i++)                         // ~0.45 s in: settled (fades are 0.4 s, life 1 s)
			ui.process_ui(0.1f);
		toast = find_toast();
		ASSERT_TRUE(toast != nullptr);
		ASSERT_TRUE(toast->layer_opacity == 1.0f);
		ASSERT_TRUE(std::abs(float(toast->margin->left)) < 0.5f);

		for (int i = 0; i < 3; i++)                         // ~0.75 s in: leaving
			ui.process_ui(0.1f);
		toast = find_toast();
		ASSERT_TRUE(toast != nullptr);
		ASSERT_TRUE(toast->layer_opacity < 1.0f);
		ASSERT_TRUE(toast->margin->left > 1.0f);

		for (int i = 0; i < 6; i++)                         // past its life
			ui.process_ui(0.1f);
		ASSERT_TRUE(find_toast() == nullptr);
	}

	// Context menus open through menu_list::self_open and close through
	// close_menus: both fade now, like submenus do.
	TEST(Core.HAL, GUILayer_ContextMenuFades)
	{
		THREAD_SCOPE(GUI);

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(400.0f, 200.0f);

		auto frame = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);
		};

		auto menu = std::make_shared<GUI::Elements::menu_list>();
		menu->add_item("Cut");
		menu->add_item("Copy");

		frame(0.03f);
		menu->self_open(&ui);
		frame(0.03f);
		ASSERT_TRUE(menu->layer_opacity > 0.0f && menu->layer_opacity < 1.0f);   // fading in
		for (int i = 0; i < 8; i++)
			frame(0.03f);
		ASSERT_TRUE(menu->get_parent() != nullptr);
		ASSERT_TRUE(menu->layer_opacity == 1.0f);

		ui.close_menus();   // a press elsewhere
		frame(0.03f);
		ASSERT_TRUE(menu->get_parent() != nullptr);                               // still fading out
		ASSERT_TRUE(menu->layer_opacity < 1.0f);
		for (int i = 0; i < 8; i++)
			frame(0.03f);
		ASSERT_TRUE(menu->get_parent() == nullptr);

		// Opened again right after a close: the same popup comes back.
		menu->self_open(&ui);
		for (int i = 0; i < 8; i++)
			frame(0.03f);
		ui.close_menus();
		frame(0.03f);
		menu->self_open(&ui);
		for (int i = 0; i < 12; i++)
			frame(0.03f);
		ASSERT_TRUE(menu->get_parent() != nullptr);
		ASSERT_TRUE(menu->layer_opacity == 1.0f);
	}

	// A combo box dropdown is a menu_list too: it fades in on the click that opens
	// it and fades out when closed, and the click that closes-and-reopens it (the
	// press closes, the release opens) keeps one dropdown, not two.
	TEST(Core.HAL, GUILayer_ComboDropdownFades)
	{
		THREAD_SCOPE(GUI);

		auto ui_owner = std::make_shared<GUI::user_interface>();
		auto& ui = *ui_owner;
		ui.size = vec2(400.0f, 200.0f);

		auto frame = [&](float dt)
		{
			ui.process_ui(dt);
			FrameGraph::Graph graph;
			ui.create_graph(graph);
		};

		auto combo = std::make_shared<GUI::Elements::combo_box>();
		combo->add_item("Alpha");
		combo->add_item("Beta");
		combo->docking = GUI::dock::NONE;
		combo->width_size = GUI::size_type::FIXED;
		combo->size = vec2(160.0f, 25.0f);
		combo->pos = vec2(20.0f, 20.0f);
		ui.add_child(combo);
		frame(0.03f);
		ASSERT_TRUE(!combo->is_menu_open());

		combo->on_mouse_action(mouse_action::UP, mouse_button::LEFT, vec2(10.0f, 10.0f));   // the click
		frame(0.03f);
		ASSERT_TRUE(combo->is_menu_open());
		for (int i = 0; i < 8; i++)
			frame(0.03f);
		ASSERT_TRUE(combo->is_menu_open());

		combo->close_menus();
		frame(0.03f);
		ASSERT_TRUE(combo->is_menu_open());           // fading out, not gone yet
		for (int i = 0; i < 8; i++)
			frame(0.03f);
		ASSERT_TRUE(!combo->is_menu_open());          // gone once the fade ended

		// Press closes, release opens: the dropdown that was closing comes back.
		combo->on_mouse_action(mouse_action::UP, mouse_button::LEFT, vec2(10.0f, 10.0f));
		for (int i = 0; i < 8; i++)
			frame(0.03f);
		combo->close_menus();
		frame(0.03f);
		combo->on_mouse_action(mouse_action::UP, mouse_button::LEFT, vec2(10.0f, 10.0f));
		for (int i = 0; i < 12; i++)
			frame(0.03f);
		ASSERT_TRUE(combo->is_menu_open());
	}
}
