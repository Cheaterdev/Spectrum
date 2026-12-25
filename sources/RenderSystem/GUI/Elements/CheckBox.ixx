export module GUI:CheckBox;
import :Image;
import :Skin;

export namespace GUI
{
    namespace Elements
    {
        class OptionGroup;

        class CheckBox : public Base
        {
                Property<bool> checked;

                virtual void draw(Context& c) override;

            protected:
                virtual void on_check_changed(const bool& r);
                std::function<void(bool)> on_check_internal;
                friend class OptionGroup;
            public:
                Skin::CheckBox skin;
                virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override;
                virtual void on_bounds_changed(const rect& r) override;
                bool allow_uncheck = true;

                bool is_checked();

                void set_checked(bool value);
                using ptr = s_ptr<CheckBox>;
                using wptr = w_ptr<CheckBox>;
                std::function<void(bool)> on_check;
                CheckBox();

				CheckBox(Variable<bool> &);
        };
    }




}