export module GUI:SplitView;
import :Base;

export namespace GUI
{
    namespace Elements
    {
        // Two panels with a draggable divider between them. The split is kept
        // as a ratio, so it survives resizing; each panel keeps at least
        // min_panel logical units. Put content into first() and second().
        class SplitView : public Base
        {
                class Divider;
                Base::ptr first_panel, second_panel;
                s_ptr<Divider> bar;

                void set_ratio_from(vec2 pos);   // pos in window pixels

            public:
                using ptr  = s_ptr<SplitView>;
                using wptr = w_ptr<SplitView>;

                // true: side by side, divider vertical; false: stacked.
                const bool horizontal;

                float ratio         = 0.5f;   // first panel's share of the space
                float min_panel     = 40;
                float divider_width = 5;

                // After a drag moved the divider. UI thread.
                std::function<void(float)> on_ratio_change;

                explicit SplitView(bool horizontal = true);

                Base::ptr first() const  { return first_panel; }
                Base::ptr second() const { return second_panel; }

                void set_ratio(float r);

                virtual void update_childs_layout(sizer& r, float scale) override;
        };
    }
}
