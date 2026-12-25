export module GUI:DockBase;
import :TabControl;
import :Resizer;
import :Base;

export namespace GUI
{
    namespace Elements
    {
        class DockBase : public Base
        {
                Base::ptr virt;
                Base::ptr virt_base;
                //	image::ptr fill,center,right,top,bottom;
                TabControl::ptr tabs;
                Resizer::ptr sizer;
                bool original = true;
            public:
                using ptr = s_ptr<DockBase>;
                using wptr = w_ptr<DockBase>;

                DockBase::ptr left, top, bottom, right;
                DockBase();

                events::event<bool> on_empty;

                virtual	bool can_accept(DragNDropPackage::ptr package) override;


                virtual void on_drop_enter(DragNDropPackage::ptr) override;

                virtual void on_drop_move(DragNDropPackage::ptr e, vec2 p) override;

                virtual void on_drop_leave(DragNDropPackage::ptr) override;

                virtual bool on_drop(DragNDropPackage::ptr, vec2) override;

                virtual void draw_after(Context& c) override;


                Dock get_docking(vec2 p);

                TabControl::ptr get_tabs();

                DockBase::ptr get_dock(Dock d);

                virtual void remove_child(Base::ptr obj) override;


                void update_resizer();

                virtual void on_dock_changed(const Dock& r) override;

        };
    }
}