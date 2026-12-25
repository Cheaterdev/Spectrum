export module GUI:ComboBox;





import :MenuList;
import :Button;
import :EditText;


export namespace GUI
{
    namespace Elements
    {
        class ComboElement : public MenuListElement
        {
            public:
                using ptr = s_ptr<ComboElement>;
                std::function<void()> on_select;
                ComboElement(bool on_strip);

                void select();
        };
        class ComboBox : public Button
        {
            protected:
                MenuList::ptr menu;

                // Searchable: a filter field first in the dropdown.
                EditText::ptr                  search;
                std::vector<ComboElement::ptr> items;
                void apply_filter(const std::string& text);
                void select_first_match();
            public:
                using ptr = s_ptr<ComboBox>;
                using wptr = w_ptr<ComboBox>;

                ComboBox();
                Skin::ComboBox skin;

                void remove_items();
                bool is_menu_open();

                // A search field at the top of the dropdown that filters the
                // items as you type (case-insensitive substring); Enter picks
                // the first match, Escape closes. Call before add_item: the
                // field has to be the dropdown's first entry.
                void set_searchable(bool value);
                bool is_searchable() const { return search != nullptr; }
                virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;
                virtual void close_menus() override;


              //  std::function<void(combo_box*)> on_open;

                ComboElement::ptr add_item(std::string str);

                virtual void draw(Context& c) override;

        };


    }
}
