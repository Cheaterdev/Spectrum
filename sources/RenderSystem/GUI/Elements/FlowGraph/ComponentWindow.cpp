module GUI:FlowGraph.ComponentWindow;

import :FlowGraph.FlowManager;
import :FlowGraph.Canvas;
import :Renderer;


GUI::Base::ptr GUI::Elements::FlowGraph::VisualGraph::create_editor_window()
{
	return nullptr;
}

bool GUI::Elements::FlowGraph::Selectable::test(vec2 at)
{
	return false;
}

bool GUI::Elements::FlowGraph::Selectable::test(vec2 from, vec2 to)
{
	return false;
}

bool GUI::Elements::FlowGraph::Selectable::test_full(vec2 from, vec2 to)
{
	return false;
}

void GUI::Elements::FlowGraph::ComponentWindow::on_child_touched(Base::ptr child)
{
	if (child == title_bar)
		on_touch();
}

bool GUI::Elements::FlowGraph::ComponentWindow::test(vec2 from, vec2 to)
{
	rect t = intersect(rect(from, to - from), rect(pos.get(), size.get()));
	return t.size.x > 0 && t.size.y > 0;
}

bool GUI::Elements::FlowGraph::ComponentWindow::test(vec2 at)
{
	return at.x > pos->x && (at.x < pos->x + size->x) && at.y > pos->y && (at.y < pos->y + size->y);
}

bool GUI::Elements::FlowGraph::ComponentWindow::test_full(vec2 from, vec2 to)
{
	return (pos->x >= from.x && pos->x + size->x < to.x) && (pos->y >= from.y && pos->y + size->y < to.y);
}

void GUI::Elements::FlowGraph::ComponentWindow::draw(Context& c)
{
	auto texture = selected ? skin.active : skin.inactive;

	if (visual_graph)
		texture.mul_color = visual_graph->color;// float4(31, 63, 85, 1);
	else
		texture.mul_color = float4(31, 63, 85, 255) / 255.0f;

	// Flag a node that can't actually produce a result right now (an input
	// left unlinked with nothing to fall back on -- see Node::is_broken)
	// instead of letting it fail silently downstream.
	if (type == WindowType::Node && node && node->is_broken())
		texture.mul_color = float4(0.7f, 0.15f, 0.15f, 1.0f);

	c.renderer->draw(c, texture, get_render_bounds());
}

void GUI::Elements::FlowGraph::ComponentWindow::on_pre_render(Context& c)
{
	glow->enabled = selected;
	Base::on_pre_render(c);
}

