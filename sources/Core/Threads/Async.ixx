export module Core:Async;

import :Scheduler;
import stl.core;

// Composable tasks on thread_pool: then(), when_all(), when_any(), results shared between copies, exceptions passed
// down the chain. Callbacks must be copyable.
export namespace async
{
	template<class T = void> class task;
	template<class T = void> class completion_source;
}

namespace async
{
	struct state_base
	{
		std::mutex m;
		std::condition_variable finished;
		std::vector<std::function<void()>> continuations;
		std::exception_ptr error;
		std::atomic<bool> done = false;
		std::atomic<bool> claimed = false;   // for completion_source: only the first set counts

		void finish()
		{
			std::vector<std::function<void()>> run_now;
			{
				std::lock_guard<std::mutex> g(m);
				done = true;
				run_now.swap(continuations);
			}
			finished.notify_all();

			for (auto& c : run_now)
				c();
		}

		// Runs f on the thread that completes the task, or here if it already is: f must only hand work over.
		void when_done(std::function<void()> f)
		{
			{
				std::lock_guard<std::mutex> g(m);
				if (!done)
				{
					continuations.push_back(std::move(f));
					return;
				}
			}
			f();
		}

		void wait()
		{
			if (done) return;

			// The pool does not add threads for a blocked worker, so this can deadlock it. Use then() instead.
			ASSERT(!thread_pool::on_worker());

			std::unique_lock<std::mutex> g(m);
			finished.wait(g, [this] { return done.load(); });
		}
	};

	template<class T>
	struct state : state_base
	{
		std::optional<T> value;
	};

	template<>
	struct state<void> : state_base {};

	template<class T>
	struct unwrap { using type = T; static constexpr bool is_task = false; };

	template<class T>
	struct unwrap<task<T>> { using type = T; static constexpr bool is_task = true; };

	// What a callback returning R completes: task<U> returned by it is waited for, not nested.
	template<class R>
	using unwrapped = typename unwrap<R>::type;

	inline void dispatch(enqueue_options options, std::function<void()> f)
	{
		// The pool is draining on shutdown and takes no more work (asking for it would create a second one).
		if (thread_pool::on_worker() && !thread_pool::is_good())
		{
			f();
			return;
		}
		thread_pool::get().enqueue_detached(options, std::move(f));
	}

	template<class T>
	void forward_result(state<T>& from, state<T>& to)
	{
		to.error = from.error;
		if constexpr (!std::is_void_v<T>)
			if (!from.error)
				to.value = from.value;
		to.finish();
	}

	template<class T, class F>
	void complete(const std::shared_ptr<state<T>>& result, F&& f)
	{
		try
		{
			using R = std::invoke_result_t<F&>;

			if constexpr (unwrap<R>::is_task)
			{
				auto inner = f().state_;
				inner->when_done([result, inner = inner.get()] { forward_result(*inner, *result); });
				return;
			}
			else if constexpr (std::is_void_v<R>)
				f();
			else
				result->value.emplace(f());
		}
		catch (...)
		{
			result->error = std::current_exception();
		}
		result->finish();
	}
}

export namespace async
{
	template<class T>
	class task
	{
		std::shared_ptr<state<T>> state_;

		explicit task(std::shared_ptr<state<T>> s) : state_(std::move(s)) {}

		template<class U> friend class task;
		template<class U> friend class completion_source;
		template<class U, class F> friend void complete(const std::shared_ptr<state<U>>&, F&&);
		template<class F> friend auto run(enqueue_options, F);
		template<class U> friend auto when_all(std::vector<task<U>>);
		template<class U> friend task<size_t> when_any(std::vector<task<U>>);
		template<class... U> friend task<void> when_all(task<U>...);

	public:
		using result_type = T;

		task() = default;

		bool valid() const { return !!state_; }
		bool ready() const { return state_->done; }

		// Both rethrow what the task died with. Not for pool workers unless ready().
		void wait() const { get(); }

		T get() const
		{
			state_->wait();
			if (state_->error)
				std::rethrow_exception(state_->error);
			if constexpr (!std::is_void_v<T>)
				return *state_->value;
		}

