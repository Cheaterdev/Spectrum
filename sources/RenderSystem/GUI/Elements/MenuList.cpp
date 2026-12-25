module GUI:MenuList;
import :Renderer;



void GUI::Elements::MenuList::draw(Context& c)
{
    // The blurred backdrop (drawn by draw_before) replaces the skinned
    // container; without a target the container stays.
    if (backdrop_active(c))
        return;

    c.renderer->draw_container(get_ptr(), c);
}

GUI::Elements::MenuList::MenuList(bool vertical)
{
    this->vertical = vertical;
    // Popups blur what is behind them and sit slightly recessed; the menu strip is a flat bar.
    if (vertical)
    {
        add_effect<BackdropBlur>();
        add_effect<Shadow>();
        auto& light = add_effect<LightOverlay>();
        light.inner = true;
        light.radius = 0.0f;
    }
    padding = { 1, 1, 1, 1 };
    docking = GUI::Dock::None;
    if (!vertical)
    {
        docking = Dock::Top;
        size = { 25, 25 };
    }
    else
    {

       // max_size = { 0, 300 };
        width_size = SizeType::MatchChildren;
        // Height is NOT MATCH_CHILDREN here: it's driven by auto_size (below),
        // which reads contents->scaled_size directly. filled->clamp_to_parent
        // clamps filled's height to *this* element's (possibly window-clamped,
        // see clamp_to_parent below) bounds, so filled's height can't also be
        // the source MenuList derives its own height from -- that'd be
        // circular (filled clamped to MenuList, MenuList sized from filled)
        // and get stuck at whatever tiny size happened to seed the loop.
        contents->width_size = SizeType::MatchChildren;
        contents->height_size = SizeType::MatchChildren;

        filled->width_size = SizeType::MatchChildren;
        filled->height_size = SizeType::MatchChildren;
          filled->docking= Dock::None;
        filled->clamp_to_parent = ParentClamp::Height;
        auto_size = true;

        filled->x_type = PosXType::Left;
        if (hor) Base::remove_child(hor);
       // filled->docking = GUI::Dock::Top;
      //  contents->docking = GUI::Dock::None;
    }
	
    clamp_to_parent = ParentClamp::All;
    // size = { padding->left + padding->right, padding->top + padding->bottom };
}

void GUI::Elements::MenuList::close_menus()
{
    if (vertical)self_close();
}

bool GUI::Elements::MenuList::need_open_on_hover()
{
    return true;
}

void GUI::Elements::MenuList::make_fixed_width()
{
    width_size = SizeType::MatchChildren;
    // See the vertical-menu constructor for why height isn't MATCH_CHILDREN here.
    contents->width_size = SizeType::MatchParentChildren;
    contents->height_size = SizeType::MatchChildren;

    filled->width_size = SizeType::MatchParentChildren;
    filled->height_size = SizeType::MatchChildren;

    filled->clamp_to_parent = ParentClamp::Height;
    auto_size = true;
    filled->docking = Dock::None;
    filled->x_type = PosXType::Left;
    if (hor) Base::remove_child(hor);
}

bool GUI::Elements::MenuList::is_menu_component()
{
    return true;
}

bool GUI::Elements::MenuList::is_menu_open()
{
    for (auto c : elements)
    {
        if (c->is_menu_open())
            return true;
    }

    return false;
}

bool GUI::Elements::MenuList::is_self_open()
{
    return get_parent() != nullptr;
}

void GUI::Elements::MenuList::self_open(UserInterface* ui)
{
    // Closed a moment ago and still fading out: bring the same popup back
    // instead of adding it a second time.
    if (get_parent())
    {
        cancel_close();
        return;
    }

    ui->add_child(get_ptr());

    // Every popup (submenus, context menus, dropdowns) fades in as one group:
    // the blur, the shadow and the items together.
    layer_opacity = 0.0f;
    fade_to(1.0f, ui->fade_in_duration);
}

