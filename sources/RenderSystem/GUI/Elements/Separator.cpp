module GUI:Separator;
import :Renderer;

namespace GUI
{
    namespace Elements
    {
        Separator::Separator(Orientation o)
        {
            orient  = o;
            clickable = false;

            if (o == Orientation::Horizontal)
            {
                docking     = Dock::Top;
                height_size = SizeType::Fixed;
                size        = {0, thickness};
            }
            else
            {
                docking    = Dock::Left;
                width_size = SizeType::Fixed;
                size       = {thickness, 0};
            }
        }

        void Separator::draw(Context& c)
        {
            rect b = get_render_bounds();

            if (orient == Orientation::Horizontal)
                b.size.y = thickness * c.scale;
            else
                b.size.x = thickness * c.scale;

            c.renderer->draw_color(c, color, b);
        }
    }
}
