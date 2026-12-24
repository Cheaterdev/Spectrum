module Core:Exceptions;

namespace Exceptions
{
	Exception::Exception(std::string_view text) : message(std::string(text) + "\n At:")
	{
	}

	StackTrace Exception::get_stack_trace()
	{
		return stack;
	}

	StackTrace get_stack_trace()
	{
		return StackTrace::current();
	}

#if __has_include(<stacktrace>)
	struct StackFrames
	{
		std::stacktrace trace;
	};

	StackTrace StackTrace::current()
	{
		StackTrace result;
		result.frames = std::make_shared<const StackFrames>(std::stacktrace::current());
		return result;
	}

	std::string StackTrace::to_string() const
	{
		return frames ? std::to_string(frames->trace) : std::string();
	}
#else
	// libc++ (Android NDK) has no <stacktrace>.
	struct StackFrames {};

	StackTrace StackTrace::current() { return {}; }
	std::string StackTrace::to_string() const { return {}; }
#endif
}
