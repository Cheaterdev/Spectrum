module Core:Executors;

import :Profiling;
import stl.core;

SingleThreadExecutor::SingleThreadExecutor() : thread([this] { run(); }) {}

SingleThreadExecutor::~SingleThreadExecutor()
{
	stop_and_wait();
}

void SingleThreadExecutor::enqueue(std::function<void()> task)
{
	{
		std::lock_guard<std::mutex> lock(m);
		tasks.push_back(std::move(task));
	}
	ready.notify_one();
}

void SingleThreadExecutor::stop_and_wait()
{
	if (!thread.joinable())
		return;

	enqueue(nullptr);
	thread.join();
}

void SingleThreadExecutor::run()
{
	PROFILE(L"SingleThreadExecutor::run()");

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
