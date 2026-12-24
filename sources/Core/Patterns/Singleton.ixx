export module Core:Singleton;

import stl.core;

template<class T>
concept has_creation_func = requires()
{
	T::create_singleton();
};

export
{
	template<typename T>
	class singleton
	{
		inline static std::atomic<T*> ptr = nullptr;   // set once the object is complete, so get() needs no lock after that
		inline static std::vector<char> memory;
		inline static std::shared_ptr<T> instance;
		inline static std::mutex create_mutex;

	protected:
		singleton() = default;
		virtual ~singleton() = default;

	public:
		template<typename G = T>
		static T* create() requires(std::is_abstract_v<G>)
		{
			return instance.get();
		}

		template<typename G = T>
		static T* create() requires(!std::is_abstract_v<G>)
		{
			if (T* existing = ptr) return existing;

			std::lock_guard<std::mutex> g(create_mutex);

			if (!instance)
			{
				if constexpr (has_creation_func<T>)
				{
					instance = T::create_singleton();
					ptr = instance.get();
				}
				else
				{
					memory.resize(sizeof(G));
					auto new_ptr = reinterpret_cast<T*>(memory.data());
					instance = std::shared_ptr<T>(new(new_ptr)G(), [](T* p)
					{
						if (!p)
							return;

						p->~T();
						memory.clear();
						ptr = nullptr;
					});

					ptr = new_ptr;
				}
			}

			return instance.get();
		}

		static void reset()
		{
			ptr = nullptr;
			instance = nullptr;
		}

		template<typename G = T>
		static T& get()
		{
			return *create<G>();
		}

		static bool is_good()
		{
			return ptr != nullptr;
		}
	};
}
