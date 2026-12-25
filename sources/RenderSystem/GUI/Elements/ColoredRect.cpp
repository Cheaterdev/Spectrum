module GUI:ColoredRect;
import :Renderer;

namespace GUI
{
	namespace Elements
	{

		void ColoredRect::draw(Context& c)
		{
			c.renderer->draw_color(c, color, get_render_bounds());
		}
	}

}