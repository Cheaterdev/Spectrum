module Core:Exceptions;

namespace Exceptions
{

	Exception::Exception(std::string_view wtf) : message(std::string(wtf) + "\n At:")
	{
	}

	stack_trace Exception::get_stack_trace()
	{
		return stack;
	}

	stack_trace get_stack_trace()
	{
		return stack_trace::current();
	}

#if __has_include(<stacktrace>)
	struct stack_frames
	{
		std::stacktrace trace;
	};

	stack_trace stack_trace::current()
	{
		stack_trace result;
		result.frames = std::make_shared<const stack_frames>(std::stacktrace::current());
		return result;
	}

	std::string stack_trace::to_string() const
	{
		return frames ? std::to_string(frames->trace) : std::string();
	}
#else
	// libc++ (Android NDK) has no <stacktrace>.
	struct stack_frames {};

	stack_trace stack_trace::current() { return {}; }
	std::string stack_trace::to_string() const { return {}; }
#endif

}
