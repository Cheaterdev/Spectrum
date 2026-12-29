module Core:Scheduler;

import :Threading;
import :Profiling;
import stl.core;

static thread_local bool pool_worker = false;

struct thread_pool::impl
{
	static constexpr int lane_count = static_cast<int>(task_lane::Count);
	static constexpr int priority_count = 4;

	struct queued_task
	{
		std::function<void()> function;
		const wchar_t* name = nullptr;
	};

	struct worker_thread
	{
		std::thread thread;
		std::condition_variable wake;
		uint32_t lanes = 0;   // bit per task_lane this worker serves
		bool idle = false;    // waiting, and nobody has signalled it yet
	};

	std::mutex m;
	std::array<std::array<std::deque<queued_task>, priority_count>, lane_count> queues;
	std::vector<std::unique_ptr<worker_thread>> workers;
	bool stopping = false;

	static uint32_t bit(task_lane lane) { return 1u << static_cast<int>(lane); }

	impl()
	{
		const size_t count = std::max<size_t>(2, std::thread::hardware_concurrency());

		// The first workers serve General only: the lanes below can never take them, so frame work always has a worker.
		const size_t reserved = std::max<size_t>(1, count / 8);
		const size_t open = count - reserved;
		const size_t asset_workers = std::max<size_t>(1, open / 2);
		const size_t background_workers = std::max<size_t>(1, count / 8);

		for (size_t i = 0; i < count; i++)
		{
			auto worker = std::make_unique<worker_thread>();
			worker->lanes = bit(task_lane::General);

			if (i >= reserved)
			{
				const size_t j = i - reserved;
				if (j < asset_workers)
					worker->lanes |= bit(task_lane::Asset);
				if (j >= open - std::min(open, background_workers))
					worker->lanes |= bit(task_lane::Background);
			}
			workers.push_back(std::move(worker));
		}

		// Started after every worker exists: they look at the whole list.
		for (size_t i = 0; i < workers.size(); i++)
			workers[i]->thread = std::thread([this, i] { run(*workers[i], i); });
	}

	~impl()
	{
		{
			std::lock_guard<std::mutex> g(m);
			stopping = true;
		}
		for (auto& w : workers)
			w->wake.notify_all();
		for (auto& w : workers)
			if (w->thread.joinable())
				w->thread.join();
	}

	void submit(std::function<void()> function, enqueue_options options)
	{
		const int lane = static_cast<int>(options.lane);
		const int priority = std::clamp(static_cast<int>(options.priority), 0, priority_count - 1);

		std::lock_guard<std::mutex> g(m);
		queues[lane][priority].push_back({ std::move(function), options.name });

		// One idle worker that serves the lane. If there is none, a busy one takes it when it is done.
		for (auto& w : workers)
			if (w->idle && (w->lanes & bit(options.lane)))
			{
				w->idle = false;
				w->wake.notify_one();
				break;
			}
	}

	bool has_work(const worker_thread& w) const
	{
		for (int lane = 0; lane < lane_count; lane++)
			if (w.lanes & (1u << lane))
				for (int priority = 0; priority < priority_count; priority++)
					if (!queues[lane][priority].empty())
						return true;
		return false;
	}

	// Highest priority first over the lanes the worker serves, FIFO within a queue.
	bool take(const worker_thread& w, queued_task& out)
	{
		for (int priority = priority_count - 1; priority >= 0; priority--)
			for (int lane = 0; lane < lane_count; lane++)
				if ((w.lanes & (1u << lane)) && !queues[lane][priority].empty())
				{
					out = std::move(queues[lane][priority].front());
					queues[lane][priority].pop_front();
					return true;
				}
		return false;
	}

	void run(worker_thread& w, size_t index)
	{
		set_thread_name("Pool worker " + std::to_string(index));
		pool_worker = true;

		std::unique_lock<std::mutex> lock(m);
		for (;;)
		{
			queued_task item;
			if (take(w, item))
			{
				lock.unlock();
				{
					LiteralWStr label;
					label.ptr = item.name;
					Timer scope = item.name ? Profiler::get().start(label) : Timer();
					item.function();
				}
				item = {};   // the task's captures go before the lock is taken again
				lock.lock();
				continue;
			}

			if (stopping)
				return;

			// Plain wait, then back to the top: a wake-up whose task another worker took first must leave this worker
			// flagged idle again, or no later submit would ever signal it (it would be lost from the pool for good).
			w.idle = true;
			w.wake.wait(lock);
		}
	}

	std::string describe()
	{
		static const char* lane_names[] = { "general", "asset", "background" };
		static const char* priority_names[] = { "idle", "low", "normal", "high" };

		std::lock_guard<std::mutex> g(m);
		std::string out = "thread pool: " + std::to_string(workers.size()) + " workers;";
		for (int lane = 0; lane < lane_count; lane++)
		{
			size_t served = 0;
			for (auto& w : workers)
				served += (w->lanes >> lane) & 1u;

			out += std::string(" ") + lane_names[lane] + " " + std::to_string(served) + " workers, queued";
			for (int priority = priority_count - 1; priority >= 0; priority--)
				out += std::string(" ") + priority_names[priority] + " " + std::to_string(queues[lane][priority].size());
			out += ";";
		}
		return out;
	}
};

thread_pool::thread_pool() : pimpl(std::make_unique<impl>()), stop(false) {}

thread_pool::~thread_pool()
{
	stop = true;
}

void thread_pool::submit_impl(std::function<void()> f, enqueue_options options)
{
	pimpl->submit(std::move(f), options);
}

std::string thread_pool::describe()
{
	return pimpl->describe();
}

bool thread_pool::on_worker()
{
	return pool_worker;
}

scheduler::scheduler()
{
	main_thread = std::thread([this] { run(); });
}

void scheduler::add(std::chrono::steady_clock::time_point time, std::function<void()> task)
{
	std::lock_guard<std::mutex> lock(queue_mutex);

	const auto added = tasks.emplace(time, std::move(task));
	if (added == tasks.begin())
		condition.notify_one();
}

void scheduler::run()
{
	set_thread_name(std::string("Main Scheduler"));

	std::unique_lock<std::mutex> lock(queue_mutex);
	while (alive)
	{
		if (tasks.empty())
		{
			condition.wait(lock);
			continue;
		}

		const auto next = tasks.begin()->first;
		if (next > std::chrono::steady_clock::now())
		{
			condition.wait_until(lock, next);
			continue;
		}

		thread_pool::get().enqueue_detached(std::move(tasks.begin()->second));
		tasks.erase(tasks.begin());
	}
}

scheduler::~scheduler()
{
	{
		std::lock_guard<std::mutex> lock(queue_mutex);
		alive = false;
	}
	condition.notify_one();
	main_thread.join();
	tasks.clear();
	thread_pool::reset();
}
