module GUI:CircleSelector;
import :Image;
import :Skin;


namespace GUI
{
	namespace Elements
	{
		CircleSelector::CircleSelector()
		{
			draw_helper = true;

			center.reset(new Image);

			center->size = {7,7 };
			center->pos = { 10,10 };
		//	center->draw_helper = true;
			center->clickable = false;

			center->texture = Skin::get().default_circle_selector.inner;
			texture = Skin::get().default_circle_selector.main;
			add_child(center);
			clickable = true;
			//catch_clicks = true;
			size = { 64,64 };
			width_size = GUI::SizeType::Fixed;
			height_size = GUI::SizeType::Fixed;
		}

		bool CircleSelector::on_mouse_move(vec2 pos)
		{
			if (movable)
			{
				vec2 delta = pos - get_render_bounds().pos;

				delta -= float2( get_render_bounds().size) / 2;

				float l = delta.length();
				if (l > size->y / 2)
				{
					delta *= (size->y / 2)/l;
				}

				float2 value = delta + float2(get_render_bounds().size) / 2;
				center->pos = value- center->size.get()/2;
				on_change(delta/ (float2(get_render_bounds().size) / 2));
			}

			return true;
		}

		bool CircleSelector::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
		{
			if (action == MouseAction::Down && button == MouseButton::Left)

			{
				set_movable(true); movable = true;
			}
			if (action != MouseAction::Down && button == MouseButton::Left)
			{
				set_movable(false); movable = false;
			}
			return true;
		}

		void CircleSelector::set_value(float2 value)
		{
			center->pos = value*size.get() + size.get() / 2 - center->size.get() / 2;
			on_change(value);
		}

	}
}
