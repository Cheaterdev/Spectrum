export module GUI:Image;
import :Base;

export namespace GUI
{
    namespace Elements
    {
        class Image : public Base
        {
            public:
                using ptr = s_ptr<Image>;
                using wptr = w_ptr<Image>;

                Texture texture;
                virtual void draw(Context& c);
                Image();

            virtual ~Image()= default;
        };



    }
}