void GUI::Elements::MenuList::self_close()
{
    // Without fades (or a tree to draw it in) the popup just goes.
    if (!user_ui || !user_ui->fade_enabled || !get_parent())
    {
        remove_from_parent();
        return;
    }

    if (fading_out)
        return;

    fading_out = true;
    fade_to(0.0f, user_ui->fade_out_duration);

    // fade_to dropped any earlier callback; set ours after it.
    on_fade_end = [self = get_ptr<MenuList>()]()
    {
        self->fading_out = false;
        self->remove_from_parent();
        self->layer_opacity = 1.0f;
    };
}

void GUI::Elements::MenuList::cancel_close()
{
    fading_out = false;
    fade_to(1.0f, user_ui ? float(user_ui->fade_in_duration) : 0.1f);
}

GUI::Elements::MenuListElement::ptr GUI::Elements::MenuList::add_command(Command::ptr cmd)
{
    if (!cmd)
        return nullptr;

    auto item = add_item(cmd->get_title());
    item->on_click = [cmd](MenuListElement::ptr) { cmd->execute(); };
    return item;
}

void GUI::Elements::MenuList::remove_all()
{
    contents->remove_all();
    elements.clear();

    if (!vertical)
    {
        docking = Dock::Top;
        size = { 25, 25 };
    }

    else
        size = { padding->left + padding->right, padding->top + padding->bottom };
}

GUI::Elements::MenuListElement::MenuListElement(bool on_strip)
{
    auto& light = add_effect<LightOverlay>();
    light.reveal = true;
    light.border = true;
    light.ripple = true;
    light.radius = 0.0f;
    this->on_strip = on_strip;
}

GUI::Elements::MenuStrip::MenuStrip() : MenuList(false)
{
    draw_icon = false;
}

bool GUI::Elements::MenuStrip::need_open_on_hover()
{
    return is_menu_open();
}


namespace GUI
{

    void Elements::MenuListElement::draw(Context& c)
    {
            if (is_hovered())
				c.renderer->draw_color(c, float4(53, 114, 202, 255) / 255.0f, get_render_bounds());
			else
				c.renderer->draw_color(c, float4(5, 5, 5, 150) / 255.0f, get_render_bounds());

    }

    bool Elements::MenuListElement::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
    {
        Base::on_mouse_action(action, button, pos);

        //		if (on_select)
        //		on_select(std::static_pointer_cast<MenuListElement>(get_ptr()));
        if (button == MouseButton::Left && action == MouseAction::Down)
        {
            if (menu)
            {
                if (menu->get_parent())
                    close_menu();
                else
                    open_menu();
            }

            else
            {

                    user_ui->close_menus();

                if (on_click)
                    on_click(get_ptr<MenuListElement>());
            }
        }

        return true;
    }

    std::shared_ptr<Elements::MenuList> Elements::MenuListElement::get_menu()
    {
        if (!menu)
            menu.reset(new Elements::MenuList());

        return menu;
    }

    void Elements::MenuListElement::close_menus()
    {
        Base::close_menus();
        close_menu();
    }

    bool Elements::MenuListElement::is_menu_open()
    {
        if (!menu)
            return false;

        return menu->get_parent() != nullptr;
    }

    void Elements::MenuListElement::open_menu()
    {
        if (menu)
      
        {

            // Fades in, or comes back if it is still fading out from a close.
            menu->self_open(user_ui);

            rect p = get_render_bounds();

            if (!on_strip)
                menu->pos = vec2(p.x + p.w, p.y);
            else
                menu->pos = vec2(p.x, p.y + p.h);


        }
    }

    void Elements::MenuListElement::close_menu()
    {
        if (menu)

        {
            menu->close_menus();

            // Fades out, then leaves the tree (immediately when fades are off).
            menu->self_close();


        }

    }
	
    void Elements::MenuListElement::on_mouse_enter(vec2 pos)
    {
        if (on_hover)
            on_hover(get_ptr<MenuListElement>());
    }

}

