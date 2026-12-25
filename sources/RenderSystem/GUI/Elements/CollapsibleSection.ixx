export module GUI:CollapsibleSection;
import :Base;
import :Label;
import :Tree;

export namespace GUI
{
    namespace Elements
    {
        class CollapsibleSection : public Base
        {
            Base::ptr        header;
            ToggleIcon::ptr arrow;
            Label::ptr       title_label;

            void toggle();

        public:
            using ptr  = s_ptr<CollapsibleSection>;
            using wptr = w_ptr<CollapsibleSection>;

            Base::ptr content;

            events::event<bool> on_expanded_changed;

            CollapsibleSection(const std::string& title = "Section");

            void set_expanded(bool v);
            bool is_expanded() const;

            Label::ptr get_title_label() { return title_label; }
        };
    }
}
