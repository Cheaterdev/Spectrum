module GUI:Image;
import :Renderer;


namespace GUI
{
    namespace Elements
    {
        Image::Image()
        {
            clickable = false;
        }

        void Image::draw(Context& c)
        {
            c.renderer->draw(c, texture, get_render_bounds());
        }

    }

}