		// f takes the result and is skipped if this task failed, the error going on to the returned task. A callback
		// taking the task itself runs either way.
		template<class F>
		auto then(enqueue_options options, F f) const
		{
			constexpr bool takes_task = std::is_invocable_v<F&, task<T>>;

			auto call = [previous = *this, f = std::move(f)]() mutable
			{
				if constexpr (takes_task)
					return f(previous);
				else if constexpr (std::is_void_v<T>)
					return f();
				else
					return f(*previous.state_->value);
			};

			using U = unwrapped<std::invoke_result_t<decltype(call)&>>;
			auto next = std::make_shared<state<U>>();

			state_->when_done([options, next, call = std::move(call), previous = state_.get()]
			{
				if constexpr (!takes_task)
					if (previous->error)
					{
						next->error = previous->error;
						next->finish();
						return;
					}

				dispatch(options, [next, call]() mutable { complete(next, call); });
			});

			return task<U>(next);
		}

		template<class F>
		auto then(F f) const
		{
			return then(enqueue_options{}, std::move(f));
		}
	};

	// A task finished by hand. Copies share it.
	template<class T>
	class completion_source
	{
		std::shared_ptr<state<T>> state_ = std::make_shared<state<T>>();

	public:
		task<T> get_task() const { return task<T>(state_); }

		template<class... V> requires (sizeof...(V) == (std::is_void_v<T> ? 0 : 1))
		bool set(V&&... value) const
		{
			if (state_->claimed.exchange(true))
				return false;
			if constexpr (!std::is_void_v<T>)
				state_->value.emplace(std::forward<V>(value)...);
			state_->finish();
			return true;
		}

		bool set_exception(std::exception_ptr error) const
		{
			if (state_->claimed.exchange(true))
				return false;
			state_->error = error;
			state_->finish();
			return true;
		}
	};

	template<class F>
	auto run(enqueue_options options, F f)
	{
		using U = unwrapped<std::invoke_result_t<F&>>;
		auto result = std::make_shared<state<U>>();
		dispatch(options, [result, f = std::move(f)]() mutable { complete(result, f); });
		return task<U>(result);
	}

	template<class F>
	auto run(F f)
	{
		return run(enqueue_options{}, std::move(f));
	}

	template<class T>
	task<T> from_result(T value)
	{
		completion_source<T> done;
		done.set(std::move(value));
		return done.get_task();
	}

	template<class T>
	task<T> from_exception(std::exception_ptr error)
	{
		completion_source<T> done;
		done.set_exception(error);
		return done.get_task();
	}

	// Finishes when all of them have, failed ones included, and then fails with the first one's error in list order.
	// task<std::vector<T>> with the results in that order, or task<void>.
	template<class T>
	auto when_all(std::vector<task<T>> tasks)
	{
		using R = std::conditional_t<std::is_void_v<T>, void, std::vector<std::conditional_t<std::is_void_v<T>, int, T>>>;

		auto result = std::make_shared<state<R>>();
		auto all = std::make_shared<std::vector<task<T>>>(std::move(tasks));
		auto left = std::make_shared<std::atomic<size_t>>(all->size() + 1);

		auto arrived = [result, all, left]
		{
			if (--*left != 0)
				return;

			complete(result, [&]
			{
				if constexpr (std::is_void_v<T>)
				{
					for (auto& t : *all)
						t.get();
				}
				else
				{
					R values;
					values.reserve(all->size());
					for (auto& t : *all)
						values.push_back(t.get());
					return values;
				}
			});
		};

		for (auto& t : *all)
			t.state_->when_done(arrived);
		arrived();   // the extra count: an empty list finishes here

		return task<R>(result);
	}

	template<class... T>
	task<void> when_all(task<T>... tasks)
	{
		std::vector<task<void>> all{ tasks.then([](const task<T>& t) { t.get(); })... };
		return when_all(std::move(all));
	}

	// The index of the first to finish, failed or not. The list must not be empty.
	template<class T>
	task<size_t> when_any(std::vector<task<T>> tasks)
	{
		ASSERT(!tasks.empty());
		completion_source<size_t> done;

		for (size_t i = 0; i < tasks.size(); i++)
			tasks[i].state_->when_done([done, i] { done.set(i); });

		return done.get_task();
	}
}
