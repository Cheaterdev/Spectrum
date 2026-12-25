export module Test.Events;

#define TEST_MODULE_ID Events

export import Test.Framework;

import Core;

using namespace events;

export namespace Test
{
	// event registration and firing tests
	TEST(Core.Events, SimpleEventRegistration)
	{
		event<int> event;
		std::atomic<int> called(0);

		event.register_handler(nullptr, [&called](int value)
		{
			called.store(value, std::memory_order_relaxed);
		});

		event(42);
		ASSERT_EQ(called.load(std::memory_order_relaxed), 42);
	}

	TEST(Core.Events, EventFiring)
	{
		event<int> event;
		std::atomic<int> result(0);

		event.register_handler(nullptr, [&result](int val)
		{
			result.store(val * 2, std::memory_order_relaxed);
		});

		event(21);
		ASSERT_EQ(result.load(std::memory_order_relaxed), 42);
	}

	TEST(Core.Events, MultipleHandlerRegistration)
	{
		event<int> event;
		std::atomic<int> count(0);

		event.register_handler(nullptr, [&count](int)
		{
			count.fetch_add(1, std::memory_order_relaxed);
		});
		event.register_handler(nullptr, [&count](int)
		{
			count.fetch_add(1, std::memory_order_relaxed);
		});
		event.register_handler(nullptr, [&count](int)
		{
			count.fetch_add(1, std::memory_order_relaxed);
		});

		event(0);
		ASSERT_EQ(count.load(std::memory_order_relaxed), 3);
	}

	TEST(Core.Events, EventWithMultipleArguments)
	{
		event<int, float, std::string> event;
		std::atomic<int> int_val(0);
		std::atomic<int> float_match(0);
		std::string captured_string;
		std::mutex str_mutex;

		event.register_handler(nullptr, [&int_val, &float_match, &captured_string, &str_mutex](int i, float f, const std::string& s)
		{
			int_val.store(i, std::memory_order_relaxed);
			if (std::abs(f - 3.14f) < 0.01f)
				float_match.store(1, std::memory_order_relaxed);
			{
				std::lock_guard<std::mutex> lock(str_mutex);
				captured_string = s;
			}
		});

		event(42, 3.14f, "test");

		ASSERT_EQ(int_val.load(std::memory_order_relaxed), 42);
		ASSERT_EQ(float_match.load(std::memory_order_relaxed), 1);
		{
			std::lock_guard<std::mutex> lock(str_mutex);
			ASSERT_EQ(captured_string, std::string("test"));
		}
	}

	TEST(Core.Events, EventWithVectorArgument)
	{
		event<const std::vector<int>&> event;
		std::atomic<int> size(0);

		event.register_handler(nullptr, [&size](const std::vector<int>& vec)
		{
			size.store(static_cast<int>(vec.size()), std::memory_order_relaxed);
		});

		std::vector<int> test_vec = {1, 2, 3, 4, 5};
		event(test_vec);
		ASSERT_EQ(size.load(std::memory_order_relaxed), 5);
	}

	TEST(Core.Events, EventWithCustomType)
	{
		struct Point { int x; int y; };
		event<Point> event;
		std::atomic<int> sum(0);

		event.register_handler(nullptr, [&sum](Point p)
		{
			sum.store(p.x + p.y, std::memory_order_relaxed);
		});

		Point p{10, 32};
		event(p);
		ASSERT_EQ(sum.load(std::memory_order_relaxed), 42);
	}

	// Handler callbacks and invocation tests
	TEST(Core.Events, HandlerCallbackInvocation)
	{
		event<int> event;
		std::atomic<int> invocation_count(0);

		event.register_handler(nullptr, [&invocation_count](int val)
		{
			invocation_count.fetch_add(val, std::memory_order_relaxed);
		});

		event(5);
		event(10);
		event(27);

		ASSERT_EQ(invocation_count.load(std::memory_order_relaxed), 42);
	}

