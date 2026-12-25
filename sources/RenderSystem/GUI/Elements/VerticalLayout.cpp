module GUI:VerticalLayout;
import :Renderer;

sizer GUI::Elements::BoxLayouts::Vertical::update_layout(sizer r, float scale)
{
    return Base::update_layout(r, scale);
}

void GUI::Elements::BoxLayouts::Vertical::on_bounds_changed(const rect& r)
{
    Base::on_bounds_changed(r);
}

GUI::Elements::BoxLayouts::Vertical::Vertical()
{
    size        = {0, 0};
    width_size  = SizeType::MatchChildren;
    height_size = SizeType::MatchChildren;
}

void GUI::Elements::BoxLayouts::Vertical::add_child(Base::ptr obj)
{
    Base::add_child(obj);
    obj->docking = Dock::Top;
}
