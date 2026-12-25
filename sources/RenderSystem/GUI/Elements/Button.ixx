export module GUI:Button;
import :Image;
import :Skin;
import :Label;
import :VectorIcon;

export namespace GUI
{
    namespace Elements
    {

        class Button : public Base
        {

                Label::ptr label_text;
                Image::ptr im;
                VectorIcon::ptr vec_icon;

            public:
                enum class ViewStyle
                {
                    Default, NoBackground, Flat
                };

                enum class ClickStyles
                {
                    Default, Immediately
                };

                using ptr = s_ptr<Button>;
                using wptr = w_ptr<Button>;
               events::event<ptr> on_click;
                ViewStyle background_style = ViewStyle::Default;
                ClickStyles click_style = ClickStyles::Default;
                Skin::Button skin;



                Button();

                virtual void draw(Context& c) override;

                virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;

                virtual void on_bounds_changed(const rect& r) override;

                Label::ptr get_label();

                Image::ptr get_image();

                // Shows a built-in vector icon (see VectorIcon) filling the
                // button instead of the label and image. UI thread.
                void set_icon(std::string name);

        };
    }

}