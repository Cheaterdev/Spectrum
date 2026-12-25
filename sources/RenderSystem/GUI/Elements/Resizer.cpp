module GUI:Resizer;
import :Base;
import :Dragger;

//#include "Resizer.h"
 namespace GUI
{
    namespace Elements
    {
        Direction to_direction(Dock d)
        {
            if (d == Dock::Left)
                return Direction::Left;

            if (d == Dock::Right)
                return Direction::Right;

            if (d == Dock::Top)
                return Direction::Top;

            if (d == Dock::Bottom)
                return Direction::Bottom;

            return Direction::Left;
        }

        Dock invert(Dock d)
        {
            if (d == Dock::Left)
                return Dock::Right;

            if (d == Dock::Right)
                return Dock::Left;

            if (d == Dock::Top)
                return Dock::Bottom;

            if (d == Dock::Bottom)
                return Dock::Top;

            return Dock::Left;
        }

    }
}
bool GUI::Elements::Resizer::on_mouse_move(vec2 pos)
{
    if (!dragging) return true;

    auto real_target = target;

    if (!real_target)
        return false;

    rect bounds_ptr = rect(real_target->pos.get(), real_target->size.get());
    vec2 delta = (pos - start_pos) / real_target->result_scale;

    if (static_cast<int>(dir)& static_cast<int>(Direction::Left))
    {
        bounds_ptr.x = orig_pos.x + delta.x;
        bounds_ptr.w = orig_size.x - delta.x;

        if (bounds_ptr.w < real_target->minimal_size.x)
        {
            bounds_ptr.x = orig_pos.x + orig_size.x - real_target->minimal_size.x;
        }

        real_target->width_size = SizeType::Fixed;
    }

    if (static_cast<int>(dir)& static_cast<int>(Direction::Top))
    {
        bounds_ptr.y = orig_pos.y + delta.y;
        bounds_ptr.h = orig_size.y - delta.y;

        if (bounds_ptr.h < real_target->minimal_size.y)
        {
            bounds_ptr.y = orig_pos.y + orig_size.y - real_target->minimal_size.y;
        }

           real_target->height_size = SizeType::Fixed;
    }

    if (static_cast<int>(dir)& static_cast<int>(Direction::Right))
    {
        bounds_ptr.w = std::max(real_target->minimal_size.x, orig_size.x + delta.x);

           real_target->width_size = SizeType::Fixed;
    }

    if (static_cast<int>(dir)& static_cast<int>(Direction::Bottom))
    {
        bounds_ptr.h = std::max(real_target->minimal_size.y, orig_size.y + delta.y);
         real_target->height_size = SizeType::Fixed;
    }

    real_target->pos = vec2(bounds_ptr.pos);
    real_target->size = vec2(bounds_ptr.size);
    return true;
}

void GUI::Elements::Resizer::on_mouse_leave(vec2)
{
    cursor = CursorStyle::Arrow;
}

void GUI::Elements::Resizer::on_mouse_enter(vec2)
{
    if (dir == Direction::LeftTop || dir == Direction::RightBottom)
        cursor = CursorStyle::NWSE;

    if (dir == Direction::LeftBottom || dir == Direction::RightTop)
        cursor = CursorStyle::NESW;

    if (dir == Direction::Left || dir == Direction::Right)
        cursor = CursorStyle::WE;

    if (dir == Direction::Top || dir == Direction::Bottom)
        cursor = CursorStyle::NS;
}

GUI::Elements::Resizer::Resizer()
{
    size = {5, 5 };
    //	draw_helper = true;
}
