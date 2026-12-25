module GUI:StatusBar;
import :Renderer;


GUI::Elements::StatusBar::StatusBar()
{
    size = { 25, 25 };
    docking = Dock::Bottom;
    skin = Skin::get().default_status_bar;
}

void GUI::Elements::StatusBar::draw(Context& c)
{
    c.renderer->draw(c, skin.normal, get_render_bounds());
}

void GUI::Elements::StatusBar::add_child(Base::ptr obj)
{
    Base::add_child(obj);
    obj->docking = Dock::Left;
}
