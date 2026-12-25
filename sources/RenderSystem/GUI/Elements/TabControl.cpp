module GUI:TabControl;
import :Renderer;


namespace GUI
{
    namespace Elements
    {



        bool TabButton::is_current()
        {
            return page->visible;
        }

        bool TabButton::need_drag_drop()
        {
            return true;
        }

        void TabButton::generate_container(Base::ptr obj)
        {
            obj->add_child(get_ptr());
            obj->add_child(page);
            pos = { 0, 0 };
        }

        void TabStrip::recalculate_tabs()
        {
            float width = all->size->x;
            menu->remove_all();

            if (current)
            {
                width += current->size->x;
                current->visible = true;
            }

            for (size_t i = 0; i < buttons.size(); i++)
            {
                if (buttons[i] != current)
                    width += buttons[i]->size->x;

                buttons[i]->visible = width < render_bounds->w || buttons[i] == current;

                if (!buttons[i]->visible.get())
                {
                    menu->add_item(buttons[i]->get_label()->text.get())->on_click = [this, i](MenuListElement::ptr) {buttons[i]->on_click(buttons[i]); };
                }
            }
        }

        TabButton::ptr TabStrip::get_first_button()
        {
            if (buttons.size())
                return buttons.front();

            return nullptr;
        }

        void TabStrip::close_menus()
        {
            Base::close_menus();
            menu->self_close();
        }

        void TabButton::draw(Context& c)
        {
            if (is_current() || is_pressed())
                c.renderer->draw(c, skin.pressed, get_render_bounds());
            else if (is_hovered())
                c.renderer->draw(c, skin.hover, get_render_bounds());
            else
                c.renderer->draw(c, skin.normal, get_render_bounds());
        }

        void TabButton::on_drag_start()
        {
            auto ui = user_ui;
            auto o = owner.lock();

            if (o)
                o->remove_button(get_ptr<TabButton>());

            owner.reset();
            ui->add_child(get_ptr());
            // add_child(page);
            size = render_bounds->size;
            pos = render_bounds->pos;
            docking = Dock::None;
            visible = true;
            // clickable = false;
            clip_child = false;
       
            {

                page->docking = Dock::None;
                page->size = { 300, 300 };
                page->visible = true;

                page->pos = { 0, size->y };

            }
        }

        void TabButton::on_drag_end()
        {
            visible = true;
            //     clickable = true;
        }

        TabButton::TabButton()
        {
            drag_n_drop_copy = false;
            click_style = ClickStyles::Immediately;
            clamp_to_parent = ParentClamp::All;
            size = { 50, 50 };
            width_size = SizeType::MatchChildren;
            get_label()->magnet_text = FW1_LEFT | FW1_VCENTER | FW1_NOWORDWRAP;
            close_button.reset(new Button());
            close_button->size = { 20, 20 };
            close_button->padding = { 0, 0, 0, 0 };
            close_button->background_style = Button::ViewStyle::Flat;
            close_button->set_icon("close");
            // close_button->padding = { 5, 5, 5, 5 };
            close_button->height_size = SizeType::Square;
            close_button->docking = Dock::Left;
            close_button->on_click = [this](Button::ptr)
            {
         owner.lock()->remove_button(get_ptr<TabButton>()); 
            };
            add_child(close_button);
            padding = { 2, 2, 2, 2 };
            get_label()->docking = Dock::Left;
            set_package("tab_button");
            skin = Skin::get().tab_button;
        }

        void TabButton::set_closable(bool closable)
        {
            close_button->visible = closable;
        }

        void TabStrip::draw(Context& c)
        {
        //    context.renderer->draw(c, skin.Normal, get_render_bounds());
			c.renderer->draw_container(get_ptr(),c);
        }
		void TabStrip::on_pre_render(Context& c)
		{
			Base::on_pre_render(c);

			if (!current || !current->visible.get())
			{
				indicator_valid = false;
				return;
			}

			const rect cb = current->get_render_bounds();
			if (!indicator_valid)
			{
				indicator_x = cb.x;
				indicator_w = cb.w;
				indicator_valid = true;
				return;
			}

			// Exponential ease, frame-rate independent: about 90% of a jump in 0.1 s.
			const float k = 1.0f - std::exp(-c.delta_time * 23.0f);
			indicator_x += (cb.x - indicator_x) * k;
			indicator_w += (cb.w - indicator_w) * k;
		}

		void TabStrip::draw_after(Context& c)
		{
			const float4 accent = float4(53, 114, 202, 255) / 255.0f;
			auto bounds = get_render_bounds();
			bounds.y += bounds.h - 3;
			bounds.h = 3;

			if (!indicator_valid)
			{
				c.renderer->draw_color(c, accent, bounds);
				return;
			}

			// A faint baseline under the whole strip, the accent under the current tab only.
			c.renderer->draw_color(c, float4(accent.x, accent.y, accent.z, 0.25f), bounds);

			rect ind = bounds;
			ind.x = std::max(indicator_x, bounds.x);
			ind.w = std::min(indicator_x + indicator_w, bounds.x + bounds.w) - ind.x;
			if (ind.w > 0)
				c.renderer->draw_color(c, accent, ind);
		}

