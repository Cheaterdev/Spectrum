export module Core:StateContext;

import stl.core;
import :IdGenerator;
import :Threading;

export
{
	template<class T, unsigned int part_count>
	class non_copyable_fast_indexer
	{
		mutable std::array<T, part_count> states;

		mutable spin_lock states_lock;
		mutable std::map<int, T> state_map;

	public:
		T& operator[](unsigned int id)
		{
			if (id < part_count)
				return states[id];

			std::lock_guard<spin_lock> guard(states_lock);

			auto it = state_map.find(id);

			if (it == state_map.end())
			{
				auto& state = state_map[id];

				if (init_func)
					init_func(state);
				return state;
			}

			return it->second;
		}

		~non_copyable_fast_indexer()
		{
		}

		using init_func_type = std::function<void(T&)>;
		init_func_type init_func;

		void set_init_func(init_func_type f)
		{
			init_func = f;

			if (init_func)
			{
				for (auto& s : states)
				{
					init_func(s);
				}
				// Also reset existing overflow-map entries (ids >= part_count).
				// Without this, per-command-list CPU states with ids >= 128 retain
				// stale used=true flags and dangling first_usage/last_usage pointers
				// from the previous frame (usage_points.clear() frees them in
				// on_execute).  Accessing those dangling pointers in compile_transitions
				// is UB and prevents the correct PRESENT→COLOR_ATTACHMENT barrier from
				// being emitted, causing the swapchain image to render black.
				std::lock_guard<spin_lock> guard(states_lock);
				for (auto& [k, v] : state_map)
					init_func(v);
			}
		}
	};

	class state_context;

	class context_generator
	{
		id_generator<> generator;
		std::atomic_uint64_t global_id;
	public:
		void generate(state_context* context);

		void free(state_context* context);
	};

	class state_context
	{
		template<class T>
		friend class object_state;
		friend class context_generator;

		int local_id = -1;
		std::uint64_t global_id;

		context_generator* owner;
	public:
		std::uint64_t get_global_id() const
		{
			return global_id;
		}

		state_context() = default;
		void release();
	};

	template<class T>
	class object_state
	{
		class state : public T
		{
			friend class object_state<T>;
			std::uint64_t used_id = std::numeric_limits<std::uint64_t>::max();   // no context has this id: the first use resets
		public:
			using T::reset;
			state() = default;
			state(state&&) noexcept = default;
		private:
			state(const state&) = delete;
			state& operator=(const state&) = delete;
		};

	protected:
		mutable non_copyable_fast_indexer<state, 128> states;

	public:
		T& get_state(state_context* context) const
		{
			state& state = states[context->local_id];

			if (state.used_id != context->global_id)
			{
				state.used_id = context->global_id;
				state.reset();
			}

			return state;
		}
	};
}
