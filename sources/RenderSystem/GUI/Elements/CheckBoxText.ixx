export module GUI:CheckBoxText;
import :Image;
import :Skin;
import :HorizontalLayout;
import :Label;
import :ToggleSwitch;

export namespace GUI
{
	namespace Elements
	{

		class CheckBoxText : public BoxLayouts::Horizontal
		{
			ToggleSwitch::ptr check;
			Label::ptr label_text;

		public:
			using ptr = s_ptr<CheckBoxText>;
			using wptr = w_ptr<CheckBoxText>;
			std::function<void(bool)> on_check;
			CheckBoxText();
			CheckBoxText(Variable<bool>&);

			ToggleSwitch::ptr get_check();
			bool is_checked();
			Label::ptr get_label();
		};
	}
}