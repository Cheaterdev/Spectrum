module GUI:EditText;

import windows;

import :Renderer;
import :MenuList;

namespace
{
	std::string utf16_to_utf8(std::wstring_view s)
	{
		if (s.empty()) return {};
		const int n = WideCharToMultiByte(std::to_underlying(CodePage::Utf8), 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
		std::string out(n, '\0');
		WideCharToMultiByte(std::to_underlying(CodePage::Utf8), 0, s.data(), (int)s.size(), out.data(), n, nullptr, nullptr);
		return out;
	}

	std::wstring utf8_to_utf16(std::string_view s)
	{
		if (s.empty()) return {};
		const int n = MultiByteToWideChar(std::to_underlying(CodePage::Utf8), 0, s.data(), (int)s.size(), nullptr, 0);
		std::wstring out(n, L'\0');
		MultiByteToWideChar(std::to_underlying(CodePage::Utf8), 0, s.data(), (int)s.size(), out.data(), n);
		return out;
	}

	double now_seconds()
	{
		using namespace std::chrono;
		return duration<double>(steady_clock::now().time_since_epoch()).count();
	}

	const Text::Style edit_style = { 16, Text::Weight::Light };
}

GUI::Elements::edit_text::edit_text() : edit_text(edit_style)
{
}

GUI::Elements::edit_text::edit_text(Text::Style style) : style(style), editor(style)
{
	clickable = true;
	auto& light = add_effect<LightOverlay>();
	light.focus = true;
	// White light vanishes on the light skin: tint the hover effects with the accent.
	light.reveal = true;
	light.border = true;
	light.light = float3(0.21f, 0.45f, 0.79f);
	light.radius = 3.0f;

	// Control characters never enter the text, whatever the user filter says;
	// a multiline field lets newlines and tabs through (typed or pasted). '\r'
	// from CRLF clipboard text is dropped: Skribidi treats it as a paragraph
	// break of its own.
	editor.filter = [this](char32_t ch)
		{
			const bool allowed = (ch >= 0x20 && ch != 0x7F) || (multiline && (ch == '\n' || ch == '\t'));
			return allowed && (!filter || filter(ch));
		};

	padding = { 5, 5, 5, 5 };

	// Text drags show a preview in the drag holder (generate_container) rather
	// than a live copy of the whole field.
	set_package("text");
	drag_n_drop_copy = false;

	// Hidden until sync_scroll_bars (multiline only) finds content that
	// doesn't fit. The bars live no longer than this element, so they can hold
	// a raw this.
	using scroll_type = scroll_bar::scroll_type;
	for (auto [bar, type] : { std::pair{ &vbar, scroll_type::VERTICAL }, std::pair{ &hbar, scroll_type::HORIZONTAL } })
	{
		*bar = std::make_shared<scroll_bar>(type);
		(*bar)->docking = type == scroll_type::VERTICAL ? dock::RIGHT : dock::BOTTOM;
		(*bar)->visible = false;
		(*bar)->on_move = [this, vertical = type == scroll_type::VERTICAL](float t)
			{
				std::lock_guard<std::mutex> guard(m);
				events.emplace_back(scrollbar_input{ vertical, t });
			};
		add_child(*bar);
	}
}

// Mouse positions arrive in window pixels, the same space as render bounds;
// the editor's origin is the text area (right of the gutter), shifted by the
// scroll position.
vec2 GUI::Elements::edit_text::to_editor(vec2 window_pos, float scale)
{
	const vec2 origin = vec2(get_render_bounds().pos) + vec2(padding->left + gutter_width, padding->top) * scale;
	return (window_pos - origin) / scale + scroll;
}

void GUI::Elements::edit_text::set_text(const std::string& t)
{
	std::lock_guard<std::mutex> guard(m);
	editor.set_text(t);
	text       = t;
	text_dirty = false;
}

std::string GUI::Elements::edit_text::get_text()
{
	std::lock_guard<std::mutex> guard(m);
	if (text_dirty)
	{
		text       = editor.get_text();
		text_dirty = false;
	}
	return text;
}

float GUI::Elements::edit_text::single_line_height()
{
	// The caret spans the line box (ascender to descender), which is what the
	// editor lays a line out in -- taller than the glyphs' own bounds.
	const float line = Text::Engine::get().caret("0", style, 0).height;
	return std::ceil(line) + padding->top + padding->bottom + 2;
}

void GUI::Elements::edit_text::set_diagnostics(std::vector<Text::Diagnostic> diagnostics)
{
	editor.set_diagnostics(std::move(diagnostics));
}

void GUI::Elements::edit_text::goto_line(uint32_t line, uint32_t column)
{
	std::lock_guard<std::mutex> guard(m);
	editor.set_caret(line, column);
	follow_caret = true;
}

void GUI::Elements::edit_text::on_key_action(key_action action, KeyCode key, key_mods mods)
{
	if (action != key_action::DOWN) return;
	std::lock_guard<std::mutex> guard(m);
	events.emplace_back(key_input{ key, mods });
}

void GUI::Elements::edit_text::on_char(char32_t ch)
{
	// Ctrl+letter arrives as a control character too; shortcuts are handled
	// from the key event instead.
	if (ch < 0x20 || ch == 0x7F || read_only) return;
	std::lock_guard<std::mutex> guard(m);
	events.emplace_back(ch);
}

bool GUI::Elements::edit_text::on_mouse_action(mouse_action action, mouse_button button, vec2 pos)
{
	std::lock_guard<std::mutex> guard(m);
	base::on_mouse_action(action, button, pos);

	if (button == mouse_button::RIGHT && action == mouse_action::UP)
		open_context_menu(pos);

	if (button == mouse_button::LEFT)
	{
		using Kind = mouse_input::Kind;
		const bool was_selecting = mouse_selecting;
		mouse_selecting = action == mouse_action::DOWN;

		if (action == mouse_action::DOWN)
		{
			drag_candidate = editor.selection_contains(to_editor(pos, result_scale));
			drag_started   = false;

			// Drag-selecting keeps the mouse: moves beyond the field still
			// arrive, to auto-scroll and extend the selection past its edge.
			if (!drag_candidate)
				set_movable(true);

			last_mouse_pos = pos;

			mouse_input down{ Kind::Down, pos, now_seconds() };
			down.in_selection = drag_candidate;
			events.emplace_back(down);
		}
		else if (was_selecting)
		{
			mouse_input up{ action == mouse_action::UP ? Kind::Up : Kind::Cancel, pos };
			up.after_drag = drag_started;
			events.emplace_back(up);
			drag_candidate = false;
			set_movable(false);
		}
	}

	focus();
	return true;
}

bool GUI::Elements::edit_text::on_mouse_move(vec2 pos)
{
	std::lock_guard<std::mutex> guard(m);
	// A press held for drag-and-drop doesn't extend the selection.
	if (mouse_selecting && !drag_candidate)
		events.emplace_back(mouse_input{ mouse_input::Kind::Drag, pos });
	last_mouse_pos = pos;

	// The tooltip manager shows whatever this holds while hovered.
	tooltip = editor.diagnostic_at(to_editor(pos, result_scale));
	return base::on_mouse_move(pos);
}

bool GUI::Elements::edit_text::on_wheel(mouse_wheel type, float value, vec2 pos)
{
	// Single-line fields leave the wheel to whatever scrolls around them
	// (e.g. the Properties panel).
	if (!multiline || type != mouse_wheel::VERTICAL) return false;

	std::lock_guard<std::mutex> guard(m);
	events.emplace_back(wheel_input{ value });
	return true;
}

bool GUI::Elements::edit_text::need_drag_drop()
{
	std::lock_guard<std::mutex> guard(m);
	return drag_candidate && !read_only;
}

void GUI::Elements::edit_text::on_drag_start()
{
	std::lock_guard<std::mutex> guard(m);
	drag_started = true;
}

// UI thread, at drag start: a faded copy of the dragged text follows the cursor.
void GUI::Elements::edit_text::generate_container(base::ptr holder)
{
	auto preview = std::make_shared<label>();
	preview->text  = editor.get_selected_text();
	preview->color = float4(text_color.x, text_color.y, text_color.z, 0.6f);
	holder->add_child(preview);
}

bool GUI::Elements::edit_text::can_accept(drag_n_drop_package::ptr package)
{
	if (!package || read_only) return false;
	if (package->name == "text") return true;

	// Anything the image hook can turn into a texture becomes a block image.
	Image image;
	return multiline && accept_images && image_from_package && image_from_package(package, image);
}

void GUI::Elements::edit_text::on_drop_move(drag_n_drop_package::ptr package, vec2 pos)
{
	std::lock_guard<std::mutex> guard(m);
	drop_hover = true;
	drop_pos   = pos;
	cursor     = cursor_style::ALL;
}

void GUI::Elements::edit_text::on_drop_leave(drag_n_drop_package::ptr package)
{
	std::lock_guard<std::mutex> guard(m);
	drop_hover = false;
	cursor     = cursor_style::BEAM;
}

bool GUI::Elements::edit_text::on_drop(drag_n_drop_package::ptr package, vec2 pos)
{
	Image image;
	if (package->name != "text" && multiline && accept_images && image_from_package && image_from_package(package, image))
	{
		std::lock_guard<std::mutex> guard(m);
		const uint32_t id = next_image_id++;
		inserted_images[id] = std::move(image);
		events.emplace_back(image_input{ pos, id });
		drop_hover = false;
		cursor     = cursor_style::BEAM;
		return true;
	}

	auto source = std::dynamic_pointer_cast<edit_text>(package->element.lock());
	if (!source) return false;

	// Mouse events carry no modifiers, and this runs on the UI thread rather
	// than the window thread GetKeyState() tracks.
	const bool copy = is_key_down(KeyCode::Control);

	std::lock_guard<std::mutex> guard(m);
	events.emplace_back(drop_input{ pos, source, copy });
	drop_hover = false;
	cursor     = cursor_style::BEAM;
	return true;
}

// Runs on the UI thread from on_mouse_action, with m held. Items don't edit
// directly: they queue the same key events their shortcuts produce, so edits
// still happen on the tree-walk thread through process_key.
void GUI::Elements::edit_text::open_context_menu(vec2 pos)
{
	user_ui->close_menus();

	auto menu = std::make_shared<menu_list>();
	w_ptr<edit_text> weak = get_ptr<edit_text>();

	auto add = [&](const char* name, KeyCode key, bool ctrl)
		{
			menu->add_item(name)->on_click = [weak, key, ctrl](menu_list_element::ptr)
				{
					if (auto self = weak.lock())
					{
						std::lock_guard<std::mutex> guard(self->m);
						key_mods mods;
						mods.ctrl = ctrl;
						self->events.emplace_back(key_input{ key, mods });
					}
				};
		};

	const bool selection = editor.has_selection();

	if (!read_only && editor.can_undo()) add("Undo", KeyCode('Z'), true);
	if (!read_only && editor.can_redo()) add("Redo", KeyCode('Y'), true);
	if (!read_only && selection)         add("Cut", KeyCode('X'), true);
	if (selection)                       add("Copy", KeyCode('C'), true);
	if (!read_only)                      add("Paste", KeyCode('V'), true);
	if (!read_only && selection)         add("Delete", KeyCode::Delete, false);
	add("Select All", KeyCode('A'), true);

	if (selection && formatting && !read_only)
	{
		add("Bold", KeyCode('B'), true);
		add("Italic", KeyCode('I'), true);

		auto colors = menu->add_item("Color")->get_menu();
		auto add_color = [&](const char* name, std::optional<float4> color)
			{
				colors->add_item(name)->on_click = [weak, color](menu_list_element::ptr)
					{
						if (auto self = weak.lock())
						{
							std::lock_guard<std::mutex> guard(self->m);
							self->events.emplace_back(color_input{ color });
						}
					};
			};

		add_color("Red",     float4(200, 30, 30, 255) / 255.0f);
		add_color("Green",   float4(30, 150, 50, 255) / 255.0f);
		add_color("Blue",    float4(30, 80, 220, 255) / 255.0f);
		add_color("Orange",  float4(230, 120, 0, 255) / 255.0f);
		add_color("Default", std::nullopt);
	}

	menu->pos = pos;
	menu->self_open(user_ui);
}

void GUI::Elements::edit_text::copy_selection()
{
	if (!editor.has_selection() || !user_ui || !user_ui->set_clipboard) return;
	user_ui->set_clipboard(utf8_to_utf16(editor.get_selected_text()));
}

void GUI::Elements::edit_text::process_key(KeyCode key, key_mods mods)
{
	// AltGr arrives as Ctrl+Alt and produces printable WM_CHARs on many layouts,
	// so it must not be taken for a Ctrl shortcut.
	const bool ctrl  = mods.ctrl && !mods.alt;
	const bool shift = mods.shift;

	using Key = Text::Editor::Key;
	switch (key)
	{
	case KeyCode::Left:   editor.key(Key::Left, shift, ctrl); return;
	case KeyCode::Right:  editor.key(Key::Right, shift, ctrl); return;
	case KeyCode::Up:     editor.key(Key::Up, shift, ctrl); return;
	case KeyCode::Down:   editor.key(Key::Down, shift, ctrl); return;
	case KeyCode::Home:   editor.key(Key::Home, shift, ctrl); return;
	case KeyCode::End:    editor.key(Key::End, shift, ctrl); return;
	case KeyCode::Back:   if (!read_only) editor.key(Key::Backspace, shift, ctrl); return;
	case KeyCode::Delete: if (!read_only) editor.key(Key::Delete, shift, ctrl); return;

	case KeyCode::Return:
		if (multiline && !read_only) editor.key(Key::Enter, shift, ctrl);
		return;

	case KeyCode::Tab:
		// Tab arrives only as a key: on_char drops control characters.
		if (multiline && !ctrl && !read_only) editor.insert(U'\t');
		return;
	}

	if (!ctrl) return;

	switch (key)
	{
	case KeyCode('A'):
		editor.select_all();
		break;

	case KeyCode('B'):
		if (formatting && !read_only) editor.toggle_bold();
		break;

	case KeyCode('I'):
		if (formatting && !read_only) editor.toggle_italic();
		break;

	case KeyCode('C'):
		copy_selection();
		break;

	case KeyCode('X'):
		copy_selection();
		if (!read_only) editor.delete_selection();
		break;

	case KeyCode('V'):
		if (!read_only && user_ui && user_ui->get_clipboard)
			editor.insert(utf16_to_utf8(user_ui->get_clipboard()));
		break;

	case KeyCode('Z'):
		if (read_only) break;
		if (shift) editor.redo(); else editor.undo();
		break;

	case KeyCode('Y'):
		if (!read_only) editor.redo();
		break;
	}
}

// The text area in window pixels, without the scroll offset: mouse input
// arrives in that space, and draw_color adds the offset itself. Everything
// laid out by the editor lives here; the gutter is to its left.
rect GUI::Elements::edit_text::content_rect(Context& c)
{
	rect r = get_render_bounds();
	r.x += (padding->left + gutter_width) * c.scale;
	r.y += padding->top * c.scale;
	r.w -= (padding->left + gutter_width + padding->right) * c.scale;
	r.h -= (padding->top + padding->bottom) * c.scale;

	// Visible scroll bars are docked inside the padding and take their strips.
	if (vbar->visible.get()) r.w -= vbar->get_render_bounds().w;
	if (hbar->visible.get()) r.h -= hbar->get_render_bounds().h;
	return r;
}

// The strip left of the text area holding line numbers (same height).
rect GUI::Elements::edit_text::gutter_rect(Context& c)
{
	rect r = content_rect(c);
	r.x -= gutter_width * c.scale;
	r.w  = gutter_width * c.scale;
	return r;
}

// Bar properties belong to the UI thread, and this runs on the tree walk:
// hand the numbers over, only when they changed.
void GUI::Elements::edit_text::sync_scroll_bars(vec2 view, vec2 content)
{
	if (view == synced_view && content == synced_content && scroll == synced_scroll)
		return;

	synced_view    = view;
	synced_content = content;
	synced_scroll  = scroll;

	run_on_ui([v = vbar, h = hbar, view, content, scroll = scroll]()
		{
			v->set_sizes(view.y, content.y, -scroll.y);
			h->set_sizes(view.x, content.x, -scroll.x);
		});
}

void GUI::Elements::edit_text::process_events(Context& c)
{
	for (auto& e : events)
	{
		// Keys, drops and edits move the caret or the text under it, and the
		// view should follow. The wheel must not snap back to the caret, and
		// mouse input leaves the caret under the pointer, already on screen:
		// following it would undo a wheel scroll made mid-drag, or on release
		// jump to whichever end of the selection Skribidi calls the caret.
		// drag_select_scroll handles scrolling during a drag.
		if (auto w = std::get_if<wheel_input>(&e))
		{
			const float line = caret.height > 0 ? caret.height : style.size * 1.3f;
			scroll.y -= w->notches * line * 3;
			continue;
		}
		auto ms = std::get_if<mouse_input>(&e);
		if (!ms)
			follow_caret = true;

		if (auto k = std::get_if<key_input>(&e))
			process_key(k->key, k->mods);
		else if (ms)
			process_mouse(*ms, to_editor(ms->pos, c.scale));
		else if (auto d = std::get_if<drop_input>(&e))
			process_drop(*d, to_editor(d->pos, c.scale));
		else if (auto col = std::get_if<color_input>(&e))
		{
			if (col->color) editor.set_color(*col->color);
			else            editor.clear_color();
		}
		else if (auto img = std::get_if<image_input>(&e))
		{
			// Natural size, capped in height and to the view's width.
			const auto found = inserted_images.find(img->id);
			if (found == inserted_images.end() || found->second.size.x <= 0 || found->second.size.y <= 0)
				continue;

			const vec2  size   = found->second.size;
			const rect  box    = content_rect(c);
			const float max_w  = std::max(16.0f, box.w / c.scale - 8);
			float height = std::min(size.y, 240.0f);
			if (size.x * height / size.y > max_w)
				height = max_w * size.y / size.x;

			editor.insert_image(to_editor(img->pos, c.scale), img->id, height);
		}
		else if (auto bar = std::get_if<scrollbar_input>(&e))
		{
			// Same mapping as scroll_container: t spans the scrollable range.
			const rect content = content_rect(c);
			const vec2 view  = vec2(content.w, content.h) / c.scale;
			const vec2 range = vec2::max(vec2(0, 0), editor.content_size() + vec2(4, 0) - view);
			if (bar->vertical) scroll.y = bar->t * range.y;
			else               scroll.x = bar->t * range.x;
			follow_caret = false;   // dragging the thumb must not snap back to the caret
		}
		else
			editor.insert(std::get<char32_t>(e));
	}
	events.clear();
}

// Keeps the caret in view after edits and caret moves, and keeps the view
// inside the content (which may have shrunk). Logical units.
void GUI::Elements::edit_text::update_scroll(vec2 view)
{
	if (follow_caret)
	{
		const float top    = caret.center.y - caret.height / 2;
		const float bottom = caret.center.y + caret.height / 2;
		const float x      = caret.center.x;
		const float margin = 2;

		if (x < scroll.x + margin)               scroll.x = x - margin;
		else if (x > scroll.x + view.x - margin) scroll.x = x - view.x + margin;

		if (top < scroll.y)                 scroll.y = top;
		else if (bottom > scroll.y + view.y) scroll.y = bottom - view.y;

		follow_caret = false;
	}

	// The caret may sit just past the last glyph, hence the extra width.
	const vec2 content = editor.content_size() + vec2(4, 0);
	scroll.x = std::clamp(scroll.x, 0.0f, std::max(0.0f, content.x - view.x));
	scroll.y = std::clamp(scroll.y, 0.0f, std::max(0.0f, content.y - view.y));
}

// While drag-selecting: a pointer held beyond the text area scrolls toward it,
// faster the further out it is, and whenever the view moved (that or the
// wheel) the selection is extended to what is now under the pointer -- which
// may not have moved at all, so no Drag event would do it.
void GUI::Elements::edit_text::drag_select_scroll(Context& c, rect content, vec2 view, vec2 scroll_before)
{
	if (!mouse_selecting || drag_candidate)
		return;

	const float dt = std::min(c.delta_time, 0.1f);
	auto speed = [&](float outside) { return (outside / c.scale * 10 + 100) * dt; };

	const vec2 p  = last_mouse_pos;
	const vec2 lt = vec2(content.pos);
	const vec2 rb = lt + vec2(content.size);
	if (multiline)
	{
		if (p.y < lt.y)      scroll.y -= speed(lt.y - p.y);
		else if (p.y > rb.y) scroll.y += speed(p.y - rb.y);
	}
	if (p.x < lt.x)      scroll.x -= speed(lt.x - p.x);
	else if (p.x > rb.x) scroll.x += speed(p.x - rb.x);

	// Clamped before the pointer is mapped through it. Not update_scroll():
	// its caret-follow would act on the caret from before this frame's input.
	const vec2 extent = editor.content_size() + vec2(4, 0);
	scroll.x = std::clamp(scroll.x, 0.0f, std::max(0.0f, extent.x - view.x));
	scroll.y = std::clamp(scroll.y, 0.0f, std::max(0.0f, extent.y - view.y));

	if (scroll.x != scroll_before.x || scroll.y != scroll_before.y)
		editor.mouse_drag(to_editor(p, c.scale));
}

void GUI::Elements::edit_text::process_mouse(const mouse_input& e, vec2 pos)
{
	using Kind = mouse_input::Kind;

	switch (e.kind)
	{
	case Kind::Down:
		press_held = e.in_selection;
		press_pos  = pos;
		press_time = e.time;
		if (!press_held)
			editor.mouse_click(pos, false, e.time);
		break;

	case Kind::Drag:
		editor.mouse_drag(pos);
		break;

	case Kind::Up:
		// Released without a drag-and-drop: replayed with its original time,
		// so it still counts toward a double-click with the next press.
		if (press_held && !e.after_drag)
			editor.mouse_click(press_pos, false, press_time);
		press_held = false;
		break;

	case Kind::Cancel:
		press_held = false;
		break;
	}
}

// Tree-walk thread, like every other editor mutation. The source field is
// touched from here too, which is safe because both run on this one thread.
void GUI::Elements::edit_text::process_drop(const drop_input& e, vec2 pos)
{
	auto source = e.source.lock();
	if (!source) return;

	if (source.get() == this)
	{
		editor.move_selection(pos, e.copy);
		return;
	}

	const std::string dropped = source->editor.get_selected_text();
	if (dropped.empty()) return;

	editor.drop_text(pos, dropped);
	if (!e.copy)
		source->editor.delete_selection();
}

void GUI::Elements::edit_text::on_pre_render(Context& c)
{
	PROFILE(L"edit_text_build");

	bool        changed = false;
	std::string changed_text;
	{
		std::lock_guard<std::mutex> guard(m);
		const vec2 scroll_before = scroll;
		{
			PROFILE(L"edit_text_input");
			process_events(c);
		}

		// Serializing the whole document is O(size): done per edit only when
		// someone listens, otherwise on demand in get_text().
		if (editor.take_changed())
		{
			if (on_change.has_handlers())
			{
				text         = editor.get_text();
				text_dirty   = false;
				changed      = true;
				changed_text = text;
			}
			else
				text_dirty = true;
		}

		const bool focused = is_focused();

		// Wide enough for the largest number (at least two digits, so it doesn't
		// jump at line 10), plus a gap on each side. Before the scroll update:
		// the gutter narrows the text area.
		float gap = 0;
		if (multiline && line_numbers)
		{
			const int   digits = std::max(2, int(std::to_string(editor.line_count()).size()));
			const float digit  = Text::Engine::get().measure("0", style).x;
			gap          = style.size * 0.6f;
			gutter_width = digits * digit + 2 * gap;
		}
		else
			gutter_width = 0;

		// Scroll first, then build only what is (about to be) on screen; half a
		// view of margin either side absorbs fast scrolling.
		const rect content = content_rect(c);
		const vec2 view    = vec2(content.w, content.h) / c.scale;
		drag_select_scroll(c, content, view, scroll_before);
		const Text::Caret prev_caret = caret;
		caret = editor.caret();

		// Blink like a native field: solid right after focus or any caret move/edit, so
		// the caret never vanishes while typing or arrowing, then on/off at a steady rate.
		constexpr float blink_period = 1.06f;
		const bool moved = caret.center.x != prev_caret.center.x || caret.center.y != prev_caret.center.y
		                || caret.height != prev_caret.height;
		if (!focused || !was_focused || moved)
			caret_blink_time = 0.0f;
		else
			caret_blink_time = std::fmod(caret_blink_time + c.delta_time, blink_period);
		was_focused   = focused;
		caret_visible = focused && caret_blink_time < blink_period * 0.5f;
		update_scroll(view);
		if (multiline)
			sync_scroll_bars(view, editor.content_size() + vec2(4, 0));

		const float visible_top    = scroll.y - view.y * 0.5f;
		const float visible_bottom = scroll.y + view.y * 1.5f;

		// Only what is on screen: every rect is a draw call.
		selection = editor.selection_rects(scroll.y, scroll.y + view.y);

		// Handed over only once set: an editor without one skips the per-line
		// syntax bookkeeping entirely (single-line fields never have one).
		if (highlighter && !editor.highlighter)
			editor.highlighter = highlighter;

		showing_placeholder = !placeholder.empty() && editor.is_empty();
		if (showing_placeholder)
		{
			Text::Style s = style;
			s.size *= c.scale;
			Text::Engine::get().build(placeholder, s, layout);
		}
		else
			editor.build(c.scale, layout, visible_top, visible_bottom);

		image_boxes = editor.images();

		if (gutter_width > 0)
			editor.build_line_numbers(c.scale, -gap, gutter_layout, visible_top, visible_bottom);
		else
			gutter_layout.quads.clear();

		if (drop_hover)
			drop_caret = editor.caret_at(to_editor(drop_pos, c.scale));
	}

	if (Text::Engine::get().has_pending_upload())
		user_ui->pre_draw_infos.emplace_back(this);

	// Outside the lock: handlers commonly write back through set_text().
	if (changed)
		on_change(changed_text);
}

void GUI::Elements::edit_text::pre_draw(HAL::CommandList::ptr list)
{
	Text::Engine::get().upload(list);
}

void GUI::Elements::edit_text::draw(Context& c)
{
	c.renderer->draw(c, Skin::get().DefaultEditBox.Normal, get_render_bounds());

	std::lock_guard<std::mutex> guard(m);

	const rect content = content_rect(c);
	rect on_screen = content;
	on_screen.x += c.offset.x;
	on_screen.y += c.offset.y;

	// Scrolled content must not spill over the padding; draw_color clips to
	// ui_clipping, so narrow it to the content box for these draws.
	const sizer orig_clip = c.ui_clipping;
	c.ui_clipping = intersect(orig_clip, math::convert(on_screen));

	// Editor space to window pixels (draw_color adds c.offset itself).
	const vec2 origin = content.pos - scroll * c.scale;
	for (auto& s : selection)
	{
		rect r;
		r.pos  = origin + vec2(s.x, s.y) * c.scale;
		r.size = vec2(s.z - s.x, s.w - s.y) * c.scale;
		c.renderer->draw_color(c, selection_color, r);
	}

	// Block images, under the text like the selection. Width from the
	// image's aspect: the editor only reserved the height.
	for (auto& box : image_boxes)
	{
		const auto found = inserted_images.find(box.id);
		if (found == inserted_images.end() || found->second.size.y <= 0)
			continue;

		const vec2 size = found->second.size;
		rect r;
		r.pos  = origin + box.pos * c.scale;
		r.size = vec2(size.x * box.height / size.y, box.height) * c.scale;

		GUI::Texture texture;
		texture = found->second.view;
		c.renderer->draw(c, texture, r);
	}

	c.ui_clipping = orig_clip;
}

// After draw: the text goes over the selection highlight, the caret over the text.
void GUI::Elements::edit_text::draw_after(Context& c)
{
	std::lock_guard<std::mutex> guard(m);

	const rect content = content_rect(c);
	rect on_screen = content;
	on_screen.x += c.offset.x;
	on_screen.y += c.offset.y;

	const sizer clip = intersect(c.ui_clipping, math::convert(on_screen));
	if (clip.left >= clip.right || clip.top >= clip.bottom)
		return;

	const vec2 origin = content.pos - scroll * c.scale;

	// Text is issued directly, not through the batched NinePatch path, so
	// anything queued ahead of it must reach the list first.
	c.renderer->flush(c);
	Text::Engine::get().draw(c.command_list, layout, origin + c.offset,
		showing_placeholder ? placeholder_color : text_color, clip, c.window_size);

	// While dragging a selection the caret shows where it would drop.
	const Text::Caret& shown = drop_hover ? drop_caret : caret;
	if (caret_visible || drop_hover)
	{
		const sizer orig_clip = c.ui_clipping;
		c.ui_clipping = clip;

		rect r;
		r.pos  = origin + (shown.center - vec2(1, shown.height / 2)) * c.scale;
		r.size = vec2(2, shown.height) * c.scale;
		c.renderer->draw_color(c, caret_color, r);

		c.ui_clipping = orig_clip;
	}

	if (gutter_width > 0)
	{
		const rect gutter = gutter_rect(c);
		rect gutter_on_screen = gutter;
		gutter_on_screen.x += c.offset.x;
		gutter_on_screen.y += c.offset.y;
		const sizer gutter_clip = intersect(c.ui_clipping, math::convert(gutter_on_screen));

		if (gutter_clip.left < gutter_clip.right && gutter_clip.top < gutter_clip.bottom)
		{
			c.renderer->draw_color(c, gutter_color, gutter);

			// Numbers sit left of the text origin (negative x): they follow the
			// vertical scroll only.
			const vec2 numbers_origin = vec2(content.pos.x, content.pos.y - scroll.y * c.scale);
			c.renderer->flush(c);
			Text::Engine::get().draw(c.command_list, gutter_layout, numbers_origin + c.offset,
				line_number_color, gutter_clip, c.window_size);
		}
	}
}

void GUI::Elements::edit_text::on_mouse_enter(vec2 pos)
{
	cursor = cursor_style::BEAM;
}

void GUI::Elements::edit_text::on_mouse_leave(vec2 pos)
{
	cursor = cursor_style::ARROW;
}
