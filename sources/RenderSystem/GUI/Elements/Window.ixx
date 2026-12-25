export module GUI:Window;
import :Base;
import :Resizable;
import :Dragger;
import :Button;


export namespace GUI
{
    namespace Elements
    {
        class Window : public Resizable
        {


            protected:
                Label::ptr label_text;
                Dragger::ptr title_bar;


               
            public:
                bool remove_if_empty = false;
                Base::ptr contents;
				Button::ptr close_button;


                Skin::Window skin;

                using ptr = s_ptr<Window>;
                using wptr = w_ptr<Window>;

                Window();
                virtual void set_title(std::string title);
                virtual void draw(Context& c) override;

                virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;

                virtual void on_bounds_changed(const rect& r) override;

                virtual void add_child(Base::ptr obj) override;

                virtual void remove_child(Base::ptr obj) override;

                virtual void on_touch() override;

                // Fades out and removes when the fade ends; see base::fade_close.
                void close() { fade_close(); }
                void cancel_close() { cancel_fade_close(); }
                bool is_closing() const { return is_fade_closing(); }

        };

    }
}