module GUI:Button;
import :Label;
import :Renderer;

namespace GUI
{
    namespace Elements
    {

        void Button::draw(Context& c)
        {
            if (background_style == ViewStyle::Default)
            {
                //skin->draw(this, c);
                GUI::Texture t = is_pressed() ? skin.pressed : is_hovered() ? skin.hover : skin.normal;
                t.mul_color.w *= control_opacity(c);
                c.renderer->draw(c, t, get_render_bounds());
            }

            if (background_style == ViewStyle::Flat)
            {
                //skin->draw(this, c);
                if (is_pressed())
                    c.renderer->draw_color(c, float4(1, 1, 1, 0.1), get_render_bounds());
                else if (is_hovered())
                    c.renderer->draw_color(c, float4(1, 1, 1, 0.3), get_render_bounds());

                //	else
                //	context.renderer->draw(c, skin.Normal, get_render_bounds());
            }

            label_text->color = pressed ? float4(200, 200, 200, 255) / 255.0f : float4(1, 1, 1, 1);
        }


        Button::Button()
        {
            auto& light = add_effect<LightOverlay>();
            light.reveal = true;
            light.border = true;
            light.ripple = true;
            light.radius = 3.0f;
            clickable = true;
            clip_child = true;
            label_text.reset(new Label());
            label_text->text = "click me!";
            label_text->docking = Dock::Fill;
            label_text->magnet_text = FW1_CENTER | FW1_VCENTER | FW1_NOWORDWRAP;
            add_child(label_text);
            padding = {3, 3, 3, 3};
            im.reset(new Image());
            im->size = {25, 25};
            im->docking = Dock::Left;
            im->visible = false;
            add_child(im);
            skin = Skin::get().default_button;
        }

        bool Button::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
        {
            Base::on_mouse_action(action, button,  pos);

            if (button != MouseButton::Left)
                return true;

            label_text->pos = pressed ? vec2(1, 1) : vec2(0, 0);

            if (click_style == ClickStyles::Default)
            {
                if (action == MouseAction::Up)
                {
                    on_click(get_ptr<GUI::Elements::Button>());
                }
            }

            else if (click_style == ClickStyles::Immediately)
            {
                if (action == MouseAction::Down)
                {
                    on_click(get_ptr<GUI::Elements::Button>());
                }
            }

            return true;
        }

        void Button::on_bounds_changed(const rect& r)
        {
            Base::on_bounds_changed(r);
            //label_text->size = vec2(label_text->size->x,80);
        }



        Label::ptr Button::get_label()
        {
            return label_text;
        }

        Image::ptr Button::get_image()
        {
            return im;
        }

        void Button::set_icon(std::string name)
        {
            label_text->visible = false;
            im->visible = false;

            if (!vec_icon)
            {
                vec_icon = std::make_shared<VectorIcon>();
                vec_icon->docking = Dock::Fill;
                add_child(vec_icon);
            }
            vec_icon->set_icon(std::move(name));
        }

    }

}