module GUI:EditText;
import :DockBase;
import :TabControl;
import :Window;
import :Renderer;

void GUI::Elements::DockBase::draw_after(Context& c)
{
	if (virt->visible.get() && virt_base->get_parent())
		c.renderer->draw_virtual(virt, c);
}


void GUI::Elements::DockBase::on_drop_move(DragNDropPackage::ptr e, vec2 p)
{
	virt->docking = get_docking(p);
	virt->pos = p - vec2(render_bounds->pos);
	virt->visible = virt->docking.get() != Dock::None;
	// on_drop(e, p);
}

bool GUI::Elements::DockBase::on_drop(DragNDropPackage::ptr e, vec2 p)
{

	Dock d = get_docking(p);

	if (d == Dock::Fill)
		get_tabs()->add_button(e->element.lock()->get_ptr<TabButton>());
	else if (d == Dock::None)
	{
		Window::ptr w(new Window);
		w->pos = p;
		w->size = { 200, 200 };
		user_ui->add_child(w);
		DockBase::ptr dock(new DockBase);
		w->add_child(dock);
		auto el = e->element.lock()->get_ptr<TabButton>();
		dock->get_tabs()->add_button(el);
		dock->get_tabs()->remove_if_empty = true;
		auto ww = w.get();
		auto ui = user_ui;
		dock->on_empty.register_handler(w.get(), [ww, ui](bool)
			{
				ui->add_task([ww] {   ww->close(); });
			});
	}

	//get_tabs()->add_button(e->element.lock()->get_ptr<tab_button>());
	else
	{
		auto tab = e->element.lock();
		if (tab)
			get_dock(d)->get_tabs()->add_button(tab->get_ptr<TabButton>());
		//		get_dock(d)->get_tabs()->;
	}

	return true;
}

void GUI::Elements::DockBase::on_drop_leave(DragNDropPackage::ptr p)
{

	virt_base->remove_from_parent();

}

void GUI::Elements::DockBase::on_drop_enter(DragNDropPackage::ptr p)
{
	virt->size = vec2(render_bounds->size) / 4;
	add_child(virt_base);
}

bool GUI::Elements::DockBase::can_accept(DragNDropPackage::ptr package)
{
	return package->name == "tab_button";
}

GUI::Elements::DockBase::DockBase()
{
	virt_base.reset(new Base());
	virt_base->docking = Dock::Fill;
	docking = Dock::Fill;
	size = { 50, 50 };
	virt.reset(new Base());
	virt->size = { 50, 50 };
	virt_base->clickable = false;
	virt->clickable = false;
	//virt_base->visible = false;
	virt_base->add_child(virt);
}

GUI::Dock GUI::Elements::DockBase::get_docking(vec2 p)
{
	p -= vec2(render_bounds->pos);

	if (p.x < render_bounds->w / 4)
		return Dock::Left;
	else if (p.x > 3 * render_bounds->w / 4)
		return Dock::Right;
	else if (p.y < render_bounds->h / 4)
		return Dock::Top;
	else if (p.y > 3 * render_bounds->h / 4)
		return Dock::Bottom;
	else if ((p.x < 2.5f * render_bounds->w / 4)
		&& (p.x > 1.5f * render_bounds->w / 4)
		&& (p.y < 2.5f * render_bounds->h / 4)
		&& (p.y > 1.5f * render_bounds->h / 4))
		return Dock::Fill;
	else
		return Dock::None;
}

GUI::Elements::DockBase::ptr GUI::Elements::DockBase::get_dock(Dock d)
{
	/* auto fun = [this](dock d)->GUI::Elements::DockBase::ptr &
	 {
		 if (d == Dock::Left)
		 {
			 return left;
		 }
		 else if (d == Dock::Right)
		 {
			 return right;
		 }
		 else if (d == Dock::Top)
		 {
			 return top;
		 }
		 else //if (d == Dock::Bottom)
		 {
			 return bottom;
		 }
	 };*/
	GUI::Elements::DockBase::ptr res;// = fun(d);

	if (!res)
	{
		res.reset(new DockBase());
		res->docking = d;
		res->size = vec2(render_bounds->size) / 4;
		res->original = false;
		add_child(res);
	}

	if (!res->has_parent())
		add_child(res);

	return res;
}

GUI::Elements::TabControl::ptr GUI::Elements::DockBase::get_tabs()
{
	if (!tabs)
	{
		tabs.reset(new GUI::Elements::TabControl());
		tabs->docking = Dock::Fill;
		tabs->remove_if_empty = true;
		add_child(tabs);
	}

	if (!tabs->has_parent())
		add_child(tabs);

	return tabs;
}


void GUI::Elements::DockBase::remove_child(Base::ptr obj)
{
	Base::remove_child(obj);
	bool need_test = false;

	if (std::dynamic_pointer_cast<DockBase>(obj))
		need_test = true;
	else if (std::dynamic_pointer_cast<TabControl>(obj))
		need_test = true;

	auto obj_tab = std::dynamic_pointer_cast<DockBase>(obj);

	if (!original && need_test)
	{
		for (auto it = childs.rbegin(); it != childs.rend(); ++it)
		{
			auto elem = std::dynamic_pointer_cast<DockBase>(*it);

			if (elem)
			{
				if (obj->docking == Dock::Fill)
					elem->docking = Dock::Fill;

				return;
			}
		}

		if (!tabs || !tabs->get_parent())
		{
			on_empty(true);
			remove_from_parent();
		}
	}

	else if (childs.empty())     on_empty(true);
}

void GUI::Elements::DockBase::on_dock_changed(const Dock& r)
{
	Base::on_dock_changed(r);
	update_resizer();
}

void GUI::Elements::DockBase::update_resizer()
{
	if (docking == Dock::Fill)
	{
		if (sizer)
			sizer->remove_from_parent();

		return;
	}

	if (!sizer)
	{
		sizer.reset(new Resizer());
		add_child(sizer);
	}

	sizer->dir = to_direction(invert(docking.get()));
	//	sizer->size = { 2, 2 };
	sizer->target = this;
	sizer->docking = invert(docking.get());
}
