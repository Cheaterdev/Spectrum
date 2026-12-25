export module GUI:Tooltip;
import :Base;
import :Label;
import :ColoredRect;

export namespace GUI
{
    namespace Elements
    {
        // Floating tooltip overlay — managed by TooltipManager, not used directly
        class TooltipWidget : public Base
        {
            ColoredRect::ptr background;
            Label::ptr        text_label;
        public:
            using ptr  = s_ptr<TooltipWidget>;
            using wptr = w_ptr<TooltipWidget>;

            TooltipWidget();
            void show(const std::string& text, vec2 screen_pos);
            void hide();
        };

        // Add one instance as a child of UserInterface to enable tooltips on all widgets
        class TooltipManager : public Base
        {
            TooltipWidget::ptr overlay;
            Base*  last_hovered  = nullptr;
            float  timer         = 0.0f;
            bool   shown         = false;
            std::string shown_text;

            static constexpr float delay = 0.6f;

        public:
            using ptr  = s_ptr<TooltipManager>;
            using wptr = w_ptr<TooltipManager>;

            TooltipManager();

            virtual void think(float dt) override;

        protected:
            virtual void on_add(Base* parent) override;
        };
    }
}
