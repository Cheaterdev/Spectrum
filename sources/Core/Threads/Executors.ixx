export module Core:Executors;

import stl.core;

export
{
	// One thread that runs what is queued, in order.
	class single_thread_executor
	{
	public:
		single_thread_executor();

		// Defined in Executors.cpp: an in-class body here is emitted again by every module that imports Core
		// (MSVC: LNK2005 against hal.lib).
		~single_thread_executor();

		void enqueue(std::function<void()> task);

		// Finishes what is queued up to here, then ends the thread; anything queued later never runs.
		void stop_and_wait();

	private:
		void run();

		std::mutex m;
		std::condition_variable ready;
		std::deque<std::function<void()>> tasks;   // an empty one ends the thread
		std::thread thread;                        // last: it uses the members above from the start
	};
}
