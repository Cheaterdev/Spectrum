export module Core:Allocators;

import :Debug;
import :Utils;
import stl.core;

export
{
	struct memory_info
	{
		uint64 offset = 0;
		uint64 size = 0;
		uint64 reset_id = 0;

		memory_info() = default;
		memory_info(uint64 offset, uint64 size, uint64 reset_id) : offset(offset), size(size), reset_id(reset_id) {}

		bool operator==(const memory_info&) const = default;
	};

	class allocator;

	class allocator_handle
	{
	protected:
		memory_info info;
		allocator* owner = nullptr;
	public:
		allocator_handle() = default;
		allocator_handle(const memory_info& info, allocator* owner);

		uint64 get_offset() const;
		uint64 get_size() const;
		uint64 get_reset_id() const;
		const memory_info& get_info() const { return info; }
		allocator* get_owner() const;

		operator bool() const;
		bool operator==(const allocator_handle&) const = default;

		void free();
		void free_and_clear();
	};

	// Per-lane progress watermarks describing "who has finished with this memory".
	// Lane = an independently progressing timeline (for GPU use: one per command
	// queue); the value is that lane's progress counter. `epoch` is the batch the
	// tag was recorded in (for GPU use: the frame), and 0 means "never owned".
	struct alloc_sync_tag
	{
		static constexpr size_t max_lanes = 4;

		uint64                     epoch = 0;
		std::array<uint, max_lanes> lane{};

		// Recorded in an epoch older than the requester's (or never owned at all), so
		// permanently safe for everyone from here on. Callers are expected to fully
		// order epochs against each other — for GPU use the frame boundary already
		// waits across queues.
		bool stale_for(const alloc_sync_tag& requester) const;

		// May a requester holding `requester` take memory last owned under *this*?
		// Inside one epoch the requester must be at or past the owner on every lane.
		bool satisfied_by(const alloc_sync_tag& requester) const;
	};

	class allocator
	{
	public:
		THREAD_CHECKER

		virtual ~allocator() = default;

		template<class T = std::byte>
		allocator_handle allocate(uint64 size, uint64 align = sizeof(T))
		{
			auto res = try_allocate(size * sizeof(T), align);

			if (res)
				return *res;

			ASSERT(false);

			return allocator_handle();
		}

		virtual std::optional<allocator_handle> try_allocate(uint64 size, uint64 align = 1) = 0;
		virtual void free(allocator_handle& handle) = 0;

		// Constraint-aware entry points. `constraint` describes what the requester is
		// ordered after, and `tag` records what the releaser had finished, so an
		// allocator can refuse to hand memory to someone who would race its previous
		// owner. The defaults ignore both, so allocators with no such notion need no
		// changes; only callers that care pass them.
		virtual std::optional<allocator_handle> try_allocate(uint64 size, uint64 align, const alloc_sync_tag* /*constraint*/)
		{
			return try_allocate(size, align);
		}

		virtual void free(allocator_handle& handle, const alloc_sync_tag& /*tag*/)
		{
			free(handle);
		}

		virtual bool is_empty() const = 0;
		virtual void reset() = 0;

		virtual uint64 get_max_usage() const = 0;
		virtual uint64 get_size() const = 0;
	};

	// First-fit block allocator over one contiguous region.
	//
	// Free blocks can remember WHEN their previous owner finished with them (free with
	// a tag), so that try_allocate with a constraint only ever hands a range to a
	// requester guaranteed to run after that point. That is for GPU transient memory:
	// recycling a range for a consumer on another queue with no fence in between
	// corrupts memory and faults the device, and the usual fix (inserting a barrier) is
	// exactly what we want to avoid — so an unusable block is simply skipped and the
	// search moves on, which lands the caller on other memory (or, via PagedAllocator,
	// a fresh page). Without tags and constraints it is an ordinary allocator.
	class block_allocator : public allocator
	{
	public:
		using handle_type = allocator_handle;

		block_allocator(uint64 size = std::numeric_limits<uint64>::max());
		block_allocator(uint64 start_region, uint64 end_region);

		uint64 get_max_usage() const override;
		uint64 get_size() const override;

		std::optional<handle_type> try_allocate(uint64 size, uint64 align = 1) override final;
		std::optional<handle_type> try_allocate(uint64 size, uint64 align, const alloc_sync_tag* constraint) override final;

		void free(handle_type& handle) override;
		void free(handle_type& handle, const alloc_sync_tag& tag) override;

		void reset() override;
		bool is_empty() const override;

	private:
		struct span
		{
			uint64 begin = 0;
			uint64 end   = 0;   // inclusive

			bool operator<(const span& s) const { return begin < s.begin; }
		};

		using owner_map = std::map<uint64, std::pair<uint64, alloc_sync_tag>>;   // begin -> {end, tag}

		const uint64 start_region;
		const uint64 end_region;

		uint64 max_usage = 0;
		uint64 reset_id  = 0;

		// Neighbouring free spans are always merged into one.
		std::set<span> free_spans;

		// Who last owned which bytes, recorded per tagged release and kept deliberately
		// apart from the free list: merging free space cannot touch these, and a
		// candidate placement is simply checked against whatever records it overlaps.
		owner_map owners;

		void reset_spans();
		void release(handle_type& handle, const alloc_sync_tag* tag);

		// First record that could overlap `begin`.
		owner_map::iterator first_overlapping(uint64 begin);

		// Is [begin,end] safe for this requester? Every record it overlaps has to be
		// satisfied — after merging a candidate can straddle several. Records from
		// older epochs can never constrain anyone again, so they are dropped on sight.
		bool placement_allowed(uint64 begin, uint64 end, const alloc_sync_tag& requester);

		// Ownership records only describe memory that is free; drop the part just
		// handed out, keeping the head/tail slivers (same previous owner).
		void drop_owner_records(uint64 begin, uint64 end);
	};

	class linear_allocator : public allocator
	{
		const uint64 start_region;
		const uint64 end_region;
		uint64 offset;
	public:
		using handle_type = allocator_handle;

		linear_allocator(uint64 size = std::numeric_limits<uint64>::max());
		linear_allocator(uint64 start_region, uint64 end_region);

		uint64 get_max_usage() const override;
		uint64 get_size() const override;
		bool is_empty() const override;

		std::optional<handle_type> try_allocate(uint64 size, uint64 align = 1) override final;
		void free(handle_type& handle) override;
		void reset() override;
	};

	template<class T> class typed_handle;

	template<class T>
	class data_provider
	{
		friend class typed_handle<T>;
		virtual void free(typed_handle<T>& handle) = 0;
	public:
		T& acquire(uint64 offset)
		{
			return acquire(offset, 1)[0];
		}

		virtual std::span<T> acquire(uint64 offset, uint64 size) = 0;
		virtual void write(uint64 offset, std::vector<T>& v) = 0;
	};

	template<class T>
	class typed_handle
	{
		data_provider<T>* provider = nullptr;
	public:
		allocator_handle handle;

		typed_handle() = default;
		typed_handle(allocator_handle& handle, data_provider<T>* provider) : provider(provider), handle(handle) {}

		operator bool()
		{
			return provider;
		}

		uint64 get_offset() const { return handle.get_offset(); }
		uint64 get_size() const { return handle.get_size(); }

		uint64 get_offset_in_bytes() const { return handle.get_offset() * sizeof(T); }
		uint64 get_size_in_bytes() const { return handle.get_size() * sizeof(T); }

		std::span<T> acquire()
		{
			return provider->acquire(handle.get_offset(), handle.get_size());
		}

		std::span<T> acquire_one(uint64 offset)
		{
			return provider->acquire(handle.get_offset() + offset, 1);
		}

		std::span<T> acquire(uint64 size)
		{
			return provider->acquire(handle.get_offset(), size);
		}

		void write(uint64 offset, std::vector<T>& r)
		{
			return provider->write(handle.get_offset() + offset, r);
		}

		std::vector<T> map()
		{
			return std::vector<T>(handle.get_size());
		}

		// One element, to be written back with write(offset, ...).
		std::vector<T> map(uint64 /*offset*/)
		{
			return std::vector<T>(1);
		}

		void free()
		{
			if (provider) provider->free(*this);
		}
	};

	template<class T, class AllocatorType>
	class data_allocator : public data_provider<T>
	{
		std::mutex m;
		AllocatorType blocks;
	public:
		using handle_type = typed_handle<T>;

		data_allocator(uint64 count) : blocks(count) {}

		handle_type allocate(uint64 count)
		{
			std::lock_guard<std::mutex> g(m);
			auto handle = blocks.allocate(count);
			return handle_type(handle, this);
		}

		void free(handle_type& handle)
		{
			std::lock_guard<std::mutex> g(m);

			on_free(handle.get_offset(), handle.get_offset() + handle.get_size());
			handle.handle.free();
		}

		uint64 get_max_usage()
		{
			return blocks.get_max_usage();
		}

		virtual void move_block(uint64 /*from*/, uint64 /*to*/) {}
		virtual void on_free(uint64 /*from*/, uint64 /*to*/) {}
	};
}
