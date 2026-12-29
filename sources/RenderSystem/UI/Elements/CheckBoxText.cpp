module GUI:CheckBoxText;

namespace GUI
{
	namespace Elements
	{
		class ClickableLabel : public Label
		{
			Base* owner;
		public:
			explicit ClickableLabel(Base* owner) : owner(owner)
			{
				clickable = true;
			}

			virtual bool on_mouse_move(vec2 pos) override
			{
				return owner->on_mouse_move(pos);
			}

			virtual bool on_mouse_action(MouseAction action, MouseButton button, vec2 pos) override
			{
				return owner->on_mouse_action(action, button, pos);
			}

			virtual void on_mouse_enter(vec2 pos) override
			{
				owner->on_mouse_enter(pos);
			}

			virtual void on_mouse_leave(vec2 pos) override
			{
				owner->on_mouse_leave(pos);
			}
		};

		Label::ptr CheckBoxText::get_label()
		{
			return label_text;
		}

		bool CheckBoxText::is_checked()
		{
			return check->is_checked();
		}

		ToggleSwitch::ptr CheckBoxText::get_check()
		{
			return check;
		}

		CheckBoxText::CheckBoxText()
		{
			check.reset(new ToggleSwitch());
			check->margin = { 0, 0, 3, 0 };
			check->on_toggle = [this](bool value) { if (on_check) on_check(value); };

			label_text.reset(new ClickableLabel(check.get()));
			label_text->text = "checkbox";
			label_text->magnet_text = FW1_LEFT | FW1_VCENTER;
			add_child(check);
			add_child(label_text);
		}

		CheckBoxText::CheckBoxText(Variable<bool>& v)
		{
			check.reset(new ToggleSwitch());
			check->margin = { 0, 0, 3, 0 };
			check->set_checked((bool)v);
			check->on_toggle = [&v](bool value) { v = value; };

			label_text.reset(new ClickableLabel(check.get()));
			label_text->magnet_text = FW1_LEFT | FW1_VCENTER;
			add_child(check);
			add_child(label_text);
			label_text->text = v.get_name();
			docking = GUI::Dock::Top;
			x_type = GUI::PosXType::Left;
		}
	}
}
