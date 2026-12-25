export module GUI:Container;
import :ScrollContainer;


export namespace GUI
{

    namespace Elements
    {

        class Container : public ScrollContainer
        {
                std::vector<Base::ptr > elements;
            protected:

                void recalculate();
            public:
                using ptr = s_ptr<Container>;
                using wptr = w_ptr<Container>;

                Container();

                void remove_elements();
                virtual void add_child(Base::ptr obj) override;

                virtual void on_bounds_changed(const rect& r) override;

        };
    }
}