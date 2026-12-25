module GUI:ComboBox;
import :MenuList;
import :Renderer;


import windows;

namespace
{
    // The dropdown's filter field. Counts as part of the menu, or the press
    // that focuses it would close the dropdown (UserInterface closes menus
    // on any press outside a menu component).
    class ComboSearch : public GUI::Elements::EditText
    {
    public:
        std::function<void()> on_enter;
        std::function<void()> on_escape;

        bool is_menu_component() override { return true; }

        void on_key_action(KeyAction action, KeyCode key, KeyMods mods) override
        {
            if (action == KeyAction::Down && key == KeyCode::Return && on_enter)  { on_enter();  return; }
            if (action == KeyAction::Down && key == KeyCode::Escape && on_escape) { on_escape(); return; }
            EditText::on_key_action(action, key, mods);
        }
    };

    bool contains_ignore_case(std::string_view haystack, std::string_view needle)
    {
        auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; };
        return std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                           [&](char a, char b) { return lower(a) == lower(b); }) != haystack.end();
    }
}

void GUI::Elements::ComboBox::set_searchable(bool value)
{
    if (value == is_searchable())
        return;

    if (!value)
    {
        search->remove_from_parent();
        search = nullptr;
        apply_filter({});
        return;
    }

    auto field = std::make_shared<ComboSearch>();
    field->placeholder = "Search...";
    field->docking     = Dock::Top;
    field->width_size  = SizeType::MatchParentChildren;
    field->height_size = SizeType::Fixed;
    field->size        = { 0, field->single_line_height() };
    field->on_enter    = [this]() { select_first_match(); };
    field->on_escape   = [this]() { close_menus(); };
    // Fired from the tree walk; visibility changes relayout, so they go to
    // the UI thread.
    field->on_change = [this](const std::string& text)
        {
            run_on_ui([this, text]() { apply_filter(text); });
        };

    search = field;
    menu->contents->add_child(search);
}

void GUI::Elements::ComboBox::apply_filter(const std::string& text)
{
    for (auto& item : items)
        item->visible = text.empty() || contains_ignore_case(item->text, text);
}

void GUI::Elements::ComboBox::select_first_match()
{
    for (auto& item : items)
        if (item->visible.get())
        {
            item->select();
            close_menus();
            return;
        }
}

bool GUI::Elements::ComboBox::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
{
    Button::on_mouse_action(action, button, pos);

    if (action == MouseAction::Up)
    { 
            menu->pos = vec2(render_bounds->pos) + vec2(0, render_bounds->h);
            menu->size = { render_bounds->size.x, menu->size->y };
            menu->make_fixed_width();
            menu->docking = Dock::None;
            menu->width_size = SizeType::Fixed;

            // Fades in, or comes back if the press that reached this click
            // closed it a moment ago and it is still fading out.
            menu->self_open(user_ui);

            if (search)
            {
                search->set_text("");
                apply_filter({});
                search->focus();
            }
    }

    return true;
}
void GUI::Elements::ComboBox::draw(Context& c)
{
    GUI::Texture t = is_pressed() ? skin.pressed : is_hovered() ? skin.hover : skin.normal;
    t.mul_color.w *= control_opacity(c);
    c.renderer->draw(c, t, get_render_bounds());
}


void GUI::Elements::ComboBox::close_menus()
{
    // Before the menu leaves the tree: a detached field can't unfocus, and
    // would keep taking keys while hidden.
    if (search)
        search->unfocus();

    Base::close_menus();

    // Fades out, then leaves the tree (immediately when fades are off).
    menu->self_close();
}

GUI::Elements::ComboBox::ComboBox()
{
    size = { 25, 25 };
    height_size = SizeType::Fixed;
    menu.reset(new MenuList());
    menu->draw_icon = false;
    padding = { 5, 2, 30, 2  };
    skin = Skin::get().default_combo_box;

  //  menu->clamp_to_parent = true;
    /*add_item("item 1");
    add_item("item 2");
    add_item("item 3");*/
}

GUI::Elements::ComboElement::ComboElement(bool on_strip) : MenuListElement(on_strip)
{
}

void GUI::Elements::ComboElement::select()
{
    if (on_click) on_click(get_ptr<MenuListElement>());
}

void GUI::Elements::ComboBox::remove_items()
{
    menu->remove_all();
    items.clear();

    // remove_all took the search field too; it has to stay first.
    if (search)
        menu->contents->add_child(search);
}

bool GUI::Elements::ComboBox::is_menu_open()
{
    return menu->get_parent() != nullptr;
}

GUI::Elements::ComboElement::ptr GUI::Elements::ComboBox::add_item(std::string str)
{
    ComboElement::ptr elem = menu->add_item<ComboElement>(str);
    elem->on_click = [this](MenuListElement::ptr elem)
        {
            if (search) search->unfocus();
            get_label()->text = elem->text;
            static_cast<ComboElement*>(elem.get())->on_select();
        };
    items.push_back(elem);
    return elem;
}