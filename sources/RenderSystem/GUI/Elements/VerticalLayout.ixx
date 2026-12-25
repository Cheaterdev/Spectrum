export module GUI:VerticalLayout;
import :Base;

export namespace GUI
{
    namespace Elements
    {
        namespace BoxLayouts
        {
            class Vertical : public Base
            {
            public:
                using ptr  = s_ptr<Vertical>;
                using wptr = w_ptr<Vertical>;

                Vertical();

                void on_bounds_changed(const rect& r) override;
                virtual sizer update_layout(sizer r, float scale) override;

                virtual void add_child(Base::ptr obj) override;
            };
        }
    }
}
