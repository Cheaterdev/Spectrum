export module Core:Exceptions;

import stl.core;

export namespace Exceptions
{
	struct StackFrames;

	// Every Object holds one of these, so std::stacktrace stays in Exceptions.cpp: it is slow to compile.
	class StackTrace
	{
		std::shared_ptr<const StackFrames> frames;
	public:
		static StackTrace current();
		std::string to_string() const;
	};

	class Exception : public std::exception
	{
		StackTrace stack;
		std::string message;   // not std::exception(const char*): that MSVC extension doesn't exist in libc++
	public:
		const char* what() const noexcept override { return message.c_str(); }
		Exception(std::string_view text);
		StackTrace get_stack_trace();
	};

	StackTrace get_stack_trace();
}
