export module Test.Threading;

#define TEST_MODULE_ID Threading

export import Test.Framework;

import Core;

export namespace Test
{
	// Thread pool task execution tests
	TEST(Core.Threading, ThreadPoolSimpleTask)
	{
		auto result = thread_pool::get().enqueue([]() { return 42; });
		int value = result.get();
		ASSERT_EQ(value, 42);
	}

	TEST(Core.Threading, ThreadPoolMultipleTasks)
	{
		auto result1 = thread_pool::get().enqueue([]() { return 10; });
		auto result2 = thread_pool::get().enqueue([]() { return 20; });
		auto result3 = thread_pool::get().enqueue([]() { return 30; });

		int val1 = result1.get();
		int val2 = result2.get();
		int val3 = result3.get();

		ASSERT_EQ(val1, 10);
		ASSERT_EQ(val2, 20);
		ASSERT_EQ(val3, 30);
	}

	TEST(Core.Threading, ThreadPoolVoidTask)
	{
		std::atomic<int> counter(0);
		auto task = thread_pool::get().enqueue([&counter]()
		{
			counter.fetch_add(1, std::memory_order_relaxed);
		});
		task.get();
		ASSERT_EQ(counter.load(std::memory_order_relaxed), 1);
	}

	TEST(Core.Threading, ThreadPoolStringTask)
	{
		auto result = thread_pool::get().enqueue([]()
		{
			return std::string("ThreadPool");
		});
		std::string value = result.get();
		ASSERT_EQ(value, std::string("ThreadPool"));
	}

	TEST(Core.Threading, ThreadPoolFloatTask)
	{
		auto result = thread_pool::get().enqueue([]()
		{
			return 3.14159f;
		});
		float value = result.get();
		ASSERT_TRUE(std::abs(value - 3.14159f) < 0.0001f);
	}

	TEST(Core.Threading, ThreadPoolVec3Task)
	{
		auto result = thread_pool::get().enqueue([]()
		{
			return vec3(1.0f, 2.0f, 3.0f);
		});
		vec3 value = result.get();
		ASSERT_EQ(value.x, 1.0f);
		ASSERT_EQ(value.y, 2.0f);
		ASSERT_EQ(value.z, 3.0f);
	}

	TEST(Core.Threading, ThreadPoolConcurrency)
	{
		std::atomic<int> completed(0);
		std::vector<std::future<int>> futures;

		for (int i = 0; i < 10; ++i)
		{
			futures.push_back(thread_pool::get().enqueue([i, &completed]()
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
				completed.fetch_add(1, std::memory_order_relaxed);
				return i;
			}));
		}

