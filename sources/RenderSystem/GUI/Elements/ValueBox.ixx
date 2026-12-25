export module GUI:ValueBox;
import :Base;
import :Button;

export namespace GUI
{
    namespace Elements
    {
        class ValueBox : public Base
        {
                Button::ptr create_less_button();
                Button::ptr create_more_button();
                virtual bool on_wheel(MouseWheel type, float value, float2 pos) override;
                float cur_time = 0;
                float inner_time = 0;
                virtual void think(float dt) override;
                Button::ptr minus_butt;
                Button::ptr plus_butt;
            public:
                using ptr = s_ptr<ValueBox>;
                Label::ptr info;

                int min_value = 0;
                int max_value = 100;
                int current_value = 0;
                int max_good_value = 100000;

                std::function<void(int, ValueBox*)> on_change;
                ValueBox();
        };
    }
}