GUI::Elements::FlowGraph::ComponentWindow::ComponentWindow(Canvas* canva, ::FlowGraph::Node* node, WindowType type)
{
	thinkable = true;
	fade_on_add = true;
	add_effect<GUI::BackdropBlur>();
	add_effect<GUI::Shadow>();
	// Lit while the node is selected (on_pre_render).
	glow = &add_effect<GUI::Glow>();
	glow->enabled = false;
	glow->style.color = float4(0.35f, 0.65f, 1.0f, 1.0f);
	this->node = node;
	this->type = type;
	this->canva = canva;
	skin = Skin::get().flow_window;
	size = { 100, 40 };
	margin = { 20, 20, 20, 20 };
	clickable = true;
	clip_child = true;
	label_text.reset(new Label());
	label_text->magnet_text = FW1_LEFT | FW1_VCENTER | FW1_NOWORDWRAP;
	label_text->docking = Dock::Left;
	title_bar.reset(new Dragger());
	title_bar->size = vec2(0, 28);
	title_bar->width_size = SizeType::MatchParentChildren;
	title_bar->docking = Dock::Top;
	//holder.reset(this);
	title_bar->target = this;
	title_bar->draw_color = false;   // drawn by the node itself
	//title_bar->draw_helper = true;
	title_bar->on_move = [canva, this](vec2, vec2 dt)
	{
		canva->on_move(this, dt);
	};

	if (type == WindowType::Node)
	{
		pos = node->pos;
		label_text->text = node->name;
		title_bar->padding = { 5, 0, 0, 0 };
	}

	if (type == WindowType::GraphIn)
	{
		pos = dynamic_cast<::FlowGraph::Graph*>(node)->pos_in;
		label_text->text = "graph input";
		title_bar->padding = { 5, 0, 5, 0 };
	}

	if (type == WindowType::GraphOut)
	{
		pos = dynamic_cast<::FlowGraph::Graph*>(node)->pos_out;
		label_text->text = "graph output";
		title_bar->padding = { 5, 0, 5, 0 };
	}

	Base::add_child(title_bar);
	//title_bar->margin = {};
	minimal_size = { 50, 50 };
	
	title_bar->add_child(label_text);
	contents_left.reset(new Base());
	contents_left->docking = Dock::Left;
	contents_left->padding = { 5, 0, 5, 5 };
	contents_left->width_size = SizeType::MatchChildren;
	contents_left->height_size = SizeType::MatchChildren;
	contents_left->y_type = PosYType::Top;
	contents_right.reset(new Base());
	//  contents_right->docking = Dock::Left;
//   if (type == WindowType::GraphIn)
	contents_right->docking = Dock::Right;
	contents_preview.reset(new Base());
	contents_preview->docking = Dock::Left;
	contents_preview->padding = { 5, 0, 5, 5 };
	//	preview->width_size = SizeType::Square;
	//	preview->height_size = SizeType::MatchParent;
	contents_preview->size = { 64, 64 };
	contents_preview->y_type = PosYType::Top;
	contents_preview->x_type = PosXType::Center;
	contents_preview->width_size = SizeType::MatchChildren;
	contents_preview->height_size = SizeType::MatchChildren;
	visual_graph = dynamic_cast<VisualGraph*>(node);
	if (visual_graph && type != WindowType::GraphIn) // input side never shows the editor/preview
	{
		auto p = visual_graph->create_editor_window();

		if (p)
		{
			contents_preview->add_child(p);
			contents_right->docking = Dock::Left;
		}
	}

	/*  preview.reset(new base());
	  preview->docking = Dock::Top;
	  preview->padding = { 5, 0, 5, 5 };
	  preview->size = { 64, 64 };
	  preview->y_type = PosYType::Top;
	  preview->x_type = PosXType::Center;
	  preview->draw_helper = true;
	  contents_preview->add_child(preview);*/
	  // contents_preview->visible = false;
	contents_right->padding = { 5, 0, 5, 0 };
	contents_right->width_size = SizeType::MatchChildren;
	contents_right->height_size = SizeType::MatchChildren;
	contents_right->y_type = PosYType::Top;
	Base::add_child(contents_left);

	if (type != WindowType::GraphIn)
		Base::add_child(contents_preview);

	Base::add_child(contents_right);

	if (type == WindowType::GraphIn)
	{
		contents_preview->docking = Dock::Right;
		Base::add_child(contents_preview);
	}

	width_size = SizeType::MatchChildren;
	height_size = SizeType::MatchChildren;
	//	contents_left->draw_helper = true;
	//contents_right->draw_helper = true;
}

GUI::Elements::FlowGraph::LinkItem::ptr GUI::Elements::FlowGraph::ComponentWindow::add_input(::FlowGraph::Parameter* p)
{
	Label::ptr info(new Label());
	info->text = p->name;
	info->magnet_text = FW1_LEFT | FW1_VCENTER | FW1_NOWORDWRAP;
	info->docking = Dock::Left;
	Base::ptr l(new Base());
	l->docking = Dock::Top;
	l->margin = { 0, 3, 0, 0 };
	l->width_size = SizeType::MatchChildren;
	l->height_size = SizeType::MatchChildren;
	l->x_type = PosXType::Left;
	//	l->draw_helper = true;
	LinkItem::ptr link(new LinkItem());
	link->docking = Dock::Left;
	link->width_size = SizeType::Fixed;
	link->height_size = SizeType::Fixed;
	link->size = { 16, 16 };
	l->add_child(link);
	l->add_child(info);
	contents_left->add_child(l);
	link->p = p;
	link->type = LinkType::LinkIn;
	link->update();
	link->line = l;
	link->can_delete = type != WindowType::Node;
	return link;
}

