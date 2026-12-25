export module GUI:MenuList;
import :Base;
import :ScrollContainer;
import :Label;
import :Commands;



export namespace GUI
{

    namespace Elements
    {
        class MenuList;
        class MenuListElement : public Base
        {
            protected:


                std::shared_ptr<MenuList> menu;
                bool on_strip = false;
            public:
                using ptr = s_ptr<MenuListElement>;
                using wptr = w_ptr<MenuListElement>;
                std::function<void(ptr)> on_click;
                std::function<void(MenuListElement::ptr)> on_hover;
                std::string text;

                bool selected = false;


                virtual void draw(Context& c) override;

                virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;
                std::shared_ptr<MenuList> get_menu();
                // Whether a submenu was ever created (get_menu() creates one on demand).
                bool has_menu() const { return menu != nullptr; }

                virtual void close_menus();

                MenuListElement(bool on_strip);

                virtual void open_menu();
                virtual void close_menu();

                virtual bool is_menu_open();

                virtual void on_mouse_enter(vec2 pos) override;

        };



        class MenuList : public ScrollContainer
        {

                std::vector<MenuListElement::ptr > elements;

                // Fading out after a close; the popup leaves the tree when the
                // fade ends (on_fade_end), not before.
                bool fading_out = false;
            protected:

                bool vertical;


                virtual bool need_open_on_hover();
            public:
                MenuList(bool vertical = true);
                //	class renderer;
                //friend class renderer;
                using ptr = s_ptr<MenuList>;
                using wptr = w_ptr<MenuList>;
                //	std::function<void(void)> on_click;
                //		bool draw_background;
                bool draw_icon = false;

                // An item for a command: its title as the text, and a click runs it (a disabled
                // command does nothing). Null when the command is null.
                MenuListElement::ptr add_command(Command::ptr cmd);

                // The items in the order they were added.
                const std::vector<MenuListElement::ptr>& get_items() const { return elements; }


        	void make_fixed_width();
                template<class T = MenuListElement>
                typename T::ptr add_item(std::string elem)
                {
                    Label::ptr e(new Label());
                    e->text = elem;
                    e->magnet_text = FW1_TEXT_FLAG::FW1_LEFT | FW1_TEXT_FLAG::FW1_VCENTER | FW1_TEXT_FLAG::FW1_NOWORDWRAP;
                    e->docking = Dock::None;
                  //   e->y_type = PosYType::Center;
                  //   e->height_size = SizeType::Fixed;

                    typename T::ptr l_e(new T(!vertical));
                    l_e->docking = vertical ? Dock::Top : Dock::Left;
                    l_e->text = elem;

                    if(vertical)
                    {
                         l_e->width_size=SizeType::MatchParentChildren; 
                    }   
                    else
                    {
                     l_e->width_size=SizeType::MatchChildren; 
                    
                    }

                     l_e->height_size=SizeType::MatchChildren;

                    if (draw_icon)
                    {
                        l_e->padding = { 30, 3, 30, 3 };
                   //     l_e->size = e->size.get() + vec2(60, 6);
                    }

                    else
                    {
                        l_e->padding = { 3, 3, 3, 3 };
                      //  l_e->size = e->size.get() + vec2(6, 6);
                    }

                    l_e->add_child(e);
                    l_e->on_hover = [this](MenuListElement::ptr elem)
                    {
                        if (!need_open_on_hover()) return;

                        if (elem->is_menu_open()) return;

                        Base::close_menus();
                        elem->open_menu();
                        /* run_on_ui([this, elem]
                        {
                        close_menus();
                        //
                        });*/
                    };
                    contents->add_child(l_e);
                    elements.push_back(l_e);
                    //    if (vertical)
                    //    size = { std::max(size->x, padding->left + padding->right + l_e->size->x + l_e->margin->left + l_e->margin->right), size->y + l_e->size->y + l_e->margin->top + l_e->margin->bottom };
                    l_e->selected = elements.size() == 1;
                    return l_e;
                }

                virtual void draw(Context& c) override;
                virtual bool is_menu_component();

                virtual bool is_menu_open();

                bool is_self_open();

                void self_open(UserInterface* ui);

                void self_close();

                // Brings a popup that is still fading out after a close back in.
                void cancel_close();

                virtual void remove_all();

                virtual void close_menus() override;


                /*	virtual void on_mouse_action(mouse_action action, mouse_button button, vec2 pos) override;

                virtual void on_bounds_changed(const rect &r) override;

                label::ptr get_label()
                {
                return label_text;
                }*/
        };



        class MenuStrip : public MenuList
        {
            public:
                MenuStrip();
                //	class renderer;
                //friend class renderer;
                using ptr = s_ptr<MenuList>;
                using wptr = w_ptr<MenuList>;

                virtual bool need_open_on_hover() override;

        };
    }
}