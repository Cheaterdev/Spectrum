#pragma once
// Included after the imports by the Test.GUI*.ixx files, so each gets its own copy and none waits for another.
namespace
{
	using Test::UI_RT_FORMAT;
	using Test::set_ui_target;

	GUI::touch_event make_touch(int flags, int id, float x, float y)
	{
		GUI::touch_event e;
		e.flags = flags;
		e.touches.push_back({ id, x, y });
		return e;
	}

	// Red channel of a read-back R16G16B16A16_FLOAT target.
	struct fx_image
	{
		HAL::texture_data::ptr data;

		float at(uint x, uint y, uint channel = 0) const
		{
			const auto& mip = *data->array[0]->mips[0];
			const uint16_t* row = reinterpret_cast<const uint16_t*>(mip.data.data() + size_t(y) * mip.width_stride);
			const uint32_t h = row[x * 4 + channel];
			const uint32_t e = (h >> 10) & 0x1f, m = h & 0x3ff;
			return e == 0 ? std::ldexp(float(m), -24) : std::ldexp(float(m | 0x400), int(e) - 25);
		}
	};

	// A flat grey rect at (64,32) 128x64 on black, then draw_fx over it.
	fx_image render_fx(const GUI::FxParams& params)
	{
		constexpr uint W = 256, H = 128;
		auto& device = RenderSystem::get().device();

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::Tex2D(UI_RT_FORMAT, {W, H}, 1, 1, HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
		list->begin(L"render_fx");

		HAL::Texture2DView view(tex, *list);
		set_ui_target(list, view, vec4(0.0f, 0.0f, 0.0f, 1.0f));

		sizer_long full_vp;
		full_vp.left   = 0;
		full_vp.top    = 0;
		full_vp.right  = (long)W;
		full_vp.bottom = (long)H;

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

		const rect shape{ vec2(64.0f, 32.0f), vec2(128.0f, 64.0f) };
		renderer.draw_color(c, float4(0.2f, 0.2f, 0.2f, 1.0f), shape);
		renderer.draw_fx(c, shape, params);
		renderer.flush(c);

		list->execute_and_wait();
		return { Test::readback_texture(tex.get()) };
	}

	// Lays out and draws a whole user_interface the way UI_Render does (create_graph,
	// the pre-draw pass, then the draw list in one command list) into a W x H
	// target cleared to black, and reads it back.
	// advance_dt >= 0 lays the NEXT frame out between building the draw list and
	// drawing it, which is what the app does when the GUI thread runs ahead of the
	// frame still being recorded: elements are drawn at newer bounds than the
	// clip rectangles captured in the draw list.
	fx_image render_ui(GUI::user_interface& ui, uint W, uint H, double* record_and_execute_ms = nullptr, double* record_ms = nullptr, float advance_dt = -1.0f)
	{
		auto& device = RenderSystem::get().device();

		auto tex = std::make_shared<HAL::TextureResource>(device,
			HAL::ResourceDesc::Tex2D(UI_RT_FORMAT, {W, H}, 1, 1, HAL::ResFlags::RenderTarget),
			HAL::HeapType::DEFAULT);

		ui.process_ui(0.0f);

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

		const auto timer_start = std::chrono::steady_clock::now();

		if (advance_dt >= 0.0f)
			ui.process_ui(advance_dt);

		auto list = device.get_queue(HAL::CommandListType::DIRECT)->get_free_list();
		list->begin(L"render_ui");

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
			c.scale         = e.scale;
			c.ui_clipping   = e.clip;
			c.offset        = e.offset;
			c.scissors      = e.scissors;
			c.window_size   = ui_ctx.scaled_size;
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

		if (record_ms)
			*record_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - timer_start).count();

		list->execute_and_wait();

		if (record_and_execute_ms)
			*record_and_execute_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - timer_start).count();

		return { Test::readback_texture(tex.get()) };
	}
}
