export module GUI:Separator;
import :Base;

export namespace GUI
{
    namespace Elements
    {
        class Separator : public Base
        {
        public:
            using ptr = s_ptr<Separator>;
            using wptr = w_ptr<Separator>;

            enum class Orientation { Horizontal, Vertical };

            float4      color       = {1, 1, 1, 0.15f};
            float       thickness   = 1.0f;
            Orientation orient      = Orientation::Horizontal;

            Separator(Orientation o = Orientation::Horizontal);

            virtual void draw(Context& c) override;
        };
    }
}
