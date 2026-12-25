export module GUI:ColoredRect;
import :Base;

export namespace GUI
{
    namespace Elements
    {

        class ColoredRect : public Base
        {

            public:

                using ptr = s_ptr<ColoredRect>;
                using wptr = w_ptr<ColoredRect>;


                virtual void draw(Context& c) override;
                float4 color;

        };
    }

}