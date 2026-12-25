export module GUI:OptionBox;
import :Base;
import :CheckBoxText;


export namespace GUI
{
    namespace Elements
    {
        class OptionGroup : public Base
        {
            public:

                using ptr = s_ptr<OptionGroup>;
                using wptr = w_ptr<OptionGroup>;

            protected:
                std::vector<ToggleSwitch::ptr> all;
                void on_check(ToggleSwitch::ptr obj);
            public:

                OptionGroup();
                ~OptionGroup();
                ToggleSwitch::ptr add_option(ToggleSwitch::ptr obj);

                CheckBoxText::ptr create_option(bool value = false);

        };
    }
}