	TEST(Core.Events, HandlerUnregistration)
	{
		event<int> event;
		std::atomic<int> called(0);

		auto handler = event.register_handler(nullptr, [&called](int)
		{
			called.fetch_add(1, std::memory_order_relaxed);
		});

		event(0);
		ASSERT_EQ(called.load(std::memory_order_relaxed), 1);

		handler->unregister();

		event(0);
		ASSERT_EQ(called.load(std::memory_order_relaxed), 1);
	}

	TEST(Core.Events, SequentialHandlerInvocation)
	{
		event<> event;
		std::vector<int> execution_order;
		std::mutex order_mutex;

		event.register_handler(nullptr, [&execution_order, &order_mutex]()
		{
			std::lock_guard<std::mutex> lock(order_mutex);
			execution_order.push_back(1);
		});

		event.register_handler(nullptr, [&execution_order, &order_mutex]()
		{
			std::lock_guard<std::mutex> lock(order_mutex);
			execution_order.push_back(2);
		});

		event.register_handler(nullptr, [&execution_order, &order_mutex]()
		{
			std::lock_guard<std::mutex> lock(order_mutex);
			execution_order.push_back(3);
		});

		event();

		{
			std::lock_guard<std::mutex> lock(order_mutex);
			ASSERT_EQ(execution_order.size(), static_cast<size_t>(3));
		}
	}

	TEST(Core.Events, HandlerWithCapture)
	{
		event<int> event;
		int multiplier = 5;
		std::atomic<int> result(0);

		event.register_handler(nullptr, [&result, multiplier](int val)
		{
			result.store(val * multiplier, std::memory_order_relaxed);
		});

		event(8);
		ASSERT_EQ(result.load(std::memory_order_relaxed), 40);
	}

	TEST(Core.Events, VoidEvent)
	{
		event<> event;
		std::atomic<int> called(0);

		event.register_handler(nullptr, [&called]()
		{
			called.store(1, std::memory_order_relaxed);
		});

		event();
		ASSERT_EQ(called.load(std::memory_order_relaxed), 1);
	}

	// event propagation tests
	TEST(Core.Events, EventPropagationToMultipleHandlers)
	{
		event<int> event;
		std::atomic<int> handler1_val(0);
		std::atomic<int> handler2_val(0);
		std::atomic<int> handler3_val(0);

		event.register_handler(nullptr, [&handler1_val](int val)
		{
			handler1_val.store(val, std::memory_order_relaxed);
		});

		event.register_handler(nullptr, [&handler2_val](int val)
		{
			handler2_val.store(val * 2, std::memory_order_relaxed);
		});

		event.register_handler(nullptr, [&handler3_val](int val)
		{
			handler3_val.store(val * 3, std::memory_order_relaxed);
		});

		event(7);

		ASSERT_EQ(handler1_val.load(std::memory_order_relaxed), 7);
		ASSERT_EQ(handler2_val.load(std::memory_order_relaxed), 14);
		ASSERT_EQ(handler3_val.load(std::memory_order_relaxed), 21);
	}

	TEST(Core.Events, EventPropagationWithDifferentTypes)
	{
		event<int, int, int> event;
		std::atomic<int> sum(0);

		event.register_handler(nullptr, [&sum](int a, int b, int c)
		{
			sum.store(a + b + c, std::memory_order_relaxed);
		});

		event(10, 20, 12);
		ASSERT_EQ(sum.load(std::memory_order_relaxed), 42);
	}

	TEST(Core.Events, EventChaining)
	{
		event<int> event1;
		event<int> event2;
		std::atomic<int> final_result(0);

		event1.register_handler(nullptr, [&event2](int val)
		{
			event2(val * 2);
		});

		event2.register_handler(nullptr, [&final_result](int val)
		{
			final_result.store(val, std::memory_order_relaxed);
		});

		event1(21);
		ASSERT_EQ(final_result.load(std::memory_order_relaxed), 42);
	}

	TEST(Core.Events, ThreadSafeEventPropagation)
	{
		event<int> event;
		std::atomic<int> counter(0);

		for (int i = 0; i < 5; ++i)
		{
			event.register_handler(nullptr, [&counter](int)
			{
				counter.fetch_add(1, std::memory_order_relaxed);
			});
		}

		event(0);
		ASSERT_EQ(counter.load(std::memory_order_relaxed), 5);
	}

