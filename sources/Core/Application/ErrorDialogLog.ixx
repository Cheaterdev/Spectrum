export module Core:ErrorDialogLog;

import stl.core;
import :Log;

export
{
	// Asks the user whether to exit when the application reports a fatal error.
	class ErrorDialogLog : public Log
	{
		void crash_error(std::string message, std::string_view at) override;
	};
}
