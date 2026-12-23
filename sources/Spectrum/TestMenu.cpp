#include "TestMenu.h"

void open_code_editor(GUI::Elements::dock_base& docker, std::string file_name, int line, int column)
{
	GUI::base::ptr page(new GUI::base());
	page->docking = GUI::dock::FILL;
	page->padding = { 10, 10, 10, 10 };

	auto hint = std::make_shared<GUI::Elements::label>();
	hint->docking = GUI::dock::TOP;
	hint->text = "Enter, Tab, wheel to scroll. Select text: Ctrl+B / Ctrl+I, right-click > Color. Drag selected text to move it.";
	hint->margin = { 0, 0, 0, 8 };
	page->add_child(hint);

	auto code = std::make_shared<GUI::Elements::edit_text>(Text::Style{ 14, Text::Weight::Normal, Text::Family::Mono });
	code->multiline = true;
	code->line_numbers = true;

	const std::string extension = std::filesystem::path(file_name).extension().string();
	if (extension == ".hlsl" || extension == ".hlsli" || extension == ".h")
		code->highlighter = GUI::Syntax::highlight_hlsl;

	std::ifstream file(file_name);
	std::stringstream source;
	source << file.rdbuf();
	code->set_text(file ? source.str() : "// " + file_name + " not found\n");

	// Compile the buffer exactly as the engine compiles this pixel
	// shader, and pin DXC's messages to the text.
	// Fixed sizes, like the viewport toolbar: a MATCH_CHILDREN row
	// of LEFT-docked children measures to zero height.
	GUI::base::ptr toolbar(new GUI::base());
	toolbar->docking = GUI::dock::TOP;
	toolbar->height_size = GUI::size_type::FIXED;
	toolbar->size = { 0, 26 };
	toolbar->margin = { 0, 0, 0, 6 };

	auto compile = std::make_shared<GUI::Elements::button>();
	compile->get_label()->text = "Compile";
	compile->docking = GUI::dock::LEFT;
	compile->width_size = GUI::size_type::FIXED;
	compile->size = { 90, 26 };
	toolbar->add_child(compile);

	auto status = std::make_shared<GUI::Elements::label>();
	status->docking = GUI::dock::FILL;
	status->magnet_text = FW1_LEFT | FW1_VCENTER;
	status->margin = { 10, 0, 0, 0 };
	status->text = "Press Compile to check the shader";
	toolbar->add_child(status);

	GUI::Elements::edit_text::wptr code_weak = code;
	GUI::Elements::label::wptr status_weak = status;
	compile->on_click = [code_weak, status_weak, file_name](GUI::Elements::button::ptr)
		{
			auto code = code_weak.lock();
			if (!code) return;

			std::string errors;
			auto result = HAL::ShaderCompiler::get().Compile_Shader(code->get_text(), { HAL::shader_macro("BUILD_FUNC_PS") },
				"ps_6_8", "PS", HAL::ShaderOptions::None, nullptr, file_name, &errors);

			// DXC (clang-style): "file:line:col: error: message"; the lines in
			// between (source excerpt, caret) don't match and are skipped.
			const std::string short_name = std::filesystem::path(file_name).filename().string();

			std::vector<Text::Diagnostic> diagnostics;
			std::istringstream lines(errors);
			for (std::string line; std::getline(lines, line); )
			{
				if (!line.empty() && line.back() == '\r') line.pop_back();

				Text::Diagnostic d;
				size_t severity = std::string::npos, text_at = 0;
				for (auto [tag, warning] : { std::pair{ ": fatal error: ", false }, std::pair{ ": error: ", false }, std::pair{ ": warning: ", true } })
					if ((severity = line.find(tag)) != std::string::npos)
					{
						d.warning = warning;
						text_at   = severity + std::strlen(tag);
						break;
					}
				if (severity == std::string::npos) continue;

				// "file:line:col" -- split from the right, the path may hold ':'.
				const std::string location = line.substr(0, severity);
				const size_t col_sep  = location.rfind(':');
				const size_t line_sep = col_sep == std::string::npos ? std::string::npos : location.rfind(':', col_sep - 1);
				if (line_sep == std::string::npos) continue;

				const std::string where = location.substr(0, line_sep);
				const int line_no = std::atoi(location.c_str() + line_sep + 1);
				const int col_no  = std::atoi(location.c_str() + col_sep + 1);
				d.message = line.substr(text_at);

				// Errors inside included files are pinned to the first line.
				if (std::filesystem::path(where).filename().string() == short_name)
				{
					d.line   = std::max(0, line_no - 1);
					d.column = std::max(0, col_no - 1);
				}
				else
					d.message = where + ":" + std::to_string(line_no) + ": " + d.message;

				diagnostics.push_back(std::move(d));
			}

			const size_t error_count = std::count_if(diagnostics.begin(), diagnostics.end(), [](auto& d) { return !d.warning; });
			if (auto s = status_weak.lock())
				s->text = result ? "Compiled OK" + (diagnostics.empty() ? std::string() : " (" + std::to_string(diagnostics.size()) + " warnings)")
				                 : std::to_string(error_count) + " error(s), hover the red marks for details";

			code->set_diagnostics(std::move(diagnostics));
		};

	page->add_child(toolbar);

	code->docking = GUI::dock::FILL;
	page->add_child(code);

	if (line > 0)
		code->goto_line(uint32_t(line - 1), uint32_t(std::max(column - 1, 0)));

	docker.get_tabs()->add_page(std::filesystem::path(file_name).filename().string(), page);
}

