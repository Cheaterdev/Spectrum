module Core:Threading;

import stl.core;
import windows;

void SetThreadName(const std::string& threadName)
{
	set_thread_name(GetCurrentThreadId(), threadName.c_str());
}

void SetThreadName(std::thread* thread, const char* threadName)
{
	DWORD threadId = ::GetThreadId(static_cast<HANDLE>(thread->native_handle()));
	set_thread_name(threadId, threadName);
}

thread_local ThreadType ThreadScope::thread_type = ThreadType::NONE;
