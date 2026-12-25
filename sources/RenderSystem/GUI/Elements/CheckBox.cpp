module GUI:CheckBox;

import :Renderer;

namespace GUI
{
	namespace Elements
	{

		void CheckBox::draw(Context& c)
		{
			if (is_checked())
				c.renderer->draw(c, skin.checked, get_render_bounds());
			else
				c.renderer->draw(c, skin.normal, get_render_bounds());

			//   context.renderer->draw(this, c);
		}

		CheckBox::CheckBox() : checked(std::bind(&CheckBox::on_check_changed, this, std::placeholders::_1))
		{
			size = { 20, 20 };
			height_size = SizeType::Fixed;
			width_size = SizeType::Fixed;
			clickable = true;
			clip_child = true;
			padding = { 5, 5, 5, 5 };
			skin = Skin::get().default_check_box;
		}
		CheckBox::CheckBox(Variable<bool> & p):CheckBox()
		{
			set_checked(p);
			on_check = [&p](bool v) {
				p = v;
			};
		}
        bool CheckBox::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
        {
            Base::on_mouse_action(action, button, pos);
            //label_text->pos = pressed ? vec2(1, 1) : vec2(0, 0);

            if (action == MouseAction::Up)
            {
                //if (on_click)
                //	on_click();
                if (allow_uncheck || !checked.get())
                    checked = !checked.get();
            }

            return true;
        }

        void CheckBox::on_bounds_changed(const rect& r)
        {
            Base::on_bounds_changed(r);
            //label_text->size = vec2(label_text->size->x,80);
        }

        void CheckBox::on_check_changed(const bool& r)
        {
            if (on_check_internal)
                on_check_internal(r);

            if (on_check)
                on_check(r);
        }

        bool CheckBox::is_checked()
        {
            return checked.get();
        }

        void CheckBox::set_checked(bool value)
        {
            checked = value;
        }
    }
}