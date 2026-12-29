module GUI:MultiLineLabel;

namespace GUI
{
	namespace Elements
	{
		void MultiLineLabel::on_text_changed(const std::string& str)
		{
			contents->remove_all();
			const std::string delim = "\n";

			for (const auto word : std::views::split(str, delim))
			{
				auto word_view = std::string_view(word);
				auto line = std::make_shared<Label>();
				line->text = std::string(word_view.substr(0, word_view.length() - 1));
				line->docking = Dock::Top;
				add_child(line);
			}
		}

		MultiLineLabel::MultiLineLabel() : text(std::bind(&MultiLineLabel::on_text_changed, this, std::placeholders::_1))
		{
		}
	}
}
