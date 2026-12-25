module GUI:Container;
import :Renderer;

namespace GUI
{



    void Elements::Container::on_bounds_changed(const rect& r)
    {
        recalculate();
    }
    void Elements::Container::recalculate()
    {
        float w = get_render_bounds().w;// -vert->size->x;
        float elem_size = std::min(128.0f, w);
        unsigned int best_count = math::clamp<unsigned int>(static_cast<unsigned int>(w / elem_size), 1u, static_cast<unsigned int>(elements.size()));
        elem_size = std::min(128.0f, (w - 20) / best_count);
        float offset = std::max<float>((w - elem_size * best_count) / (best_count + 1), 0);
        vec2 cursor = { offset, 0 };
        int c = 0;

        for (auto elem : elements)
        {
            c++;
            elem->pos = cursor;
            elem->size = { elem_size, elem_size };
            cursor.x += offset + elem_size;

            if (c == best_count)
            {
                cursor.x = offset;
                cursor.y += elem_size;
                c = 0;
            }
        }
    }

    void Elements::Container::remove_elements()
    {
        for (auto c : elements)
            ScrollContainer::remove_child(c);

        elements.clear();
    }

    void Elements::Container::add_child(Base::ptr obj)
    {
        obj->docking = Dock::Fill;
        Base::ptr c(new Base());
        c->size = { 50, 50 };
        c->padding = {2, 2, 2, 2};
        //		c->draw_helper = true;
        ScrollContainer::add_child(c);
        c->add_child(obj);
        elements.push_back(c);
        recalculate();
    }

    Elements::Container::Container()
    {
        contents->size = { 20, 20 };
        contents->width_size = SizeType::MatchChildren;
        contents->height_size = SizeType::MatchChildren;
        //padding = { 5, 5, 5, 5 };
    }

}