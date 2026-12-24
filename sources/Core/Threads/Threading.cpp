module Core:Threading;

import stl.core;
import windows;

void set_thread_name(const std::string& name)
{
	set_thread_name(GetCurrentThreadId(), name.c_str());
}

void set_thread_name(std::thread* thread, const char* name)
{
	DWORD id = ::GetThreadId(static_cast<HANDLE>(thread->native_handle()));
	set_thread_name(id, name);
}

thread_local thread_type thread_scope::current_type = thread_type::None;
