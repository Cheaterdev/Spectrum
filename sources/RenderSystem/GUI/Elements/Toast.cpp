module GUI:Toast;
import :Renderer;

namespace
{
    struct PendingToast
    {
        std::string                 text;
        GUI::Elements::ToastKind   kind;
        float                       seconds;
    };

    std::mutex                 pending_m;
    std::vector<PendingToast> pending;

    constexpr float fade_time = 0.4f;
    constexpr float slide_in  = 36.0f;   // px, the distance it arrives from
    constexpr float slide_out = 24.0f;   // px, the distance it leaves to
}

namespace GUI
{
    namespace Elements
    {
        // ---- ToastWidget ----

        ToastWidget::ToastWidget(const std::string& text, ToastKind kind, float seconds)
            : remaining(seconds), lifetime(seconds)
        {
            static const float4 accents[] = {
                float4(60, 120, 220, 255) / 255.0f,   // info
                float4(50, 160, 70, 255) / 255.0f,    // success
                float4(220, 150, 0, 255) / 255.0f,    // warning
                float4(210, 50, 50, 255) / 255.0f,    // error
            };
            accent = accents[std::clamp(int(kind), 0, 3)];

            clickable   = true;
            docking     = Dock::Top;
            height_size = SizeType::MatchChildren;
            margin      = { 0, 6, 0, 0 };
            // Frosted: the dark background below is translucent, so the blur of
            // what is behind the toast shows through it.
            add_effect<BackdropBlur>();
            // No padding: PARENT-docked children are placed inside it, and the
            // background and strip must reach the edges. The text's offset
            // comes from its own margins instead.
            padding     = { 0, 0, 0, 0 };

            // Background and strip follow the toast's size (MatchParent), which
            // also keeps them out of its fit-to-children height; counted, their
            // height fed back into the toast's and grew it to the window.
            background = std::make_shared<ColoredRect>();
            background->docking     = Dock::Parent;
            background->width_size  = SizeType::MatchParent;
            background->height_size = SizeType::MatchParent;
            add_child(background);

            strip = std::make_shared<ColoredRect>();
            strip->docking     = Dock::Parent;
            strip->x_type      = PosXType::Left;
            strip->width_size  = SizeType::Fixed;
            strip->height_size = SizeType::MatchParent;
            strip->size        = { 4, 0 };
            add_child(strip);

            message = std::make_shared<Label>();
            message->text        = text;
            message->docking     = Dock::Top;
            message->margin      = { 14, 8, 10, 8 };   // clear of the 4px strip
            message->x_type      = PosXType::Left;
            message->y_type      = PosYType::Top;
            // FIXED: label sizes itself from its text (see TooltipWidget).
            message->width_size  = SizeType::Fixed;
            message->height_size = SizeType::Fixed;
            message->magnet_text = FW1_LEFT | FW1_VCENTER | FW1_NOWORDWRAP;
            add_child(message);

            set_opacity(0);
        }

        void ToastWidget::set_opacity(float a)
        {
            // As a group the blur, background, strip and text fade together;
            // per-element alpha would let the strip show through the text
            // area and leave the blur at full strength.
            const bool group = user_ui && user_ui->fade_enabled;
            layer_opacity = group ? a : 1.0f;
            const float alpha = group ? 1.0f : a;

            background->color = float4(0.09f, 0.10f, 0.13f, 0.52f * alpha);
            strip->color      = float4(accent.x, accent.y, accent.z, alpha);
            message->color    = float4(1, 1, 1, alpha);
        }

        void ToastWidget::set_offset(float dx)
        {
            if (std::abs(dx - offset) < 0.05f)
                return;

            offset = dx;
            // Shifted by margins: the right one gives back what the left one
            // takes, so the width stays the same and only the position moves.
            margin = { dx, 6, -dx, 0 };
            // A margin change only flags the parent; without this the toast moves
            // but its children keep the positions of the last full layout.
            set_update_layout();
        }

        bool ToastWidget::on_mouse_action(MouseAction action, MouseButton button, vec2 pos)
        {
            Base::on_mouse_action(action, button, pos);
            if (button == MouseButton::Left && action == MouseAction::Up)
                remaining = std::min(remaining, fade_time);
            return true;
        }

        // ---- ToastManager ----

        void ToastManager::show(std::string text, ToastKind kind, float seconds)
        {
            std::lock_guard<std::mutex> guard(pending_m);
            // Nothing drains the queue until a manager is added; don't let an
            // app without one grow it forever.
            if (pending.size() < 64)
                pending.push_back({ std::move(text), kind, std::max(seconds, 2 * fade_time) });
        }

        ToastManager::ToastManager()
        {
            clickable = false;
            thinkable = true;
            docking   = Dock::None;
            visible   = false;   // the manager itself draws nothing
        }

        void ToastManager::on_add(Base* parent)
        {
            Base::on_add(parent);

            if (auto ui = get_user_ui())
            {
                stack = std::make_shared<Base>();
                stack->clickable   = false;
                stack->docking     = Dock::None;
                stack->x_type      = PosXType::Right;
                stack->y_type      = PosYType::Bottom;
                stack->width_size  = SizeType::Fixed;
                stack->height_size = SizeType::MatchChildren;
                stack->size        = { 360, 0 };
                stack->margin      = { 0, 0, 16, 16 };
                // The toasts slide in from beyond its right edge.
                stack->clip_child  = false;
                ui->add_child(stack);
            }
        }

        void ToastManager::think(float dt)
        {
            if (!stack) return;

            std::vector<PendingToast> incoming;
            {
                std::lock_guard<std::mutex> guard(pending_m);
                incoming.swap(pending);
            }

            for (auto& p : incoming)
            {
                auto t = std::make_shared<ToastWidget>(p.text, p.kind, p.seconds);
                stack->add_child(t);
                toasts.push_back(t);
            }
            if (!incoming.empty())
                stack->to_front();

            // Over the limit: the oldest start fading out now.
            for (size_t i = 0; i + max_visible < toasts.size(); i++)
                toasts[i]->remaining = std::min(toasts[i]->remaining, fade_time);

            for (auto& t : toasts)
            {
                t->remaining -= dt;
                const float age = t->lifetime - t->remaining;
                const float in  = std::clamp(age / fade_time, 0.0f, 1.0f);
                const float out = std::clamp(t->remaining / fade_time, 0.0f, 1.0f);
                auto smooth = [](float x) { return x * x * (3.0f - 2.0f * x); };

                t->set_opacity(smooth(std::min(in, out)));

                // Slides in from the right, and a little way back out when it leaves.
                t->set_offset(slide_in * (1.0f - smooth(in)) + slide_out * (1.0f - smooth(out)));
            }

            // Removed from the UI thread's queue rather than here: think() runs
            // inside the UI's own iteration over its elements.
            for (auto it = toasts.begin(); it != toasts.end();)
            {
                if ((*it)->remaining > 0) { ++it; continue; }
                run_on_ui([t = *it]() { t->remove_from_parent(); });
                it = toasts.erase(it);
            }
        }
    }
}