		for (int i = 0; i < 10; ++i)
		{
			int val = futures[i].get();
			ASSERT_EQ(val, i);
		}
		ASSERT_EQ(completed.load(std::memory_order_relaxed), 10);
	}

	// Scheduler tests
	TEST(Core.Threading, SchedulerImmediateExecution)
	{
		std::atomic<int> executed(0);
		auto result = scheduler::get().enqueue_now([&executed]()
		{
			executed.store(1, std::memory_order_relaxed);
		});
		result.get();
		ASSERT_EQ(executed.load(std::memory_order_relaxed), 1);
	}

	TEST(Core.Threading, SchedulerDelayedExecution)
	{
		std::atomic<int> executed(0);
		auto now = std::chrono::steady_clock::now();
		auto future_time = now + std::chrono::milliseconds(100);

		auto result = scheduler::get().enqueue([&executed]()
		{
			executed.store(1, std::memory_order_relaxed);
		}, future_time);

		result.get();
		ASSERT_EQ(executed.load(std::memory_order_relaxed), 1);
	}

	TEST(Core.Threading, SchedulerRunsEarliestFirst)
	{
		std::mutex m;
		std::vector<int> order;
		std::vector<std::future<void>> futures;
		const auto now = std::chrono::steady_clock::now();

		for (int delay : { 200, 600, 400 })
			futures.push_back(scheduler::get().enqueue([&, delay]()
			{
				std::lock_guard<std::mutex> g(m);
				order.push_back(delay);
			}, now + std::chrono::milliseconds(delay)));

		for (auto& f : futures)
			f.get();

		ASSERT_TRUE((order == std::vector<int>{ 200, 400, 600 }));
	}

	TEST(Core.Threading, SingleThreadExecutorKeepsOrder)
	{
		std::vector<int> order;
		single_thread_executor executor;
		for (int i = 0; i < 100; i++)
			executor.enqueue([&order, i]() { order.push_back(i); });

		executor.stop_and_wait();   // everything queued before it still runs
		executor.stop_and_wait();   // and a second one does nothing

		ASSERT_EQ(order.size(), static_cast<size_t>(100));
		ASSERT_TRUE(std::ranges::is_sorted(order));
	}

	TEST(Core.Threading, SchedulerMultipleTasks)
	{
		std::atomic<int> count(0);
		std::vector<std::future<void>> futures;

		for (int i = 0; i < 5; ++i)
		{
			futures.push_back(scheduler::get().enqueue_now([&count]()
			{
				count.fetch_add(1, std::memory_order_relaxed);
			}));
		}

		for (auto& f : futures)
		{
			f.get();
		}
		ASSERT_EQ(count.load(std::memory_order_relaxed), 5);
	}

	// Synchronization primitives tests
	TEST(Core.Threading, SpinLockBasic)
	{
		spin_lock lock;
		lock.lock();
		ASSERT_TRUE(true);
		lock.unlock();
		ASSERT_TRUE(true);
	}

	TEST(Core.Threading, SpinLockProtection)
	{
		spin_lock lock;
		int shared_value = 0;

		{
			std::lock_guard<spin_lock> guard(lock);
			shared_value = 42;
		}

		{
			std::lock_guard<spin_lock> guard(lock);
			ASSERT_EQ(shared_value, 42);
		}
	}

	TEST(Core.Threading, SpinLockConcurrentAccess)
	{
		spin_lock lock;
		std::atomic<int> counter(0);
		std::vector<std::future<void>> futures;

		for (int i = 0; i < 10; ++i)
		{
			futures.push_back(thread_pool::get().enqueue([&lock, &counter]()
			{
				for (int j = 0; j < 10; ++j)
				{
					std::lock_guard<spin_lock> guard(lock);
					counter.fetch_add(1, std::memory_order_relaxed);
				}
			}));
		}

		for (auto& f : futures)
		{
			f.get();
		}
		ASSERT_EQ(counter.load(std::memory_order_relaxed), 100);
	}

	TEST(Core.Threading, LockableGuard)
	{
		using Guard = thread::lockable::guard;
		using Mutex = thread::lockable::mutex;

		Mutex mtx;
		int value = 0;

		{
			Guard guard(mtx);
			value = 100;
		}

		{
			Guard guard(mtx);
			ASSERT_EQ(value, 100);
		}
	}

	TEST(Core.Threading, AtomicOperations)
	{
		std::atomic<int> value(0);

		auto result1 = thread_pool::get().enqueue([&value]()
		{
			for (int i = 0; i < 100; ++i)
			{
				value.fetch_add(1, std::memory_order_relaxed);
			}
		});

		auto result2 = thread_pool::get().enqueue([&value]()
		{
			for (int i = 0; i < 100; ++i)
			{
				value.fetch_add(1, std::memory_order_relaxed);
			}
		});

		result1.get();
		result2.get();

		ASSERT_EQ(value.load(std::memory_order_relaxed), 200);
	}

	TEST(Core.Threading, ThreadLocalStorage)
	{
		static thread_local int tls_value = 0;

		auto result1 = thread_pool::get().enqueue([&]()
		{
			tls_value = 42;
			return tls_value;
		});

		auto result2 = thread_pool::get().enqueue([&]()
		{
			tls_value = 100;
			return tls_value;
		});

		int val1 = result1.get();
		int val2 = result2.get();

		ASSERT_EQ(val1, 42);
		ASSERT_EQ(val2, 100);
	}

	TEST(Core.Threading, TaskReturnTypes)
	{
		// Test void return
		auto void_task = thread_pool::get().enqueue([]() { });
		void_task.get();

		// Test int return
		auto int_task = thread_pool::get().enqueue([]() { return 123; });
		ASSERT_EQ(int_task.get(), 123);

		// Test bool return
		auto bool_task = thread_pool::get().enqueue([]() { return true; });
		ASSERT_TRUE(bool_task.get());

		// Test string return
		auto string_task = thread_pool::get().enqueue([]() { return std::string("result"); });
		ASSERT_EQ(string_task.get(), std::string("result"));
	}

	TEST(Core.Threading, ConcurrentTaskOrdering)
	{
		std::vector<int> results;
		std::mutex results_mutex;
		std::vector<std::future<void>> futures;

		for (int i = 0; i < 5; ++i)
		{
			futures.push_back(thread_pool::get().enqueue([i, &results, &results_mutex]()
			{
				std::lock_guard<std::mutex> lock(results_mutex);
				results.push_back(i);
			}));
		}

		for (auto& f : futures)
		{
			f.get();
		}

		ASSERT_EQ(results.size(), static_cast<size_t>(5));
	}

	TEST(Core.Threading, ExceptionHandling)
	{
		bool caught_exception = false;
		auto result = thread_pool::get().enqueue([]() -> int
			{
			throw std::runtime_error("test error");
			return 0;
			});

		try
		{
			result.get();
		}
		catch (const std::exception&)
		{
			caught_exception = true;
		}
		ASSERT_TRUE(caught_exception);
	}

	// async:: tests
	TEST(Core.Threading, AsyncThenChains)
	{
		auto result = async::run([]() { return 2; })
			.then([](int v) { return std::to_string(v * 21); })
			.then([](const std::string& v) { return async::run([v]() { return v + "!"; }); });   // unwrapped, not nested

		ASSERT_EQ(result.get(), std::string("42!"));
		ASSERT_EQ(result.get(), std::string("42!"));   // the result stays for other readers
		ASSERT_EQ(result.then([](const std::string& v) { return v.size(); }).get(), static_cast<size_t>(3));
	}

	TEST(Core.Threading, AsyncErrorSkipsContinuations)
	{
		std::atomic<bool> skipped_ran = false;
		auto failed = async::run([]() -> int { throw std::runtime_error("boom"); });
		auto skipped = failed.then([&](int v) { skipped_ran = true; return v; });
		auto handled = skipped.then([](async::task<int> previous)
		{
			try { previous.get(); }
			catch (const std::runtime_error&) { return true; }
			return false;
		});

		ASSERT_TRUE(handled.get());
		ASSERT_FALSE(skipped_ran.load());
	}

	TEST(Core.Threading, AsyncWhenAll)
	{
		async::completion_source<int> first;
		auto all = async::when_all(std::vector{ first.get_task(), async::run([]() { return 2; }) });
		ASSERT_FALSE(all.ready());

		ASSERT_TRUE(first.set(1));
		ASSERT_FALSE(first.set(3));
		ASSERT_TRUE((all.get() == std::vector<int>{ 1, 2 }));

		ASSERT_TRUE(async::when_all(std::vector<async::task<int>>{}).get().empty());

		std::atomic<int> ran = 0;
		async::when_all(async::run([&]() { ran++; }), async::run([&]() { ran++; return 1; })).get();
		ASSERT_EQ(ran.load(), 2);
	}

	TEST(Core.Threading, AsyncWhenAny)
	{
		async::completion_source<> never, now;
		auto any = async::when_any(std::vector{ never.get_task(), now.get_task() });
		now.set();

		ASSERT_EQ(any.get(), static_cast<size_t>(1));
		never.set();
	}

	TEST(Core.Threading, CacheCreatesEachValueOnce)
	{
		std::atomic<int> created(0);
		cache<int, std::shared_ptr<int>> cache;
		cache.create_func = [&](const int& key)   // not through the constructor: MSVC cannot capture `cache` in there
		{
			created.fetch_add(1);
			cache.size();   // the lock is free while a value is created
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			return std::make_shared<int>(key * 10);
		};

		std::atomic<int> wrong(0);
		std::vector<std::thread> threads;
		for (int i = 0; i < 8; ++i)
			threads.emplace_back([&, i]()
			{
				if (*cache[i % 2] != (i % 2) * 10)
					wrong.fetch_add(1);
			});

		for (auto& t : threads)
			t.join();

		ASSERT_EQ(wrong.load(), 0);
		ASSERT_EQ(created.load(), 2);
	}

	TEST(Core.Threading, CacheRetriesAfterException)
	{
		int calls = 0;
		cache<int, std::shared_ptr<int>> cache([&](const int&)
		{
			if (++calls == 1)
				throw std::runtime_error("first try fails");
			return std::make_shared<int>(5);
		});

		bool caught = false;
		try
		{
			cache[1];
		}
		catch (const std::exception&)
		{
			caught = true;
		}

		ASSERT_TRUE(caught);
		ASSERT_EQ(*cache[1], 5);
	}

	TEST(Core.Threading, VoidCreatesOnce)
	{
		std::atomic<int> created(0);
		lazy<int> value([&]()
		{
			created.fetch_add(1);
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			return 7;
		});
		ASSERT_FALSE(static_cast<bool>(value));

		std::atomic<int> wrong(0);
		std::vector<std::thread> threads;
		for (int i = 0; i < 8; ++i)
			threads.emplace_back([&]()
			{
				if (*value.get() != 7)
					wrong.fetch_add(1);
			});

		for (auto& t : threads)
			t.join();

		ASSERT_EQ(wrong.load(), 0);
		ASSERT_EQ(created.load(), 1);
		ASSERT_TRUE(static_cast<bool>(value));
	}
}
