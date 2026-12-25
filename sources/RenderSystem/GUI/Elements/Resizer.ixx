export module GUI:Resizer;
import :Base;
import :Dragger;



export namespace GUI
{
    namespace Elements
    {
        enum class Direction : int
        {
            Left = 1, Right = 2, Top = 4, Bottom = 8,

            LeftTop = Left | Top, RightTop = Right | Top,
            LeftBottom = Left | Bottom, RightBottom = Right | Bottom
        };

        Direction to_direction(Dock d);

        Dock invert(Dock d);

        class Resizer : public Dragger
        {

        public:
            Direction dir = Direction::Bottom;
            using ptr = s_ptr<Resizer>;
            using wptr = w_ptr<Resizer>;
            Resizer();
            virtual void on_mouse_enter(vec2) override;

            virtual void on_mouse_leave(vec2) override;

            virtual bool on_mouse_move(vec2 pos) override;



        };
    }
}