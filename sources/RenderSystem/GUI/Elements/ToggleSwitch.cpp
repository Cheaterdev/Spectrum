module GUI:ToggleSwitch;
import :Renderer;

namespace GUI
{
    namespace Elements
    {
        ToggleSwitch::ToggleSwitch()
            : checked([this](const bool& v){ on_toggle(v); })
        {
            clickable    = true;
            width_size   = SizeType::Fixed;
            height_size  = SizeType::Fixed;
            size         = {44, 24};
            thinkable    = true;
        }

        void ToggleSwitch::think(float dt)
        {
            float target = checked.get() ? 1.0f : 0.0f;
            float delta  = target - thumb_t;

            if (delta != 0.0f)
            {
                float step = anim_speed * dt;
                if (step >= std::abs(delta))
                    thumb_t = target;
                else
                    thumb_t += (delta > 0.0f ? step : -step);
            }
        }

        void ToggleSwitch::draw(Context& c)
        {
            if (!initialized)
            {
                thumb_t     = checked.get() ? 1.0f : 0.0f;
                initialized = true;
            }

            rect b = get_render_bounds();
            float s = c.scale;

            // track: option_normal stretched, tinted off→on color
            GUI::Texture track_tex = Skin::get().default_option_box.normal;
            track_tex.mul_color = {
                color_off.x + (color_on.x - color_off.x) * thumb_t,
                color_off.y + (color_on.y - color_off.y) * thumb_t,
                color_off.z + (color_on.z - color_off.z) * thumb_t,
                1.0f
            };
            track_tex.padding = {9,9,9,9};
            c.renderer->draw(c, track_tex, b);

            // thumb: option_checked (round filled circle), sliding left↔right
            float pad      = 2.0f * s;
            float thumb_sz = b.size.y - pad * 2.0f;
            float travel   = b.size.x - thumb_sz - pad * 2.0f;

            rect thumb;
            thumb.pos.x  = b.pos.x + pad + thumb_t * travel;
            thumb.pos.y  = b.pos.y + pad;
            thumb.size.x = thumb_sz;
            thumb.size.y = thumb_sz;
            c.renderer->draw(c, Skin::get().default_option_box.checked, thumb);
        }

        bool ToggleSwitch::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
        {
            if (button == MouseButton::Left && action == MouseAction::Up)
            {
                if (allow_uncheck || !checked.get())
                    checked = !checked.get();
            }
            return true;
        }
    }
}
