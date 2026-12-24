module Core:Executors;

import :Profiling;
import stl.core;

single_thread_executor::single_thread_executor() : thread([this] { run(); }) {}

single_thread_executor::~single_thread_executor()
{
	stop_and_wait();
}

void single_thread_executor::enqueue(std::function<void()> task)
{
	{
		std::lock_guard<std::mutex> lock(m);
		tasks.push_back(std::move(task));
	}
	ready.notify_one();
}

void single_thread_executor::stop_and_wait()
{
	if (!thread.joinable())
		return;

	enqueue(nullptr);
	thread.join();
}

void single_thread_executor::run()
{
	PROFILE(L"single_thread_executor::run()");

	for (;;)
	{
		std::function<void()> task;
		{
			std::unique_lock<std::mutex> lock(m);
			ready.wait(lock, [this] { return !tasks.empty(); });
			task = std::move(tasks.front());
			tasks.pop_front();
		}

		if (!task)
			return;

		PROFILE(L"work");
		task();
	}
}
