export module GUI:VectorBox;
import :Base;
import :HorizontalLayout;
import :Label;
import :FloatBox;

export namespace GUI
{
    namespace Elements
    {
        // 2-4 float_boxes in a row, each behind an X/Y/Z/W label tinted like
        // the axis gizmo. Components past `components` read and write as 0.
        class VectorBox : public BoxLayouts::Horizontal
        {
                std::vector<FloatBox::ptr> boxes;

            public:
                using ptr  = s_ptr<VectorBox>;
                using wptr = w_ptr<VectorBox>;

                // Fires with the whole vector when any component commits. UI thread.
                events::event<float4> on_value_change;

                explicit VectorBox(int components = 3);

                int            size_count() const { return (int)boxes.size(); }
                FloatBox::ptr component(int i) const { return boxes[i]; }

                float4 get_value() const;
                // Doesn't fire on_value_change.
                void   set_value(float4 v);

                // Applied to every component.
                void set_range(float min, float max);
                void set_step(float step);
        };
    }
}
