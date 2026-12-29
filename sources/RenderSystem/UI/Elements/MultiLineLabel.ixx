export module GUI:MultiLineLabel;
import :Base;
import :ScrollContainer;
import :Label;

export namespace GUI
{
	namespace Elements
	{
		// Not in :Label: nearly every widget imports that one and would wait for the scroll container too.
		class MultiLineLabel : public ScrollContainer
		{
			virtual void on_text_changed(const std::string& str);
			std::list<Label::ptr> labels;
		public:
			using ptr = s_ptr<MultiLineLabel>;
			using wptr = w_ptr<MultiLineLabel>;

			Property<std::string> text;
			Property<float> font_size;

			MultiLineLabel();
		};
	}
}
