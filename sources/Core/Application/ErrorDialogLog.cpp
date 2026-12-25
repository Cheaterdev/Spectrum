module Core:ErrorDialogLog;

import :Application;
import windows;

void ErrorDialogLog::crash_error(std::string message, std::string_view at)
{
	std::string text = message + " at \n" + std::string(at) + " \n Exit?";

	if (!ask_yes_no(text.c_str(), "ERROR"))
	{
		if (Application::is_good())
			Application::get().shutdown();
	}
}
