export module Core:Threading;

import stl.core;

export
{
	void set_thread_name(const std::string& name);
	void set_thread_name(std::thread* thread, const char* name);

	struct thread_tester
	{
		std::atomic<std::thread::id>& id;

		thread_tester(std::atomic<std::thread::id>& id) : id(id)
		{
			auto prev = id.exchange(std::this_thread::get_id());
			ASSERT(prev == std::thread::id());
		}

		~thread_tester()
		{
			auto prev = id.exchange(std::thread::id());
			ASSERT(prev == std::this_thread::get_id());
		}
	};

	namespace thread
	{
		struct lockable
		{
			using guard = std::lock_guard<std::mutex>;
			using mutex = std::mutex;
		};

		struct free
		{
			using guard = thread_tester;
			using mutex = std::atomic<std::thread::id>;
		};
	}

	enum class thread_type : int
	{
		None,
		Graphics,
		GUI
	};

	struct thread_scope
	{
		thread_local static thread_type current_type;

		thread_type prev_type;

		thread_scope(thread_type type)
		{
			prev_type = current_type;
			current_type = type;
		}

		virtual ~thread_scope()
		{
			current_type = prev_type;
		}

		static void check_type(thread_type type)
		{
			ASSERT(current_type == type);
		}
	};

	class spin_lock
	{
	public:
		void lock()
		{
			while (lck.test_and_set(std::memory_order_acquire))
			{
			}
		}

		void unlock()
		{
			lck.clear(std::memory_order_release);
		}

		spin_lock() = default;
		spin_lock(const spin_lock&) {}
		void operator=(const spin_lock&) {}
	private:
		std::atomic_flag lck = {};
	};
}
