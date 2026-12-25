module GUI:HorizontalLayout;
import :Renderer;




sizer GUI::Elements::BoxLayouts::Horizontal::update_layout(sizer r, float scale)
{
    return Base::update_layout(r, scale);
    /*if (!need_update_layout)
    {
    	for (auto c : childs)
    		c->update_layout();
    	return;
    }

    rect bounds = render_bounds.get();


    bounds.x += padding->left;
    bounds.y += padding->top;
    bounds.w -= padding->right + padding->left;
    bounds.h -= padding->bottom + padding->top;
    rect orig_bounds = bounds;

    for (auto &c : childs)
    {
    	if (!c->visible)
    		continue;

    	const sizer &m = c->margin;
    	rect new_bounds = c->render_bounds.get();


    	if (c->docking == Dock::Left || c->docking == Dock::Top)
    	{
    		new_bounds = { bounds.x + m.left, bounds.y + m.top, c->size->x, bounds.h - m.top - m.bottom };
    		float iWidth = m.left + m.right + c->size->x;
    		bounds.x += iWidth;
    		bounds.w -= iWidth;
    	}

    	if (c->docking == Dock::Right || c->docking == Dock::Bottom)
    	{
    		new_bounds = { (bounds.x + bounds.w) - c->size->x - m.right, bounds.y + m.top, c->size->x, bounds.h - m.top - m.bottom };
    		float iWidth = m.left + m.right + c->size->x;
    		bounds.w -= iWidth;
    	}

    	c->render_bounds = new_bounds;
    }
    for (auto &c : childs)
    {

    	if (!c->visible)
    		continue;
    	rect new_bounds = c->render_bounds.get();
    	const sizer &m = c->margin;

    	if ((c->docking == Dock::None))
    	{
    		new_bounds = { bounds.x + m.left, bounds.y + m.top, c->size->x, bounds.h - m.top - m.bottom };
    		float iWidth = m.left + m.right + c->size->x;
    		bounds.x += iWidth;
    		bounds.w -= iWidth;
    	}
    	c->render_bounds = new_bounds;
    }

    for (auto &c : childs)
    {
    	if (!c->visible)
    		continue;

    	if ((c->docking == Dock::Fill))
    	{
    		const sizer &m = c->margin;
    		c->render_bounds = { bounds.x + m.left, bounds.y + m.top, bounds.w - m.left - m.right, bounds.h - m.top - m.bottom };
    	}

    }		need_update_layout = false;
    for (auto c : childs)
    	c->update_layout();*/
}

void GUI::Elements::BoxLayouts::Horizontal::on_bounds_changed(const rect& r)
{
    Base::on_bounds_changed(r);
    //label_text->size = vec2(label_text->size->x,80);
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
