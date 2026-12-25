module GUI:ValueBox;
import :Renderer;


namespace GUI
{
    namespace Elements
    {

        Button::ptr ValueBox::create_less_button()
        {
            Button::ptr silver_image(new Button);
            silver_image->skin = Skin::get().tab_button;
            /*	silver_image->skin.Normal = Texture("ui/btn_less2.png");
            	silver_image->skin.Hover = Texture("ui/btn_less1.png");
            	silver_image->skin.Pressed = Texture("ui/btn_less0.png");*/
            silver_image->margin =
            { 3, 3, 3, 3 };
            silver_image->get_label()->visible = false;
            silver_image->docking = GUI::Dock::Left;
            silver_image->width_size = SizeType::Fixed;
            silver_image->height_size = SizeType::Fixed;
            silver_image->size = silver_image->skin.normal.texture.get_size();
            return silver_image;
        }

        Button::ptr ValueBox::create_more_button()
        {
            Button::ptr silver_image(new Button);
            silver_image->skin = Skin::get().tab_button;
            /*	silver_image->skin.Normal = Texture("ui/btn_less2.png");
            	silver_image->skin.Hover = Texture("ui/btn_less1.png");
            	silver_image->skin.Pressed = Texture("ui/btn_less0.png");
            	*/
            /*silver_image->pressed_texture.tc = float4(1, 0, 0, 1);
            silver_image->hover_texture.tc = float4(1, 0, 0, 1);
            silver_image->normal_texture.tc = float4(1, 0, 0, 1);
            */
            silver_image->margin =
            { 3, 3, 3, 3 };
            silver_image->get_label()->visible = false;
            silver_image->docking = GUI::Dock::Right;
            silver_image->width_size = SizeType::Fixed;
            silver_image->height_size = SizeType::Fixed;
            silver_image->size = silver_image->skin.normal.texture.get_size();
            return silver_image;
        }

        bool ValueBox::on_wheel(MouseWheel type, float value, float2 pos)
        {
            if (value > 0)
                plus_butt->on_click(minus_butt);

            if (value < 0)
                minus_butt->on_click(minus_butt);

            return true;
        }

        void ValueBox::think(float dt)
        {
            cur_time += dt;

            if (minus_butt->is_pressed() || plus_butt->is_pressed())
            {
                if (cur_time > 0.5)
                {
                    inner_time += dt;

                    if (inner_time > 0.1)
                    {
                        if (minus_butt->is_pressed())
                            minus_butt->on_click(minus_butt);

                        if (plus_butt->is_pressed())
                            plus_butt->on_click(minus_butt);

                        inner_time = 0;
                    }
                }

                else
                    inner_time = 0;
            }

            else
                cur_time = 0;

            if (current_value > max_good_value)
                info->color = float4(1, 0, 0, 200 / 255.0f);
            else
                info->color = float4(0, 0, 0, 200 / 255.0f);
        }

        ValueBox::ValueBox()
        {
            clickable = true;
            thinkable = true;
            minus_butt = create_less_button();
            plus_butt = create_more_button();
            plus_butt->click_style = Button::ClickStyles::Immediately;
            minus_butt->click_style = Button::ClickStyles::Immediately;
            //minus_butt->size=minus_butt->size.get()/2;
            //plus_butt->size=plus_butt->size.get()/2;
            height_size = SizeType::MatchChildren;
            size =
            { 110, 0 };
            add_child(minus_butt);
            add_child(plus_butt);
            Image::ptr counter(new Image());
            counter->texture = Skin::get().default_edit_box.normal;
            //  counter->texture.padding =
            // { 10, 10, 10, 10 };
            counter->size =
            { 10, 24 };
            counter->docking = Dock::Fill;
            counter->height_size = SizeType::Fixed;
            add_child(counter);
            info.reset(new Label);
            info->text = "";
            info->docking = Dock::Fill;
            info->color = {0, 0, 0, 200};
            counter->add_child(info);
            //   add_child(info);
            minus_butt->on_click = [this](Button::ptr)
            {
                if (current_value > min_value)current_value--;

                on_change(current_value, this);
            };
            plus_butt->on_click = [this](Button::ptr)
            {
                if (current_value < max_value)current_value++;

                on_change(current_value, this);
            };
        }
    }
}