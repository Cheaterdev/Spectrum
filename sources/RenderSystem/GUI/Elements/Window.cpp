module GUI:Window;
import :Renderer;


void GUI::Elements::Window::set_title(std::string title)
{
	label_text->text = title;
}

void GUI::Elements::Window::draw(Context& c)
{
	// skin->draw(this, c);
	// The skin's frame and title bar are opaque, which hid the blur everywhere
	// but the content area; translucent while blurring so the whole window is glass.
	GUI::Texture t = skin.active;
	if (backdrop_active(c))
		t.mul_color.w *= 0.6f;
	c.renderer->draw(c, t, get_render_bounds());
	label_text->color = pressed ? float4(200, 200, 200, 255) / 255.0f : float4(1, 1, 1, 1);
}

GUI::Elements::Window::Window() : GUI::Elements::Resizable()
{
	margin = { 20, 20, 20, 20 };
	fade_on_add = true;
	add_effect<BackdropBlur>();
	add_effect<Shadow>();
	add_effect<LightOverlay>().inner = true;
	clickable = false;
	clip_child = true;
	label_text.reset(new Label());
	label_text->text = "This is a window";
	label_text->magnet_text = FW1_LEFT | FW1_VCENTER | FW1_NOWORDWRAP;
	label_text->docking = Dock::Fill;
	title_bar.reset(new Dragger());
	title_bar->size = vec2(0, 25);
	title_bar->docking = Dock::Top;
	//holder.reset(this);
	title_bar->target = this;
	title_bar->draw_color = false;   // the window skin draws the title bar
	Base::add_child(title_bar);
	title_bar->padding = { 5, 0, 0, 5 };
	minimal_size = { 50, 50 };
	close_button.reset(new Button());
	close_button->size = { 25, 25 };
	close_button->padding = { 0, 0, 0, 0 };
	close_button->background_style = Button::ViewStyle::Flat;
	close_button->set_icon("close");
	close_button->padding = { 5, 5, 5, 5 };
	close_button->docking = Dock::Right;
	close_button->on_click = [this](Button::ptr)
	{
		close();
	};
	title_bar->add_child(close_button);
	title_bar->add_child(label_text);
	contents.reset(new Base());
	contents->docking = Dock::Fill;
	contents->padding = { 0, 5, 0, 0 };
	Base::add_child(contents);
	skin = Skin::get().default_window;
}

bool GUI::Elements::Window::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
{
	Base::on_mouse_action(action, button, pos);
	label_text->pos = pressed ? vec2(1, 1) : vec2(0, 0);
	return true;
}

void GUI::Elements::Window::on_bounds_changed(const rect& r)
{
	Base::on_bounds_changed(r);
	//label_text->size = vec2(label_text->size->x,80);
}

void GUI::Elements::Window::add_child(Base::ptr obj)
{
	contents->add_child(obj);
}

void GUI::Elements::Window::remove_child(Base::ptr obj)
{
	contents->remove_child(obj);
}

void GUI::Elements::Window::on_touch()
{
	if (is_fade_closing())
		return;

	Resizable::on_touch();
	to_front();
}




