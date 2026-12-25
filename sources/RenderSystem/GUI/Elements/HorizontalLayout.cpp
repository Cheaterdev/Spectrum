module GUI:HorizontalLayout;
import :Renderer;

sizer GUI::Elements::BoxLayouts::Horizontal::update_layout(sizer r, float scale)
{
	return Base::update_layout(r, scale);
}

void GUI::Elements::BoxLayouts::Horizontal::on_bounds_changed(const rect& r)
{
	Base::on_bounds_changed(r);
}

GUI::Elements::BoxLayouts::Horizontal::Horizontal()
{
	size = { 0, 0 };
	width_size = SizeType::MatchChildren;
	height_size = SizeType::MatchChildren;
}

void GUI::Elements::BoxLayouts::Horizontal::add_child(Base::ptr obj)
{
	Base::add_child(obj);
	obj->docking = Dock::Left;
}
