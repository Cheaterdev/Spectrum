export module GUI:TabControl;
import :Base;
import :MenuList;
import :Button;


export namespace GUI
{
    namespace Elements
    {
        class TabControl;
        class TabButton : public Button
        {
                Button::ptr close_button;


            public:
                using ptr = s_ptr<TabButton>;
                using wptr = w_ptr<TabButton>;


                Base::ptr page;
                w_ptr<TabControl> owner;
                virtual void draw(Context& c) override;

                bool is_current();
                // The close button is shown by default; a fixed set of pages (a touch screen's) hides it.
                void set_closable(bool closable);
                TabButton();

                virtual bool need_drag_drop() override;

                virtual void generate_container(Base::ptr obj) override;

            protected:

                virtual void on_drag_start() override;

                virtual void on_drag_end() override;

        };

        class TabStrip: public Base
        {
                my_unique_vector<TabButton::ptr> buttons;
                TabButton::ptr current;
                MenuList::ptr menu;
                Button::ptr all;
                Base::ptr strip;
                TabControl* owner;
                void recalculate_tabs();
            public:
                TabButton::ptr get_first_button();

                friend class TabControl;
                using ptr = s_ptr<TabStrip>;
                using wptr = w_ptr<TabStrip>;
                Skin::TabStrip skin;
				TabStrip();
                virtual void add_child(Base::ptr obj) override;
                virtual void remove_child(Base::ptr obj) override;

                virtual void draw(Context& c) override;
				virtual void draw_after(Context&) override;
                virtual void on_pre_render(Context& c) override;

            private:
                // The accent underline slides to the current tab (x and width, in render px).
                float indicator_x = 0.0f, indicator_w = 0.0f;
                bool  indicator_valid = false;

            public:

                virtual void on_bounds_changed(const rect& r) override;
                virtual void close_menus() override;

                virtual bool can_accept(DragNDropPackage::ptr) override;

                virtual bool on_drop(DragNDropPackage::ptr, vec2) override;


        };
        class TabControl: public Base
        {
                TabStrip::ptr strip;

                Base::ptr cur_page;
                Base::ptr contents;
            public:
                using ptr = s_ptr<TabControl>;
                using wptr = w_ptr<TabControl>;
                TabControl();
                bool remove_if_empty = false;
                void show_page(TabButton::ptr tab_but);
                TabButton::ptr add_page(std::string str, Base::ptr obj = nullptr);
                TabButton::ptr add_button(TabButton::ptr);
                // Height of the tab bar in layout units (25 by default; a touch screen wants a finger-sized bar).
                void set_strip_height(float height);

				void remove_button(TabButton::ptr b);

                virtual void draw(Context&) override;

        };




    }
}