GUI::Elements::FlowGraph::LinkItem::ptr GUI::Elements::FlowGraph::ComponentWindow::add_output(::FlowGraph::Parameter* p)
{
	Base::ptr l(new Base());
	l->docking = Dock::Top;
	l->margin = { 0, 3, 0, 0 };
	l->width_size = SizeType::MatchChildren;
	l->height_size = SizeType::MatchChildren;
	l->x_type = PosXType::Right;
	LinkItem::ptr link(new LinkItem());
	link->docking = Dock::Right;
	link->width_size = SizeType::Fixed;
	link->height_size = SizeType::Fixed;
	link->size = { 16, 16 };
	l->add_child(link);

	if (!p->name.empty())
	{
		Label::ptr info(new Label());
		info->text = p->name;
		info->magnet_text = FW1_LEFT | FW1_VCENTER | FW1_NOWORDWRAP;
		info->docking = Dock::Right;
		l->add_child(info);
	}

	contents_right->add_child(l);
	link->p = p;
	link->type = LinkType::LinkOut;
	link->update();
	link->can_delete = type != WindowType::Node;
	link->line = l;
	return link;
}
/*
LinkItem::ptr GUI::Elements::FlowGraph::ComponentWindow::remove_input(::FlowGraph::Parameter*p)
{
	canva->links[p]->remove_from_parent();
	canva->links[p] = nullptr;
}

LinkItem::ptr GUI::Elements::FlowGraph::ComponentWindow::remove_output(::FlowGraph::Parameter*p)
{
	canva->links[p]->remove_from_parent();
	canva->links[p] = nullptr;
}
*/
void GUI::Elements::FlowGraph::ComponentWindow::on_touch()
{
	Base::on_touch();

	if (!selected)
		canva->on_select(this);

	to_front();
}

void GUI::Elements::FlowGraph::ComponentWindow::on_pos_changed(const vec2& r)
{
	Base::on_pos_changed(r);

	if (type == WindowType::Node)
		node->pos = pos.get();

	if (type == WindowType::GraphIn)
		dynamic_cast<::FlowGraph::Graph*>(node)->pos_in = pos.get();

	if (type == WindowType::GraphOut)
		dynamic_cast<::FlowGraph::Graph*>(node)->pos_out = pos.get();
}

bool GUI::Elements::FlowGraph::ComponentWindow::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
{
	if (button == MouseButton::Right)
	{
		if (action == MouseAction::Up)
		{
			MenuList::ptr menu(new MenuList());

			if (type == WindowType::GraphIn)
				menu->add_item("add input")->on_click = [this](MenuListElement::ptr e)
			{
				node->register_input(/*::FlowGraph::data_types::INT,*/ "ololo");
			};

			if (type == WindowType::GraphOut)
				menu->add_item("add output")->on_click = [this](MenuListElement::ptr e)
			{
				node->register_output(/*::FlowGraph::data_types::INT, */"ololo");
			};

			if (type == WindowType::Node && dynamic_cast<::FlowGraph::Graph*>(node))
				menu->add_item("edit in new tab")->on_click = [this](MenuListElement::ptr e)
			{
				//node->register_output(::FlowGraph::data_types::INT, "ololo");
				canva->main_manager->add_graph(canva->g->get_ptr<::FlowGraph::Graph>(), node->get_ptr<::FlowGraph::Graph>());
			};

			/*
			menu->add_item("ololo2");
			menu->add_item("ololo3");*/
			menu->pos = pos;// -vec2(render_bounds->pos);

			  menu->self_open(user_ui); 
		}

		return true;
	}

	return false;
}

void GUI::Elements::FlowGraph::ComponentWindow::think(float dt)
{
	if (type == WindowType::Node)
		pos = node->pos;

	if (type == WindowType::GraphIn)
		pos = dynamic_cast<::FlowGraph::Graph*>(node)->pos_in;

	if (type == WindowType::GraphOut)
		pos = dynamic_cast<::FlowGraph::Graph*>(node)->pos_out;
}