		TabStrip::TabStrip()
		{
			padding = { 0, 0, 0, 3 };
			size = { 25, 25 };
			docking = Dock::Top;
			menu.reset(new MenuList());
			all.reset(new Button());
			all->size = size.get();
			all->docking = Dock::Right;
			all->get_label()->visible = false;
			all->background_style = Button::ViewStyle::Flat;
			all->get_image()->visible = true;
			all->get_image()->texture = Skin::get().down;
			all->get_image()->docking = Dock::Fill;
			all->padding = { 5, 5, 5, 5 };
			all->on_click = [this](Button::ptr)
			{
				   menu->self_open(user_ui);
				menu->pos = vec2(all->get_render_bounds().pos) + vec2(0, all->get_render_bounds().h);
			};
			add_child(all);
			strip.reset(new Base());
			strip->docking = Dock::Fill;
			add_child(strip);
			skin = Skin::get().default_tab_strip;
		}

		void TabStrip::add_child(Base::ptr obj)
        {
            TabButton::ptr but = std::dynamic_pointer_cast<TabButton>(obj);

            if (but)
            {
                strip->add_child(obj);
                buttons.push_back(but);
                obj->docking = Dock::Left;
                recalculate_tabs();
            }

            else
                Base::add_child(obj);
        }

        void TabStrip::remove_child(Base::ptr obj)
        {
            TabButton::ptr but = std::dynamic_pointer_cast<TabButton>(obj);

            if (but)
            {
                strip->remove_child(obj);
                buttons.erase(but);
                recalculate_tabs();
            }

            else
                Base::remove_child(obj);
        }


        void TabStrip::on_bounds_changed(const rect& r)
        {
            Base::on_bounds_changed(r);
            recalculate_tabs();
        }

        bool TabStrip::can_accept(DragNDropPackage::ptr package)
        {
            return package->name == "tab_button";
        }

        bool TabStrip::on_drop(DragNDropPackage::ptr e, vec2 p)
        {
           
                auto elem = e->element.lock();
                TabButton::ptr but = elem->get_ptr<TabButton>();
                owner->add_button(but);
                float w = get_render_bounds().x;
				size_t best = -1;
                float len = abs(get_render_bounds().x - p.x);
                auto& strip_buttons = strip->get_childs();
                strip_buttons.erase(elem);
                buttons.erase(elem->get_ptr<TabButton>());

                for (size_t i = 0; i < buttons.size(); i++)
                {
                    auto bounds = buttons[i]->get_render_bounds();
                    w += bounds.w;
                    float l = abs(w - p.x);

                    if (l < len)
                    {
                        len = l;
                        best = i;
                    }
                }

                strip_buttons.insert(strip_buttons.begin() + (best + 1), elem);
                buttons.insert(buttons.begin() + (best + 1), elem->get_ptr<TabButton>());
                recalculate_tabs();
                strip->set_update_layout();
   
            //elem->on_add(strip.get());
            return true;
        }

        TabButton::ptr TabControl::add_page(std::string str, Base::ptr obj /*= nullptr*/)
        {
            if (!obj)
                obj.reset(new Base());

            TabButton::ptr but(new TabButton());
            but->get_label()->text = str;
            but->page = obj;
            return add_button(but);
        }
        TabButton::ptr TabControl::add_button(TabButton::ptr but)
        {
            if (!but) return nullptr;

            auto old_owner = but->owner.lock();

            if (old_owner.get() == this)
            {
                strip->recalculate_tabs();
                return but;
            }

            if (old_owner)
                old_owner->remove_button(but);

            but->owner = get_ptr<TabControl>();
            but->on_click.register_handler(this,[this](Button::ptr but)
            {
                TabButton::ptr tab_but = std::static_pointer_cast<TabButton>(but);
                show_page(tab_but);
            });
            strip->add_child(but);
            but->page->visible = false;
            //    if (!cur_page)
            show_page(but);
          
                contents->add_child(but->page);
 
            strip->recalculate_tabs();
            return but;
        }
		void TabControl::remove_button(TabButton::ptr b)
		{

            b->on_click.unregister(this);

			strip->remove_child(b);
			strip->recalculate_tabs();
			strip->set_update_layout();

			if (cur_page == b->page)
				show_page(strip->get_first_button());

			if (remove_if_empty && strip->buttons.size() == 0)
				remove_from_parent();

			if (b->page)
				b->page->remove_from_parent();
		}
        void TabControl::show_page(TabButton::ptr tab_but)
        {
            if (strip->current == tab_but)
                return;

        
                if (cur_page)
                    cur_page->visible = false;

                strip->current = tab_but;

                if (tab_but)
                    cur_page = tab_but->page;
                else
                    cur_page = nullptr;

                if (cur_page)
                {
                    cur_page->visible = true;
                    cur_page->docking = Dock::Fill;
                }

                strip->recalculate_tabs();
     
        }

        TabControl::TabControl()
        {
            strip.reset(new TabStrip());
            strip->owner = this;
            add_child(strip);
            contents.reset(new Base);
            contents->docking = Dock::Fill;
            add_child(contents);
        }

        void TabControl::set_strip_height(float height)
        {
            strip->size = { height, height };
            strip->all->size = { height, height };
            strip->recalculate_tabs();
            strip->set_update_layout();
        }

        void TabControl::draw(Context& c)
        {
            //  context.renderer->draw_container(get_ptr(), c);
        }

    }
}
