module GUI:Debug.ObjectViewer;


import :Label;
import :Button;
import :Tree;
import HAL;

using namespace HAL;

using namespace GUI::Elements;
void ObjectTreeCreator::init_element(TreeElement<member_item, ObjectTreeCreator>* tree, member_item* elem)
{
	Base::ptr l(new Line<member_item, ObjectTreeCreator>(tree));

	Base::ptr space(new Base);

	space->size = { elem->calculate_depth() * 25,0 };
	space->docking = Dock::Left;
	l->add_child(space);

	ToggleIcon::ptr	open_icon(new ToggleIcon());

	open_icon->on_toogle = [tree]() {tree->toogle(); };
	//  open_icon->texture = HAL::Texture::null;
  //    open_icon->size = { 16, 16 }; // SizeType::MatchParent;
	open_icon->docking = Dock::Left;

	open_icon->visible = elem->get_child_count() > 0;
	l->add_child(open_icon);
	/*    image::ptr icon(new image());
		//
		icon->size = { 16, 16 }; // SizeType::MatchParent;
		icon->docking = Dock::Left;
		icon->width_size = SizeType::Fixed;
		icon->height_size = SizeType::Fixed;
		l->add_child(icon);	   */
	Label::ptr label_text(new Label());
	label_text->docking = Dock::Left;
	label_text->text = convert(elem->get_name());
	label_text->magnet_text = FW1_TEXT_FLAG::FW1_LEFT | FW1_TEXT_FLAG::FW1_VCENTER | FW1_TEXT_FLAG::FW1_NOWORDWRAP;
	label_text->margin = { 5, 0, 0, 0 };
	l->add_child(label_text);

	if (!elem->type.empty()) {
		Label::ptr type_text(new Label());
		type_text->docking = Dock::Left;
		type_text->text = convert(elem->type);
		type_text->magnet_text = FW1_TEXT_FLAG::FW1_LEFT | FW1_TEXT_FLAG::FW1_VCENTER | FW1_TEXT_FLAG::FW1_NOWORDWRAP;
		type_text->margin = { 15, 0, 0, 0 };
		type_text->color = float4(0.6f, 0.6f, 0.60f, 1.0f);
		l->add_child(type_text);

	}


	tree->add_child(l);

	tree->on_toogle = [open_icon](bool expanded)
		{
			open_icon->set_expanded(expanded);
		};

	tree->toogle();
}