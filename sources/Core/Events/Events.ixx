export module Core:Events;

import :Serialization;
import :Utils;

export namespace events
{
	template<class ...T>
	class event;

	class runner
	{
		std::mutex m;
		std::list<std::function<void()>> tasks;
	protected:
		bool has_tasks();
	public:
		void process_tasks();
		void run(std::function<void()> f);
	};

	template<typename U>
	class prop;

	class prop_handler;
	class event_base;

	class prop_helper
	{
		friend class prop_handler;
		friend class event_base;
	protected:
		std::function<void()> remove_func;
		// The event this helper is registered with; used only for the identity
		// comparison in prop_handler::unregister.
		prop_handler* owner = nullptr;
		events::runner* runner = nullptr;

	public:
		void clear_remove();
		void unregister();
		virtual ~prop_helper();
	};

	template<class ...T>
	class prop_t_helper : public prop_helper
	{
		friend class event<T...>;

		std::function<void(T...)> func;

		// T can be a reference (prop's event<const T&>, or FrameGraph::Graph::on_compile
		// broadcasting itself by const ref). A runner defers the call, so capturing the
		// reference itself would leave the deferred lambda reading an argument that may be
		// gone by then (a temporary, a stack local of the emitter). Copying a decayed value
		// avoids that, but some events (on_compile) deliberately broadcast a large
		// non-copyable object by reference, for identity. Those keep the reference: whoever
		// registers a runner-owning subscriber to such an event has to ensure the object
		// outlives every task that runner has queued.
		static constexpr bool can_copy_capture = std::conjunction_v<std::is_copy_constructible<std::decay_t<T>>...>;

		void run(T...args);
	};

	template<class ...T>
	void prop_t_helper<T...>::run(T...args)
	{
		if (runner)
		{
			if constexpr (can_copy_capture)
			{
				runner->run([f = func, ...captured = std::decay_t<T>(args)]()
				{
					f(captured...);
				});
			}
			else
			{
				runner->run([f = func, captured = std::tuple<T...>(args...)]()
				{
					std::apply(f, captured);
				});
			}
		}
		else
			func(args...);
	}

	class prop_handler
	{
		std::vector<std::shared_ptr<prop_helper>> helpers;
	protected:
		void add_helper(prop_handler* handler, std::shared_ptr<prop_helper> helper);

	public:
		void unregister(prop_handler* owner);

		virtual ~prop_handler();
	};

	// The part of event that does not depend on its arguments, compiled once.
	class event_base : public prop_handler
	{
	protected:
		struct listener
		{
			prop_helper* helper = nullptr;        // identity only; null once unregistered during a dispatch
			std::weak_ptr<prop_helper> alive;
		};

		// Holds the lock for one operator(). Listeners removed meanwhile are only marked, and dropped at the end.
		class dispatch
		{
			event_base& event;
			std::lock_guard<std::recursive_mutex> g;
		public:
			dispatch(event_base& event);
			~dispatch();
		};

		std::vector<listener> listeners;
		// Recursive: a handler may register, unregister or fire on the event that is calling it. It stays locked while
		// the handlers run, so that unregistering from another thread returns only once the handler is not running.
		std::recursive_mutex m;
		uint dispatching = 0;

		void attach(prop_handler* owner, std::shared_ptr<prop_helper> helper);

	public:
		// Any listeners currently registered? Lets emitters skip work that
		// only exists to feed the event (e.g. debug thumbnail capture).
		bool has_handlers();

		virtual ~event_base();
	};

	// The member functions are defined outside the class on purpose: MSVC only honours the `extern template`
	// lines below for those, and recompiles bodies written in the class in every importing file. The lines also have
	// to be in the module that owns the template (Core here): one written in HAL or Graphics has no effect.
	template<class ...T>
	class event : public event_base
	{
	public:
		using func_type = std::function<void(T...)>;

	private:
		event<T...>& operator=(const event<T...>&) = delete;

	public:
		events::runner* runner = nullptr;
		std::function<void(func_type f)> default_state;

		void operator=(func_type func);
		prop_t_helper<T...>* register_handler(prop_handler* owner, func_type func);
		void operator()(T...args);
	};

	template<class ...T>
	void event<T...>::operator=(func_type func)
	{
		register_handler(nullptr, func);
	}

	template<class ...T>
	prop_t_helper<T...>* event<T...>::register_handler(prop_handler* owner, func_type func)
	{
		std::shared_ptr<prop_t_helper<T...>> helper(new prop_t_helper<T...>());
		helper->func = func;
		attach(owner ? owner : this, helper);

		if (default_state)
			default_state(func);
		return helper.get();
	}

	template<class ...T>
	void event<T...>::operator()(T...args)
	{
		dispatch scope(*this);

		// By index: a handler may add listeners, which are called from the next time on. The shared_ptr keeps a
		// handler alive while it runs, even if it destroys its own owner.
		for (size_t i = 0, count = listeners.size(); i < count; i++)
			if (auto helper = listeners[i].alive.lock())
				static_cast<prop_t_helper<T...>*>(helper.get())->run(args...);
	}

	extern template class event<>;
	extern template class event<bool>;
	extern template class event<float>;
	extern template class event<int>;

	// A value plus change notification, built on event, which handles listener
	// lifetime in both destruction orders, runner marshaling, and replaying the
	// current value to a new subscriber (default_state).
	//
	// `m` protects `value` only. It is never held while invoking a subscriber
	// callback: one that re-enters this same prop (sets it again, registers
	// another listener) would deadlock on a non-recursive mutex.
	template<class T>
	class prop
	{
	public:
		using function_type = void(const T&);
		using event_type = event<const T&>;

	private:
		mutable std::mutex m;
		T value;
		event_type on_change;

		prop<T>& operator=(const prop<T>&) = delete;

	public:
		prop() = default;
		prop(const T& t) : value(t) {}

		void register_change(prop_handler* owner, std::function<function_type> func)
		{
			on_change.register_handler(owner, func);
			func(get());
		}

		void register_change(event_type& event)
		{
			on_change.register_handler(&event, [&event](const T& d) { event(d); });

			event.default_state = [this](std::function<function_type> f2)
			{
				f2(get());
			};

			event(get());
		}

		operator T() const
		{
			return get();
		}

		T operator=(const T& r)
		{
			bool changed;
			{
				std::lock_guard<std::mutex> g(m);
				changed = (value != r);
				if (changed) value = r;
			}

			if (changed)
				on_change(r);

			return r;
		}

		// Unlike operator=, notifies even if the value didn't change.
		void set(const T& r)
		{
			{
				std::lock_guard<std::mutex> g(m);
				value = r;
			}

			on_change(r);
		}

		bool operator==(const T& r) const
		{
			return get() == r;
		}

		T get() const
		{
			std::lock_guard<std::mutex> g(m);
			return value;
		}

		// No operator->: a pointer to `value` would bypass the mutex.
		T operator*() const
		{
			return get();
		}

	private:
		SERIALIZE()
		{
			{
				std::lock_guard<std::mutex> g(m);
				ar& NVP(value);
			}

			IF_LOAD()
			{
				on_change(get());
			}
		}
	};
}
