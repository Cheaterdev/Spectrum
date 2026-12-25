export module GUI:ScrollBar;
import :Base;
import :Dragger;
import :Skin;
import Core;
export namespace GUI
{
    namespace Elements
    {

        class ScrollBar : public Base
        {
                Dragger::ptr drag;
                float track_length();   // room the thumb moves in, inside the padding, logical units

            public:

                using ptr = s_ptr<ScrollBar>;
                using wptr = w_ptr<ScrollBar>;
                enum class ScrollType : int
                {
                    Horizontal,
                    Vertical
                } type;
                std::function<void(float)> on_move;

                ScrollBar(ScrollType type);
                Skin::Button drag_skin;
                virtual void draw(Context& c) override;
                void set_sizes(float filled_size, float container_size, float container_pos);
        };

    }
}