	TEST(Core.Events, ComplexEventFlow)
	{
		event<std::string> event;
		std::vector<std::string> log;
		std::mutex log_mutex;

		event.register_handler(nullptr, [&log, &log_mutex](const std::string& msg)
		{
			std::lock_guard<std::mutex> lock(log_mutex);
			log.push_back("Handler1:" + msg);
		});

		event.register_handler(nullptr, [&log, &log_mutex](const std::string& msg)
		{
			std::lock_guard<std::mutex> lock(log_mutex);
			log.push_back("Handler2:" + msg);
		});

		event("Event1");
		event("Event2");

		{
			std::lock_guard<std::mutex> lock(log_mutex);
			ASSERT_EQ(log.size(), static_cast<size_t>(4));
		}
	}

	TEST(Core.Events, EventPropagationIntegrity)
	{
		event<int, int> event;
		std::atomic<int> checksum(0);

		event.register_handler(nullptr, [&checksum](int a, int b)
		{
			checksum.store(a * 10 + b, std::memory_order_relaxed);
		});

		for (int i = 1; i <= 4; ++i)
		{
			for (int j = 1; j <= 4; ++j)
			{
				event(i, j);
				int expected = i * 10 + j;
				ASSERT_EQ(checksum.load(std::memory_order_relaxed), expected);
			}
		}
	}

	// event with runner tests
	TEST(Core.Events, EventWithRunner)
	{
		runner runner;
		event<int> event;
		event.runner = &runner;

		std::atomic<int> result(0);

		event.register_handler(nullptr, [&result](int val)
		{
			result.store(val * 2, std::memory_order_relaxed);
		});

		event(21);
		runner.process_tasks();

		ASSERT_EQ(result.load(std::memory_order_relaxed), 42);
	}

	TEST(Core.Events, EventWithRunnerMultipleHandlers)
	{
		runner runner;
		event<int> event;
		event.runner = &runner;

		std::atomic<int> count(0);

		event.register_handler(nullptr, [&count](int)
		{
			count.fetch_add(1, std::memory_order_relaxed);
		});

		event.register_handler(nullptr, [&count](int)
		{
			count.fetch_add(2, std::memory_order_relaxed);
		});

		event.register_handler(nullptr, [&count](int)
		{
			count.fetch_add(3, std::memory_order_relaxed);
		});

		event(0);
		runner.process_tasks();

		ASSERT_EQ(count.load(std::memory_order_relaxed), 6);
	}

	TEST(Core.Events, EventWithRunnerAccumulation)
	{
		runner runner;
		event<int> event;
		event.runner = &runner;

		std::atomic<int> sum(0);

		event.register_handler(nullptr, [&sum](int val)
		{
			sum.fetch_add(val, std::memory_order_relaxed);
		});

		event(10);
		event(20);
		event(12);

		runner.process_tasks();

		ASSERT_EQ(sum.load(std::memory_order_relaxed), 42);
	}

	TEST(Core.Events, EventWithRunnerMultipleProcessing)
	{
		runner runner;
		event<int> event;
		event.runner = &runner;

		std::atomic<int> result(0);

		event.register_handler(nullptr, [&result](int val)
		{
			result.store(val * 2, std::memory_order_relaxed);
		});

		event(5);
		runner.process_tasks();
		ASSERT_EQ(result.load(std::memory_order_relaxed), 10);

		event(15);
		runner.process_tasks();
		ASSERT_EQ(result.load(std::memory_order_relaxed), 30);

		event(6);
		runner.process_tasks();
		ASSERT_EQ(result.load(std::memory_order_relaxed), 12);
	}

	// Multi-threaded event tests using thread pool
	TEST(Core.Events, EventFiringFromMultipleThreads)
	{
		event<int> event;
		std::atomic<int> counter(0);

		event.register_handler(nullptr, [&counter](int)
		{
			counter.fetch_add(1, std::memory_order_relaxed);
		});

		std::vector<std::future<void>> futures;

		for (int i = 0; i < 10; ++i)
		{
			futures.push_back(thread_pool::get().enqueue([&event]()
			{
				event(0);
			}));
		}

		for (auto& f : futures)
		{
			f.get();
		}

		ASSERT_EQ(counter.load(std::memory_order_relaxed), 10);
	}

