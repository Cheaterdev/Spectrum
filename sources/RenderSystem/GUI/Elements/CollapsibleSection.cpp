module GUI:CollapsibleSection;
import :Renderer;

namespace GUI
{
    namespace Elements
    {
        static constexpr float header_height = 24.0f;

        class SectionHeader : public Base
        {
        public:
            std::function<void()> on_click;

            SectionHeader()
            {
                docking     = Dock::Top;
                height_size = SizeType::Fixed;
                size        = {0, header_height};
                clickable   = true;
            }

            virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override
            {
                if (button == MouseButton::Left && action == MouseAction::Up)
                    if (on_click) on_click();
                return true;
            }
        };

        CollapsibleSection::CollapsibleSection(const std::string& title)
        {
            docking     = Dock::Top;
            height_size = SizeType::MatchChildren;
            width_size  = SizeType::MatchParent;
            x_type      = PosXType::Left;

            // header row
            auto hdr = std::make_shared<SectionHeader>();
            hdr->on_click = [this]() { toggle(); };
            header = hdr;
            Base::add_child(header);

            // arrow icon
            arrow.reset(new ToggleIcon());
            arrow->docking = Dock::Left;
            arrow->margin  = {4, 0, 4, 0};
            arrow->toogle(false); // inverted: false = down arrow = expanded
            arrow->on_toogle = [this]() { toggle(); };
            header->add_child(arrow);

            // title label
            title_label.reset(new Label());
            title_label->text        = title;
            title_label->docking     = Dock::Fill;
            title_label->magnet_text = FW1_LEFT | FW1_VCENTER | FW1_NOWORDWRAP;
            header->add_child(title_label);

            // content container
            content.reset(new Base());
            content->docking     = Dock::Top;
            content->height_size = SizeType::MatchChildren;
            content->width_size  = SizeType::MatchParent;
            content->x_type      = PosXType::Left;
            content->padding     = {8, 4, 4, 4};
            Base::add_child(content);
        }

        void CollapsibleSection::toggle()
        {
            set_expanded(!content->visible.get());
        }

        void CollapsibleSection::set_expanded(bool v)
        {
            content->visible = v;
            arrow->toogle(!v); // inverted: !v so false=expanded shows down arrow
            on_expanded_changed(v);
        }

        bool CollapsibleSection::is_expanded() const
        {
            return content->visible.get();
        }
    }
}
