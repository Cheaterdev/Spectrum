module GUI:FlowGraph.Comment;

import :FlowGraph.Canvas;
import :Renderer;


bool GUI::Elements::FlowGraph::Comment::test(vec2 from, vec2 to)
{
    rect t = intersect(rect(from, to - from), rect(pos.get(), size.get()));
    return t.size.x > 0 && t.size.y > 0;
}

bool GUI::Elements::FlowGraph::Comment::test(vec2 at)
{
    return at.x > pos->x && (at.x < pos->x + size->x) && at.y > pos->y && (at.y < pos->y + size->y);
}

void GUI::Elements::FlowGraph::Comment::on_child_touched(Base::ptr child)
{
    if (child == title_bar)
        on_touch();
}

bool GUI::Elements::FlowGraph::Comment::test_full(vec2 from, vec2 to)
{
    return (pos->x >= from.x && pos->x + size->x < to.x) && (pos->y >= from.y && pos->y + size->y < to.y);
}

void GUI::Elements::FlowGraph::Comment::draw(Context& c)
{
   c.renderer->draw(c, Skin::get().flow_comment.active, get_render_bounds());
}

GUI::Elements::FlowGraph::Comment::Comment(Canvas* canva, ::FlowGraph::Window* wnd)
{
    thinkable = true;
    this->wnd = wnd;
    this->canva = canva;
    pos = wnd->pos;
    size = wnd->size;
    margin = { 20, 20, 20, 20 };
    clickable = false;
    clip_child = true;
    label_text.reset(new Label());
    label_text->text = "textures ";
    label_text->magnet_text = FW1_LEFT | FW1_VCENTER | FW1_NOWORDWRAP;
    label_text->docking = Dock::Fill;
    label_text->font_size = FontSizes::big;
    title_bar.reset(new Dragger());
    title_bar->size = vec2(0, 25);
    //title_bar->width_size = SizeType::MatchParent;
    title_bar->docking = Dock::Top;
    //holder.reset(this);
    title_bar->target = this;
    title_bar->draw_color = false;   // drawn by the comment itself
    //title_bar->draw_helper = true;
    title_bar->on_move = [canva, this](vec2, vec2 dt)
    {
        canva->on_move(this, dt);
    };
    title_bar->on_start_drag = [canva, this]()
    {
        canva->on_start_drag(this);
    };
    title_bar->on_end_drag = [canva, this]()
    {
        inner_components.clear();
    };
    Base::add_child(title_bar);
    //title_bar->margin = {};
    title_bar->padding = { 5, 0, 0, 0 };
    minimal_size = { 50, 50 };
    close_button.reset(new Button());
    close_button->size = { 25, 25 };
    close_button->padding = { 0, 0, 0, 0 };
    close_button->background_style = Button::ViewStyle::NoBackground;
    close_button->set_icon("close");
    close_button->padding = { 5, 5, 5, 5 };
    close_button->docking = Dock::Right;
    close_button->on_click = [this, wnd](Button::ptr)
    {
       wnd->remove();
    };
    title_bar->add_child(close_button);
    title_bar->add_child(label_text);
    //	contents_left->draw_helper = true;
    //contents_right->draw_helper = true;
}


void GUI::Elements::FlowGraph::Comment::on_pos_changed(const vec2& r)
{
    Base::on_pos_changed(r);
    wnd->pos = pos.get();
}

void GUI::Elements::FlowGraph::Comment::on_size_changed(const vec2& r)
{
    Base::on_size_changed(r);
    wnd->size = size.get();
}

void GUI::Elements::FlowGraph::Comment::on_touch()
{
    Base::on_touch();

    if (!selected)
        canva->on_select(nullptr);

   to_front(); 
}

void GUI::Elements::FlowGraph::Comment::think(float dt)
{
    pos = wnd->pos;
    size = wnd->size;
}