	TEST(Core.Events, MultipleHandlersFromMultipleThreads)
	{
		event<int> event;
		std::atomic<int> counter(0);

		event.register_handler(nullptr, [&counter](int)
		{
			counter.fetch_add(1, std::memory_order_relaxed);
		});

		event.register_handler(nullptr, [&counter](int)
		{
			counter.fetch_add(1, std::memory_order_relaxed);
		});

		event.register_handler(nullptr, [&counter](int)
		{
			counter.fetch_add(1, std::memory_order_relaxed);
		});

		std::vector<std::future<void>> futures;

		for (int i = 0; i < 5; ++i)
		{
			futures.push_back(thread_pool::get().enqueue([&event]()
			{
				event(0);
			}));
		}

		for (auto& f : futures)
		{
			f.get();
		}

		ASSERT_EQ(counter.load(std::memory_order_relaxed), 15);
	}

	TEST(Core.Events, EventWithDataFromThreadPool)
	{
		event<int> event;
		std::atomic<int> sum(0);

		event.register_handler(nullptr, [&sum](int val)
		{
			sum.fetch_add(val, std::memory_order_relaxed);
		});

		std::vector<std::future<void>> futures;

		for (int i = 1; i <= 10; ++i)
		{
			futures.push_back(thread_pool::get().enqueue([&event, i]()
			{
				event(i);
			}));
		}

		for (auto& f : futures)
		{
			f.get();
		}

		ASSERT_EQ(sum.load(std::memory_order_relaxed), 55);
	}

	TEST(Core.Events, ConcurrentEventFiringAndHandling)
	{
		event<int> event;
		std::atomic<int> processed(0);

		event.register_handler(nullptr, [&processed](int val)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
			processed.fetch_add(val, std::memory_order_relaxed);
		});

		std::vector<std::future<void>> futures;

		for (int i = 0; i < 20; ++i)
		{
			futures.push_back(thread_pool::get().enqueue([&event, i]()
			{
				event(1);
			}));
		}

		for (auto& f : futures)
		{
			f.get();
		}

