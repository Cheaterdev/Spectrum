export module GUI:StatusBar;
import :Base;
import :Skin;

export namespace GUI
{
    namespace Elements
    {

        class StatusBar: public Base
        {
            public:
                using ptr = s_ptr<StatusBar>;
                using wptr = w_ptr<StatusBar>;
                StatusBar();
                Skin::StatusBar skin;
                virtual void draw(Context&) override;

                virtual void add_child(Base::ptr obj) override;

        };
    }
}