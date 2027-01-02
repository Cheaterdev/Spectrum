export module Core:Data;

import :Serialization;

import stl.core;
import :Utils;
import :Exceptions;

export
{
	namespace data_packer
	{
		std::string pack(std::string_view unpacked);
		std::string unpack(std::string_view str);
	};

	class my_variant
	{
		class var_base
		{
			friend class my_variant;
		protected:
			var_base(std::reference_wrapper<const std::type_info> r);

			virtual std::unique_ptr<var_base> clone() = 0;
			virtual bool equals(var_base* other) = 0;
		public:
			std::reference_wrapper<const std::type_info> type;
			virtual ~var_base() = default;
		};

		template<class T>
		class var_typed : public var_base
		{
		public:
			T value;

			template<class ...Args>
			var_typed(Args...args) : var_base(typeid(T)), value(args...)
			{
			}

			var_typed() : var_base(typeid(T))
			{
			}

			virtual bool equals(var_base* other)
			{
				auto otyped = dynamic_cast<var_typed<T>*>(other);

				if (otyped)
				{
					if constexpr (have_equal<T>)
						return value == otyped->value;
					else
						return false;
				}

				return false;
			}

			virtual std::unique_ptr<var_base> clone() override
			{
				if constexpr (std::is_copy_constructible_v<T>)
					return std::make_unique<var_typed<T>>(value);
				else
					return nullptr;
			}

			virtual ~var_typed()
			{
			};
		};

		std::unique_ptr<var_base> typed;

	public:
		my_variant() = default;
		my_variant(const my_variant& r);
		virtual ~my_variant();

		template<class T>
		void operator=(const T& value)
		{
			typed.reset(new var_typed<T>(value));
		}

		template<class T, class ...Args>
		void create(Args...args)
		{
			typed.reset(new var_typed<T>(args...));
		}

		void operator=(my_variant value);

		bool operator!=(const my_variant& other) const
		{
			if (!typed) return true;

			return !typed->equals(other.typed.get());
		}

		template<class T>
		bool operator!=(const T& other) const
		{
			var_typed<T>* var = dynamic_cast<var_typed<T>*>(typed.get());

			if (var)
				return var->value != other;

			return true;
		}

		template<class T>
		T& get() const
		{
			var_typed<T>* var = dynamic_cast<var_typed<T>*>(typed.get());

			if (var)
				return var->value;

			ASSERT(false);
			throw Exceptions::Exception("wrong cast type");
		}

		template<class T>
		T* try_get() const
		{
			var_typed<T>* var = dynamic_cast<var_typed<T>*>(typed.get());

			if (var)
				return &var->value;

			return nullptr;
		}

		bool exists();
		void clear();
	};

	template<class I, class V>
	class cache
	{
		std::mutex m;
		std::condition_variable ready;
		std::set<I> creating;

	public:
		std::map<I, V> table;

		std::function<V(const I&)> create_func;

		size_t size()
		{
			std::lock_guard<std::mutex> g(m);
			return table.size();
		}

		void clear()
		{
			std::lock_guard<std::mutex> g(m);
			table.clear();
		}

		void erase(const I& i)
		{
			std::lock_guard<std::mutex> g(m);
			table.erase(i);
		}

		cache() = default;

		cache(std::function<V(const I&)> create_func) : create_func(create_func) {}

		// The first thread to ask for a key creates its value, the others wait for it. The lock is not held meanwhile:
		// different keys are created in parallel, and create_func may use the cache.
		V& operator[](const I& i)
		{
			std::unique_lock<std::mutex> lock(m);
			ready.wait(lock, [&] { return !creating.contains(i); });

			V& elem = table[i];

			if (elem)
				return elem;

			creating.insert(i);
			lock.unlock();

			V created{};

			try
			{
				created = create_func(i);
			}
			catch (...)
			{
				lock.lock();
				creating.erase(i);
				ready.notify_all();
				throw;
			}

			lock.lock();
			creating.erase(i);
			ready.notify_all();

			// Looked up again: clear() may have run in between.
			return table[i] = std::move(created);
		}

	private:
		SERIALIZE()
		{
			ar& NVP(table);
		}
	};

	template<class V>
	class pool
	{
		std::mutex m;

	public:
		std::deque<V> table;

		std::function<V()> create_func;

		size_t size()
		{
			return table.size();
		}

		pool() = default;

		pool(std::function<V()> create_func) : create_func(create_func) {}

		V get()
		{
			std::lock_guard<std::mutex> g(m);

			if (table.empty())
			{
				return create_func();
			}

			auto elem = table.front();
			table.pop_front();

			return elem;
		}

		void put(const V& v)
		{
			std::lock_guard<std::mutex> g(m);
			table.push_back(v);
		}

	private:
		SERIALIZE()
		{
			ar& NVP(table);
		}
	};

	template<class T>
	class lazy
	{
		std::shared_ptr<T> object;
		std::mutex m;
		std::condition_variable ready;
		bool loading = false;
	public:
		std::function<T()> create_func;

		lazy() = default;

		lazy(std::function<T()> create_func) : create_func(create_func) {}

		operator bool()
		{
			std::lock_guard<std::mutex> g(m);
			return !!object;
		}

		void set(const T& obj)
		{
			auto created = std::make_shared<T>(obj);

			std::lock_guard<std::mutex> g(m);
			object = std::move(created);
			ready.notify_all();
		}

		// The first thread creates the object, the others wait for it. The lock is not held during create_func.
		std::shared_ptr<T>& get()
		{
			std::unique_lock<std::mutex> lock(m);
			ready.wait(lock, [this] { return object || !loading; });

			if (object)
				return object;

			loading = true;
			lock.unlock();

			std::shared_ptr<T> created;

			try
			{
				created = std::make_shared<T>(create_func());
			}
			catch (...)
			{
				lock.lock();
				loading = false;
				ready.notify_all();
				throw;
			}

			lock.lock();
			object = std::move(created);
			loading = false;
			ready.notify_all();

			return object;
		}

		T* operator->()
		{
			return get().get();
		}
	};

	template<class E, class T, std::size_t N = magic_enum::enum_count<E>()>
	class enum_array : public std::array<T, N>
	{
	public:
		T& operator[](E e)
		{
			return std::array<T, N>::operator[]((std::size_t)e);
		}

		const T& operator[](E e) const
		{
			return std::array<T, N>::operator[]((std::size_t)e);
		}
	};

	// Vector whose emplace_back/push_back is safe to call from many threads at
	// once: each caller claims a unique slot via an atomic counter. Requires
	// reserve() to have sized the backing storage up front (single-threaded) so
	// concurrent appends never reallocate or exceed capacity. Every other
	// operation (iteration, erase, front/back, indexing) is single-threaded and
	// meant to run after the concurrent-append phase has joined.
	//
	// The atomic counter only guarantees non-overlapping slots — visibility of
	// concurrently-appended elements to a later reader relies on the caller's
	// own join barrier (e.g. a thread-pool wait) establishing happens-before.
	template<class T>
	class concurrent_vector
	{
		std::vector<T>      storage;
		std::atomic<size_t> count{ 0 };

	public:
		concurrent_vector() = default;

		concurrent_vector(const concurrent_vector& r)
			: storage(r.storage), count(r.count.load(std::memory_order_relaxed)) {}

		concurrent_vector(concurrent_vector&& r) noexcept
			: storage(std::move(r.storage)), count(r.count.load(std::memory_order_relaxed))
		{
			r.count.store(0, std::memory_order_relaxed);
		}

		concurrent_vector& operator=(const concurrent_vector& r)
		{
			storage = r.storage;
			count.store(r.count.load(std::memory_order_relaxed), std::memory_order_relaxed);
			return *this;
		}

		concurrent_vector& operator=(concurrent_vector&& r) noexcept
		{
			storage = std::move(r.storage);
			count.store(r.count.load(std::memory_order_relaxed), std::memory_order_relaxed);
			r.count.store(0, std::memory_order_relaxed);
			return *this;
		}

		// Single-threaded: pre-size backing storage so concurrent emplace_back
		// never reallocates. Does not change the logical size (count).
		void reserve(size_t n)
		{
			if (storage.size() < n)
				storage.resize(n);
		}

		// Thread-safe append. Requires a free reserved slot (see reserve()).
		T& emplace_back(const T& v)
		{
			size_t i = count.fetch_add(1, std::memory_order_relaxed);
			ASSERT(i < storage.size());
			storage[i] = v;
			return storage[i];
		}
		T& push_back(const T& v) { return emplace_back(v); }

		size_t size()  const { return count.load(std::memory_order_relaxed); }
		bool   empty() const { return size() == 0; }

		T*       begin()       { return storage.data(); }
		T*       end()         { return storage.data() + size(); }
		const T* begin() const { return storage.data(); }
		const T* end()   const { return storage.data() + size(); }

		T&       operator[](size_t i)       { return storage[i]; }
		const T& operator[](size_t i) const { return storage[i]; }

		T&       front()       { return storage[0]; }
		const T& front() const { return storage[0]; }
		T&       back()        { return storage[size() - 1]; }
		const T& back()  const { return storage[size() - 1]; }

		void clear() { count.store(0, std::memory_order_relaxed); }

		// Single-threaded compacting erase, matching std::vector::erase(first,last).
		T* erase(T* first, T* last)
		{
			T* new_end = std::move(last, end(), first);
			count.store((size_t)(new_end - storage.data()), std::memory_order_relaxed);
			return first;
		}
	};

	class shared_object_base : public std::enable_shared_from_this<shared_object_base>
	{
	public:
		virtual ~shared_object_base() = default;
	};

	template<class T>
	class shared_object : public virtual shared_object_base
	{
	public:
		virtual ~shared_object() = default;

		template<class M = T>
		std::shared_ptr<M> get_ptr()
		{
			return std::dynamic_pointer_cast<M>(shared_from_this());
		}
	};
}