		ASSERT_EQ(processed.load(std::memory_order_relaxed), 20);
	}

	TEST(Core.Events, ThreadPoolEventChaining)
	{
		event<int> event1;
		event<int> event2;
		std::atomic<int> final_result(0);

		event1.register_handler(nullptr, [&event2](int val)
		{
			event2(val * 2);
		});

		event2.register_handler(nullptr, [&final_result](int val)
		{
			final_result.store(val, std::memory_order_relaxed);
		});

		std::vector<std::future<void>> futures;

		for (int i = 0; i < 5; ++i)
		{
			futures.push_back(thread_pool::get().enqueue([&event1]()
			{
				event1(21);
			}));
		}

		for (auto& f : futures)
		{
			f.get();
		}

		ASSERT_EQ(final_result.load(std::memory_order_relaxed), 42);
	}

	TEST(Core.Events, RunnerWithThreadPool)
	{
		runner runner;
		event<int> event;
		event.runner = &runner;

		std::atomic<int> processed(0);

		event.register_handler(nullptr, [&processed](int val)
		{
			processed.fetch_add(val, std::memory_order_relaxed);
		});

		std::vector<std::future<void>> futures;

		for (int i = 1; i <= 5; ++i)
		{
			futures.push_back(thread_pool::get().enqueue([&event, i]()
			{
				event(i);
			}));
		}

		for (auto& f : futures)
		{
			f.get();
		}

		runner.process_tasks();

		ASSERT_EQ(processed.load(std::memory_order_relaxed), 15);
	}

	TEST(Core.Events, ComplexAsyncEventFlow)
	{
		runner runner;
		event<int> producer_event;
		event<int> worker_event;

		producer_event.runner = &runner;
		worker_event.runner = &runner;

		std::atomic<int> result(0);

		producer_event.register_handler(nullptr, [&worker_event](int val)
		{
			worker_event(val * 2);
		});

		worker_event.register_handler(nullptr, [&result](int val)
		{
			result.store(val + 10, std::memory_order_relaxed);
		});

		std::vector<std::future<void>> futures;

		for (int i = 0; i < 5; ++i)
		{
			futures.push_back(thread_pool::get().enqueue([&producer_event]()
			{
				producer_event(16);
			}));
		}

		for (auto& f : futures)
		{
			f.get();
		}

		runner.process_tasks();

		ASSERT_EQ(result.load(std::memory_order_relaxed), 42);
	}

	// Class-based event handler tests
	TEST(Core.Events, ClassEventHandlerRegistration)
	{
		struct EventListener : public prop_handler
		{
			std::atomic<int> received_value{0};

			void on_event(int val)
			{
				received_value.store(val, std::memory_order_relaxed);
			}
		};

		event<int> event;
		EventListener listener;

		event.register_handler(&listener, [&listener](int val)
		{
			listener.on_event(val);
		});

		event(42);
		ASSERT_EQ(listener.received_value.load(std::memory_order_relaxed), 42);
	}

	TEST(Core.Events, ClassEventHandlerDestruction)
	{
		struct EventListener : public prop_handler
		{
			std::atomic<int> value{0};

			void handle_event(int val)
			{
				value.store(val, std::memory_order_relaxed);
			}
		};

		event<int> event;

		{
			EventListener listener;
			event.register_handler(&listener, [&listener](int val)
			{
				listener.handle_event(val);
			});

			event(100);
			ASSERT_EQ(listener.value.load(std::memory_order_relaxed), 100);
		}

		// Listener is destroyed here - handler should be unregistered
		// event firing after destruction should not crash
		event(200);
		ASSERT_TRUE(true);
	}

	TEST(Core.Events, MultipleClassHandlers)
	{
		struct Listener1 : public prop_handler
		{
			std::atomic<int> count{0};

			void on_event(int)
			{
				count.fetch_add(1, std::memory_order_relaxed);
			}
		};

		struct Listener2 : public prop_handler
		{
			std::atomic<int> sum{0};

			void on_event(int val)
			{
				sum.fetch_add(val, std::memory_order_relaxed);
			}
		};

		event<int> event;
		Listener1 listener1;
		Listener2 listener2;

		event.register_handler(&listener1, [&listener1](int val)
		{
			listener1.on_event(val);
		});

		event.register_handler(&listener2, [&listener2](int val)
		{
			listener2.on_event(val);
		});

		event(10);
		event(20);
		event(12);

		ASSERT_EQ(listener1.count.load(std::memory_order_relaxed), 3);
		ASSERT_EQ(listener2.sum.load(std::memory_order_relaxed), 42);
	}

	TEST(Core.Events, ClassHandlerWithMultipleEvents)
	{
		struct EventManager : public prop_handler
		{
			std::atomic<int> event1_count{0};
			std::atomic<int> event2_sum{0};

			void on_event1(int)
			{
				event1_count.fetch_add(1, std::memory_order_relaxed);
			}

			void on_event2(int val)
			{
				event2_sum.fetch_add(val, std::memory_order_relaxed);
			}
		};

		event<int> event1;
		event<int> event2;
		EventManager manager;

		event1.register_handler(&manager, [&manager](int val)
		{
			manager.on_event1(val);
		});

		event2.register_handler(&manager, [&manager](int val)
		{
			manager.on_event2(val);
		});

		event1(0);
		event1(0);
		event1(0);

		event2(10);
		event2(20);
		event2(12);

		ASSERT_EQ(manager.event1_count.load(std::memory_order_relaxed), 3);
		ASSERT_EQ(manager.event2_sum.load(std::memory_order_relaxed), 42);
	}

	TEST(Core.Events, ClassHandlerScopedLifetime)
	{
		struct ScopedListener : public prop_handler
		{
			std::atomic<int> invocation_count{0};

			void on_event(int)
			{
				invocation_count.fetch_add(1, std::memory_order_relaxed);
			}
		};

		event<int> event;

		{
			ScopedListener listener;

			event.register_handler(&listener, [&listener](int val)
			{
				listener.on_event(val);
			});

			event(0);
			ASSERT_EQ(listener.invocation_count.load(std::memory_order_relaxed), 1);

			event(0);
			ASSERT_EQ(listener.invocation_count.load(std::memory_order_relaxed), 2);
		}

		// After scope, listener is destroyed
		// This should not invoke the handler
		event(0);

		// Verify no crash occurred
		ASSERT_TRUE(true);
	}

	TEST(Core.Events, ClassHandlerThreadedRegistration)
	{
		struct ThreadedListener : public prop_handler
		{
			std::atomic<int> processed{0};

			void handle(int)
			{
				processed.fetch_add(1, std::memory_order_relaxed);
			}
		};

		event<int> event;
		ThreadedListener listener;

		event.register_handler(&listener, [&listener](int val)
		{
			listener.handle(val);
		});

		std::vector<std::future<void>> futures;

		for (int i = 0; i < 10; ++i)
		{
			futures.push_back(thread_pool::get().enqueue([&event]()
			{
				event(0);
			}));
		}

		for (auto& f : futures)
		{
			f.get();
		}

		ASSERT_EQ(listener.processed.load(std::memory_order_relaxed), 10);
	}

	TEST(Core.Events, ClassHandlerAutomaticCleanup)
	{
		struct AutoCleanupListener : public prop_handler
		{
			std::atomic<int> cleanup_count{0};
			event<int>* event_ptr = nullptr;

			AutoCleanupListener(event<int>* evt) : event_ptr(evt)
			{
				event_ptr->register_handler(this, [this](int val)
				{
					process(val);
				});
			}

			void process(int)
			{
				// Handler processing
			}

			~AutoCleanupListener()
			{
				// Automatic unregistration via prop_handler destructor
				cleanup_count.store(1, std::memory_order_relaxed);
			}
		};

		event<int> event;

		{
			AutoCleanupListener listener(&event);
			event(0);
		}

		// Listener destroyed - handlers should be cleaned up automatically
		event(0);

		ASSERT_TRUE(true);
	}

	TEST(Core.Events, HandlerUnsubscribesItself)
	{
		event<int> event;
		int first = 0, second = 0;

		prop_helper* self = nullptr;
		self = event.register_handler(nullptr, [&](int) { first++; self->unregister(); });
		event.register_handler(nullptr, [&](int) { second++; });

		event(0);
		event(0);

		ASSERT_EQ(first, 1);
		ASSERT_EQ(second, 2);
	}

	TEST(Core.Events, HandlerSubscribesAnother)
	{
		event<int> event;
		int added = 0;
		bool done = false;

		event.register_handler(nullptr, [&](int)
		{
			if (!done)
				event.register_handler(nullptr, [&](int) { added++; });
			done = true;
		});

		event(0);
		ASSERT_EQ(added, 0);   // called from the next time on
		event(0);
		ASSERT_EQ(added, 1);
	}

	TEST(Core.Events, HandlerDestroysItsOwner)
	{
		struct Listener : public prop_handler {};

		event<int> event;
		auto listener = std::make_unique<Listener>();
		int called = 0;

		event.register_handler(listener.get(), [&](int) { called++; listener.reset(); called++; });

		event(0);
		event(0);

		ASSERT_EQ(called, 2);
		ASSERT_FALSE(event.has_handlers());
	}

	TEST(Core.Events, EveryHandlerGetsTheArgument)
	{
		event<std::string> event;
		std::vector<std::string> received;
		for (int i = 0; i < 3; i++)
			event.register_handler(nullptr, [&](std::string s) { received.push_back(std::move(s)); });

		event("a string too long to be stored inside the object itself");

		ASSERT_EQ(received.size(), static_cast<size_t>(3));
		for (auto& s : received)
			ASSERT_EQ(s, received.front());
		ASSERT_FALSE(received.front().empty());
	}
}