void fill_test_menu(GUI::Elements::menu_list::ptr test, GUI::user_interface* ui, GUI::Elements::dock_base* docker)
{
	// Ribbon demo: tabs of captioned groups; large, small and icon buttons,
	// toggles, a menu button, a disabled one, and a contextual tab. Icons are
	// emoji (u8 escapes, so the source's encoding doesn't matter).
	test->add_item("Ribbon demo")->on_click = [ui, shown = GUI::Elements::ribbon::ptr()](GUI::Elements::menu_list_element::ptr) mutable
		{
			using namespace GUI::Elements;

			if (shown)
			{
				shown->remove_from_parent();
				shown.reset();
				return;
			}

			struct demo_state
			{
				bool effects = true;
				bool can_undo = false;
				bool grid = true;
			};
			auto state = std::make_shared<demo_state>();
			auto emoji = [](const char8_t* s) { return std::string(reinterpret_cast<const char*>(s)); };
			auto say = [](const char* text) { return [text] { toast_manager::show(text, toast_kind::info, 2.0f); }; };

			auto rb = std::make_shared<ribbon>();

			auto home = rb->add_tab("Home");
			auto files = home->add_group("File");
			files->add_large(emoji(u8"\U0001F4C4"), "New", say("New"));
			files->add_large(emoji(u8"\U0001F4C2"), "Open", say("Open"));
			files->add_small(emoji(u8"\U0001F4BE"), "Save", say("Save"));
			files->add_small(emoji(u8"\U0001F4E4"), "Export", say("Export"));
			files->add_small(emoji(u8"\U0001F5A8"), "Print", say("Print"));

			auto edit = home->add_group("Edit");
			auto undo = edit->add_large(emoji(u8"↩"), "Undo", [state] { state->can_undo = false; });
			undo->is_enabled = [state] { return state->can_undo; };
			edit->add_small(emoji(u8"✂"), "Cut", [state] { state->can_undo = true; });
			edit->add_small(emoji(u8"\U0001F4D1"), "Copy", [state] { state->can_undo = true; });
			edit->add_small(emoji(u8"\U0001F4CB"), "Paste", [state] { state->can_undo = true; });

			auto add_menu = std::make_shared<menu_list>();
			add_menu->add_item("Mesh");
			add_menu->add_item("Material");
			add_menu->add_item("Sound");
			auto tools = home->add_group("Tools");
			auto fx = tools->add_large(emoji(u8"✨"), "Effects", [state] { state->effects = !state->effects; });
			fx->is_checked = [state] { return state->effects; };
			fx->tooltip = "Toggle the demo effect";
			// A split button: the icon runs the action, the arrow opens the menu.
			tools->add_large(emoji(u8"\U0001F3A8"), "Add", say("Add"), add_menu, true);

			auto view = rb->add_tab("View");
			auto show = view->add_group("Show");
			auto grid = show->add_small(emoji(u8"▦"), "Grid", [state] { state->grid = !state->grid; });
			grid->is_checked = [state] { return state->grid; };
			show->add_small(emoji(u8"\U0001F4CA"), "Stats", say("Stats"));
			auto layout = view->add_group("Layout");
			auto rb_weak = std::weak_ptr<ribbon>(rb);
			layout->add_large(emoji(u8"\U0001F446"), "Touch mode", [rb_weak]
				{
					if (auto r = rb_weak.lock())
						r->set_touch_mode(!r->is_touch_mode());
				});
			layout->add_large(emoji(u8"\U0001F3F7"), "Object tab", [rb_weak]
				{
					if (auto r = rb_weak.lock())
						r->set_tab_visible(2, !r->is_tab_visible(2));
				});

			auto object = rb->add_tab("Object", true);
			auto transform = object->add_group("Transform");
			transform->add_large(emoji(u8"↔"), "Move", say("Move"));
			transform->add_large(emoji(u8"\U0001F504"), "Rotate", say("Rotate"));
			transform->add_large(emoji(u8"\U0001F50D"), "Scale", say("Scale"));
			rb->set_tab_visible(2, false);

			ui->add_child(rb);
			shown = rb;
		};
	test->add_item("Editor")->on_click = [ui, docker](GUI::Elements::menu_list_element::ptr elem)
		{
			GUI::base::ptr page(new GUI::base());
			page->docking = GUI::dock::FILL;
			page->padding = { 10, 10, 10, 10 };

			auto hint = std::make_shared<GUI::Elements::label>();
			hint->docking = GUI::dock::TOP;
			hint->text = "Type anything. Double-click selects a word, triple-click the line; Ctrl+Z / Ctrl+Y undo and redo.";
			page->add_child(hint);

			auto editor = std::make_shared<GUI::Elements::edit_text>();
			editor->docking = GUI::dock::TOP;
			editor->size = { 420, 30 };
			editor->margin = { 0, 8, 0, 8 };
			editor->placeholder = "Type here...";
			editor->set_text("Hello, \xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82, \xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7 \xF0\x9F\x98\x80");
			page->add_child(editor);

			auto mirror = std::make_shared<GUI::Elements::label>();
			mirror->docking = GUI::dock::TOP;
			mirror->font_size = GUI::FontSizes::Big;
			mirror->text = editor->get_text();
			page->add_child(mirror);

			GUI::Elements::label::wptr mirror_weak = mirror;
			editor->on_change = [mirror_weak](const std::string& text)
				{
					if (auto m = mirror_weak.lock())
						m->text = text;
				};

			// Second field: a target for dragging text between fields.
			auto second = std::make_shared<GUI::Elements::edit_text>();
			second->docking = GUI::dock::TOP;
			second->size = { 420, 30 };
			second->margin = { 0, 8, 0, 8 };
			second->placeholder = "Drag selected text here (hold Ctrl to copy)";
			page->add_child(second);

			docker->get_tabs()->add_page("Editor test", page);
		};

	test->add_item("Code editor")->on_click = [ui, docker](GUI::Elements::menu_list_element::ptr)
		{
			open_code_editor(*docker, "shaders/gui/glyph.hlsl", 0, 0);
		};

	// The backlog widgets in one place: numeric boxes, a searchable
	// combo, a multi-select list, toasts, all inside a split view.
	test->add_item("Widgets")->on_click = [ui, docker](GUI::Elements::menu_list_element::ptr)
		{
			using namespace GUI::Elements;

			auto split = std::make_shared<split_view>(true);
			split->docking = GUI::dock::FILL;
			split->ratio   = 0.55f;
			split->first()->padding  = { 10, 10, 10, 10 };
			split->second()->padding = { 10, 10, 10, 10 };

			auto status = std::make_shared<label>();
			auto add_row = [&](const std::string& caption, GUI::base::ptr widget)
				{
					auto row = std::make_shared<layouts::horizontal>();
					row->docking = GUI::dock::TOP;
					row->x_type  = GUI::pos_x_type::LEFT;
					row->margin  = { 0, 0, 0, 8 };

					auto name = std::make_shared<label>();
					name->text = caption;
					name->width_size = GUI::size_type::FIXED;
					name->size = { 130, 26 };
					name->magnet_text = FW1_LEFT | FW1_VCENTER;
					row->add_child(name);
					row->add_child(widget);
					split->first()->add_child(row);
				};

			label::wptr status_weak = status;
			auto report = [status_weak](const std::string& text)
				{
					if (auto s = status_weak.lock()) s->text = text;
				};

			auto number = std::make_shared<float_box>();
			number->min = 0;
			number->max = 10;
			number->set_value(2.5f);
			number->on_value_change = [report](float v) { report("float_box = " + std::to_string(v)); };
			add_row("Float [0..10]", number);

			auto position = std::make_shared<vector_box>(3);
			position->on_value_change = [report](float4 v)
				{
					report(std::format("vector_box = ({}, {}, {})", v.x, v.y, v.z));
				};
			add_row("Position", position);

			auto color = std::make_shared<vector_box>(4);
			color->set_range(0, 1);
			color->set_step(0.05f);
			color->set_value(float4(1, 0.5f, 0.25f, 1));
			add_row("Color [0..1]", color);

			auto combo = std::make_shared<combo_box>();
			combo->set_searchable(true);
			combo->size = { 220, 26 };
			for (const char* name : { "Albedo", "Normal", "Roughness", "Metallic", "Ambient occlusion",
			                          "Emissive", "Height", "Opacity", "Subsurface", "Clear coat" })
			{
				std::string item = name;
				combo->add_item(item)->on_select = [report, item]() { report("combo = " + item); };
			}
			combo->get_label()->text = "Albedo";
			add_row("Searchable combo", combo);

			auto toasts = std::make_shared<layouts::horizontal>();
			const std::pair<const char*, toast_kind> toast_options[] = {
				{ "Info", toast_kind::info }, { "Success", toast_kind::success },
				{ "Warning", toast_kind::warning }, { "Error", toast_kind::error }
			};
			for (const auto& option : toast_options)
			{
				const std::string caption = option.first;
				const toast_kind kind = option.second;
				auto b = std::make_shared<button>();
				b->get_label()->text = caption;
				b->size   = { 70, 26 };
				b->margin = { 0, 0, 6, 0 };
				b->on_click = [kind, caption](button::ptr)
					{
						toast_manager::show(caption + ": something happened at " + std::format("{:%T}", std::chrono::system_clock::now()), kind);
					};
				toasts->add_child(b);
			}
			add_row("Toasts", toasts);

			// Procedural shadow and glow (Properties > UI Effects). They are drawn
			// outside the element, so the cards keep margins around them.
			auto shadow_row = std::make_shared<layouts::horizontal>();
			auto add_panel = [&](GUI::base::ptr row, const std::string& caption, bool shadow, bool glow)
				{
					auto card = std::make_shared<colored_rect>();
					card->color = float4(0.14f, 0.16f, 0.22f, 1.0f);
					card->width_size = GUI::size_type::FIXED;
					card->height_size = GUI::size_type::FIXED;
					card->size = { 96, 44 };
					card->margin = { 8, 8, 22, 12 };
					if (shadow)
						card->add_effect<GUI::Shadow>().style.radius = 4.0f;
					if (glow)
					{
						auto& glow_effect = card->add_effect<GUI::Glow>();
						glow_effect.style.color = float4(0.21f, 0.45f, 0.79f, 1.0f);
						glow_effect.style.radius = 4.0f;
					}

					auto text = std::make_shared<label>();
					text->docking = GUI::dock::FILL;
					text->magnet_text = FW1_CENTER | FW1_VCENTER | FW1_NOWORDWRAP;
					text->text = caption;
					card->add_child(text);
					row->add_child(card);
				};
			add_panel(shadow_row, "Shadow", true, false);
			add_panel(shadow_row, "Glow", false, true);
			add_panel(shadow_row, "Both", true, true);
			add_row("Shadow & glow", shadow_row);

			// Backdrop blur: a translucent panel over loud stripes, so what the
			// blur does (radius, saturation, tint, grain in Properties > UI
			// Backdrop) is visible on hard edges.
			auto blur_stage = std::make_shared<GUI::base>();
			blur_stage->width_size = GUI::size_type::FIXED;
			blur_stage->height_size = GUI::size_type::FIXED;
			blur_stage->size = { 330, 110 };
			blur_stage->margin = { 0, 0, 0, 6 };
			const float4 stripe_colors[] = { float4(0.92f, 0.22f, 0.22f, 1), float4(0.05f, 0.05f, 0.08f, 1),
			                                  float4(0.25f, 0.85f, 0.35f, 1), float4(0.95f, 0.95f, 0.95f, 1),
			                                  float4(0.22f, 0.42f, 0.95f, 1), float4(0.05f, 0.05f, 0.08f, 1) };
			for (int i = 0; i < 27; i++)
			{
				auto stripe = std::make_shared<colored_rect>();
				stripe->color = stripe_colors[i % 6];
				stripe->docking = GUI::dock::LEFT;
				stripe->width_size = GUI::size_type::FIXED;
				stripe->height_size = GUI::size_type::MATCH_PARENT;
				stripe->size = { 12, 0 };
				blur_stage->add_child(stripe);
			}

			auto blur_panel = std::make_shared<colored_rect>();
			blur_panel->color = float4(0.04f, 0.05f, 0.08f, 0.25f);
			blur_panel->docking = GUI::dock::NONE;
			blur_panel->width_size = GUI::size_type::FIXED;
			blur_panel->height_size = GUI::size_type::FIXED;
			blur_panel->size = { 220, 64 };
			blur_panel->pos = { 55, 23 };
			blur_panel->add_effect<GUI::BackdropBlur>();
			blur_panel->add_effect<GUI::Shadow>();
			auto& blur_light = blur_panel->add_effect<GUI::LightOverlay>();
			blur_light.inner = true;
			blur_light.radius = 4.0f;
			auto blur_text = std::make_shared<label>();
			blur_text->docking = GUI::dock::FILL;
			blur_text->magnet_text = FW1_CENTER | FW1_VCENTER | FW1_NOWORDWRAP;
			blur_text->text = "Blur test";
			blur_panel->add_child(blur_text);
			blur_stage->add_child(blur_panel);
			add_row("Backdrop blur", blur_stage);

			status->docking = GUI::dock::TOP;
			status->text = "Commit a value (Enter / click away) or pick something.";
			split->first()->add_child(status);

			auto hint = std::make_shared<label>();
			hint->docking = GUI::dock::TOP;
			hint->text = "Multi-select: Ctrl toggles, Shift selects a range. Drag the divider.";
			hint->margin = { 0, 0, 0, 8 };
			split->second()->add_child(hint);

			auto selection = std::make_shared<label>();
			selection->docking = GUI::dock::BOTTOM;
			split->second()->add_child(selection);

			auto list = std::make_shared<list_box>();
			list->docking = GUI::dock::FILL;
			list->multi_select = true;
			for (int i = 1; i <= 30; i++)
				list->add_item("Item " + std::to_string(i));
			label::wptr selection_weak = selection;
			list->on_selection_changed = [selection_weak](const std::vector<int>& indices)
				{
					std::string text = "Selected:";
					for (int i : indices) text += " " + std::to_string(i + 1);
					if (auto s = selection_weak.lock()) s->text = text;
				};
			split->second()->add_child(list);

			docker->get_tabs()->add_page("Widgets", split);
		};

	// The cursor-driven light effects (Properties > UI Effects) on plain
	// cards, so each one can be looked at alone and together.
	test->add_item("Effects")->on_click = [ui, docker](GUI::Elements::menu_list_element::ptr)
		{
			using namespace GUI::Elements;

			GUI::base::ptr page(new GUI::base());
			page->docking = GUI::dock::FILL;
			page->padding = { 16, 16, 16, 16 };

			auto hint = std::make_shared<label>();
			hint->docking = GUI::dock::TOP;
			hint->margin = { 0, 0, 0, 12 };
			hint->text = "Hover the cards, click the ripple cards, click a text field for its focus ring. Strength, size and on/off are in Properties > UI Effects.";
			page->add_child(hint);

			auto add_row = [&](float height)
				{
					auto row = std::make_shared<GUI::base>();
					row->docking = GUI::dock::TOP;
					row->height_size = GUI::size_type::FIXED;
					row->size = { 0, height };
					row->margin = { 0, 0, 0, 10 };
					page->add_child(row);
					return row;
				};

			auto add_card = [&](GUI::base::ptr row, const std::string& caption, bool reveal, bool border, bool shine)
				{
					auto card = std::make_shared<colored_rect>();
					card->color = float4(0.10f, 0.12f, 0.17f, 1.0f);
					card->docking = GUI::dock::LEFT;
					card->width_size = GUI::size_type::FIXED;
					card->height_size = GUI::size_type::FIXED;
					card->size = { 180, 52 };
					card->margin = { 0, 0, 10, 0 };
					auto& light = card->add_effect<GUI::LightOverlay>();
					light.reveal = reveal;
					light.border = border;
					light.shine = shine;
					light.radius = 6.0f;

					auto text = std::make_shared<label>();
					text->docking = GUI::dock::FILL;
					text->magnet_text = FW1_CENTER | FW1_VCENTER | FW1_NOWORDWRAP;
					text->text = caption;
					card->add_child(text);
					row->add_child(card);
					return card;
				};

			auto singles = add_row(52);
			add_card(singles, "Reveal highlight", true, false, false);
			add_card(singles, "Edge light", false, true, false);
			add_card(singles, "Shine sweep", false, false, true);

			auto combined = add_row(52);
			add_card(combined, "All three", true, true, true);

			// Cheap effects: a click wave, and depth from an inner shadow.
			auto cheap = add_row(52);
			auto ripple_card = add_card(cheap, "Press ripple (click)", false, false, false);
			ripple_card->add_effect<GUI::LightOverlay>().ripple = true;
			auto inner_card = add_card(cheap, "Inner shadow", false, false, false);
			inner_card->add_effect<GUI::LightOverlay>().inner = true;
			auto both_card = add_card(cheap, "Ripple + inner", false, false, false);
			both_card->add_effect<GUI::LightOverlay>().ripple = true;
			both_card->add_effect<GUI::LightOverlay>().inner = true;

			// Group fade (base::layer_opacity): the card and the two overlapping
			// children fade as one unit, so the overlap never shows the lower
			// child through the upper one (what per-element alpha would do).
			auto fade_row = add_row(52);
			auto group = std::make_shared<colored_rect>();
			group->color = float4(0.10f, 0.12f, 0.17f, 1.0f);
			group->docking = GUI::dock::LEFT;
			group->width_size = GUI::size_type::FIXED;
			group->height_size = GUI::size_type::FIXED;
			group->size = { 180, 52 };
			group->margin = { 0, 0, 10, 0 };
			group->add_effect<GUI::Shadow>().style.radius = 4.0f;
			for (auto [x, color] : { std::pair{ 24.0f, float4(0.20f, 0.80f, 0.35f, 1.0f) },
			                         std::pair{ 64.0f, float4(0.25f, 0.45f, 0.95f, 1.0f) } })
			{
				auto blob = std::make_shared<colored_rect>();
				blob->color = color;
				blob->docking = GUI::dock::NONE;
				blob->width_size = GUI::size_type::FIXED;
				blob->height_size = GUI::size_type::FIXED;
				blob->size = { 80, 32 };
				blob->pos = { x, 10 };
				group->add_child(blob);
			}
			fade_row->add_child(group);

			auto fade_button = std::make_shared<button>();
			fade_button->get_label()->text = "Fade out / in";
			fade_button->docking = GUI::dock::LEFT;
			fade_button->width_size = GUI::size_type::FIXED;
			fade_button->size = { 120, 30 };
			fade_button->margin = { 0, 11, 10, 0 };
			GUI::base::wptr group_weak = group;
			fade_button->on_click = [group_weak](button::ptr)
				{
					if (auto g = group_weak.lock())
						g->fade_to(g->layer_opacity > 0.5f ? 0.15f : 1.0f, 0.5f);
				};
			fade_row->add_child(fade_button);

			auto buttons = add_row(36);
			for (const char* name : { "Buttons", "get", "reveal", "and edge" })
			{
				auto b = std::make_shared<button>();
				b->get_label()->text = name;
				b->docking = GUI::dock::LEFT;
				b->width_size = GUI::size_type::FIXED;
				b->size = { 110, 30 };
				b->margin = { 0, 0, 10, 0 };
				buttons->add_child(b);
			}

			// Animated progress bar (eased fill, sweeping highlight, glowing edge)
			// and a button that opens a window to try the open / close fades and
			// the lift while its title bar is dragged.
			auto progress_row = add_row(30);
			auto progress = std::make_shared<progress_bar>();
			progress->docking = GUI::dock::LEFT;
			progress->width_size = GUI::size_type::FIXED;
			progress->height_size = GUI::size_type::FIXED;
			progress->size = { 220, 12 };
			progress->margin = { 0, 9, 10, 0 };
			progress->value = 0.35f;
			progress_row->add_child(progress);

			auto step_button = std::make_shared<button>();
			step_button->get_label()->text = "Progress +25%";
			step_button->docking = GUI::dock::LEFT;
			step_button->width_size = GUI::size_type::FIXED;
			step_button->size = { 120, 30 };
			step_button->margin = { 0, 0, 10, 0 };
			GUI::Elements::progress_bar::wptr progress_weak = progress;
			step_button->on_click = [progress_weak](button::ptr)
				{
					if (auto p = progress_weak.lock())
						p->value = p->value >= 0.99f ? 0.0f : std::min(1.0f, float(p->value) + 0.25f);
				};
			progress_row->add_child(step_button);

			auto window_button = std::make_shared<button>();
			window_button->get_label()->text = "Open window";
			window_button->docking = GUI::dock::LEFT;
			window_button->width_size = GUI::size_type::FIXED;
			window_button->size = { 110, 30 };
			window_button->margin = { 0, 0, 10, 0 };
			window_button->on_click = [ui](button::ptr)
				{
					auto w = std::make_shared<GUI::Elements::window>();
					w->set_title("Fades in, fades out");
					w->width_size = GUI::size_type::FIXED;
					w->height_size = GUI::size_type::FIXED;
					w->size = { 260, 140 };
					w->pos = { 300, 200 };
					ui->add_child(w);
				};
			progress_row->add_child(window_button);

			// Edit text fields with the effects: a text box is an element too,
			// so the same flags apply (opt-in here; text boxes default to none).
			auto fields = add_row(30);
			int field_index = 0;
			for (const char* hint_text : { "Reveal + edge light", "Shine on hover", "All three" })
			{
				auto field = std::make_shared<edit_text>();
				field->docking = GUI::dock::LEFT;
				field->width_size = GUI::size_type::FIXED;
				field->size = { 180, 30 };
				field->margin = { 0, 0, 10, 0 };
				field->placeholder = hint_text;
				auto& light = field->add_effect<GUI::LightOverlay>();
				light.reveal = field_index != 1;
				light.border = field_index != 1;
				light.shine = field_index >= 1;
				light.radius = 3.0f;
				fields->add_child(field);
				field_index++;
			}

			docker->get_tabs()->add_page("Effects demo", page);
		};
}
