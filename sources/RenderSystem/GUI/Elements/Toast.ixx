export module GUI:Toast;
import :Base;
import :Label;
import :ColoredRect;

export namespace GUI
{
    namespace Elements
    {
        enum class ToastKind : int
        {
            Info,
            Success,
            Warning,
            Error
        };

        // One notification: accent strip + message. Animated and removed by
        // ToastManager; a click dismisses it early.
        class ToastWidget : public Base
        {
                ColoredRect::ptr background, strip;
                Label::ptr        message;
                float4            accent;

            public:
                using ptr = s_ptr<ToastWidget>;

                float remaining;
                float lifetime;

                ToastWidget(const std::string& text, ToastKind kind, float seconds);

                // 0..1 opacity, from the fade-in/out. The whole toast (blur,
                // strip and text) fades as one group; with group fades off the
                // colours fade instead.
                void set_opacity(float a);

                // Horizontal slide in UI px (positive = to the right of its
                // resting place), from the slide-in/out.
                void set_offset(float dx);

            private:
                float offset = 0.0f;

            public:

                virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;
        };

        // Timed messages stacked in the bottom-right corner, newest at the
        // bottom, fading out after a few seconds. Add one instance to
        // UserInterface (like TooltipManager); show() works from any thread
        // and before the manager exists -- messages wait for it.
        class ToastManager : public Base
        {
                Base::ptr stack;
                std::vector<ToastWidget::ptr> toasts;

                static constexpr size_t max_visible = 5;

            public:
                using ptr  = s_ptr<ToastManager>;
                using wptr = w_ptr<ToastManager>;

                static void show(std::string text, ToastKind kind = ToastKind::Info, float seconds = 4.0f);

                ToastManager();

                virtual void think(float dt) override;

            protected:
                virtual void on_add(Base* parent) override;
        };
    }
}
