module GUI:Tooltip;
import :Renderer;

namespace GUI
{
    namespace Elements
    {
        // ---- TooltipWidget ----

        TooltipWidget::TooltipWidget()
        {
            clickable    = false;
            docking      = Dock::None;
            x_type       = PosXType::Left;
            y_type       = PosYType::Top;
            width_size   = SizeType::MatchChildren;
            height_size  = SizeType::MatchChildren;
            visible      = false;
            padding      = {6, 4, 6, 4};

            background.reset(new ColoredRect());
            background->color       = {0.12f, 0.12f, 0.12f, 0.95f};
            background->docking     = Dock::Fill;
            add_child(background);

            text_label.reset(new Label());
            text_label->color       = {1, 1, 1, 1};
            text_label->docking     = Dock::None;
            text_label->x_type      = PosXType::Left;
            text_label->y_type      = PosYType::Top;
            // FIXED: label sets its own size from its text; MATCH_CHILDREN would
            // measure its (nonexistent) children and collapse it to zero width.
            text_label->width_size  = SizeType::Fixed;
            text_label->height_size = SizeType::Fixed;
            text_label->magnet_text = FW1_LEFT | FW1_VCENTER | FW1_NOWORDWRAP;
            add_child(text_label);
        }

        void TooltipWidget::show(const std::string& text, vec2 screen_pos)
        {
            text_label->text = text;
            pos     = screen_pos;
            visible = true;
        }

        void TooltipWidget::hide()
        {
            visible = false;
        }

        // ---- TooltipManager ----

        TooltipManager::TooltipManager()
        {
            clickable  = false;
            thinkable  = true;
            docking    = Dock::None;
            visible    = false; // manager itself is invisible
        }

        void TooltipManager::on_add(Base* parent)
        {
            Base::on_add(parent);

            // attach the floating overlay directly to UserInterface (top level)
            auto ui = get_user_ui();
            if (ui)
            {
                overlay.reset(new TooltipWidget());
                ui->add_child(overlay);
            }
        }

        void TooltipManager::think(float dt)
        {
            auto ui = get_user_ui();
            if (!ui || !overlay) return;

            auto hovered_ptr = ui->get_hovered().lock();
            Base* hovered    = hovered_ptr.get();

            if (hovered != last_hovered)
            {
                last_hovered = hovered;
                timer        = 0.0f;
                if (shown)
                {
                    overlay->hide();
                    shown = false;
                }
            }

            if (!hovered || hovered->tooltip.empty())
            {
                if (shown) { overlay->hide(); shown = false; }
                return;
            }

            if (!shown)
            {
                timer += dt;
                if (timer >= delay)
                {
                    vec2 p = ui->get_mouse_pos() + vec2(14, 18);
                    overlay->show(hovered->tooltip, p);
                    overlay->to_front();
                    shown = true;
                    shown_text = hovered->tooltip;
                }
            }
            else
            {
                // An element can change its tooltip while hovered (EditText
                // shows the diagnostic under the cursor).
                if (hovered->tooltip != shown_text)
                {
                    overlay->show(hovered->tooltip, ui->get_mouse_pos() + vec2(14, 18));
                    shown_text = hovered->tooltip;
                }

                // keep following cursor while shown
                overlay->pos = ui->get_mouse_pos() + vec2(14, 18);
            }
        }
    }
}
