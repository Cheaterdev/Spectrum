export module GUI:ColorPicker;
import :Base;
import :ColoredRect;
import :Label;
import :FloatSlider;

export namespace GUI
{
    namespace Elements
    {
        // Which components the picker edits. A disabled channel keeps whatever
        // value set_color() gave it and just isn't shown or editable.
        enum class ColorChannels : uint
        {
            None = 0,
            R    = 1 << 0,
            G    = 1 << 1,
            B    = 1 << 2,
            A    = 1 << 3,
            RGB  = 7,
            RGBA = 15
        };
        void enum_flags(ColorChannels);

        // Which read-outs are shown besides the sliders.
        enum class ColorDisplay : uint
        {
            None    = 0,
            Preview = 1 << 0,   // swatch
            Hex     = 1 << 1,   // #RRGGBB (#RRGGBBAA with alpha)
            Rgb     = 1 << 2,   // rgb(r g b) of the enabled channels, 0-255
            All     = 7
        };
        void enum_flags(ColorDisplay);

        class ColorPicker : public Base
        {
            ColoredRect::ptr  preview;
            FloatSlider::ptr  slider_r;
            FloatSlider::ptr  slider_g;
            FloatSlider::ptr  slider_b;
            FloatSlider::ptr  slider_a;
            Label::ptr         hex_label;
            Label::ptr         rgb_label;

            float4 current_color  = {0, 0, 0, 1};
            bool   setting_color  = false;

            ColorChannels channels = ColorChannels::RGBA;
            ColorDisplay  display  = ColorDisplay::All;

            void on_slider_changed();
            void update_slider_gradients();
            void update_display();
            void relayout();

        public:
            using ptr  = s_ptr<ColorPicker>;
            using wptr = w_ptr<ColorPicker>;

            events::event<float4> on_change;

            ColorPicker();

            float4 get_color() const;
            void   set_color(float4 color);

            void set_channels(ColorChannels value);
            void set_display(ColorDisplay value);
        };
    }
}
