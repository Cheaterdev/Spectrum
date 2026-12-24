export module Core:Exceptions;

import stl.core;

export namespace Exceptions
{
	struct stack_frames;

	// Every Object holds one of these, so std::stacktrace stays in Exceptions.cpp: it is slow to compile.
	class stack_trace
	{
		std::shared_ptr<const stack_frames> frames;
	public:
		static stack_trace current();
		std::string to_string() const;
	};

	class Exception : public std::exception
	{
		stack_trace stack;
		std::string message;   // not std::exception(const char*): that MSVC extension doesn't exist in libc++
	public:
		const char* what() const noexcept override { return message.c_str(); }
		Exception(std::string_view text);
		stack_trace get_stack_trace();
	};

	stack_trace get_stack_trace();
}
